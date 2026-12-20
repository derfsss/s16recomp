// SPDX-License-Identifier: GPL-3.0-only AND BSD-3-Clause
// The mapper and the board follow MAME's 315_5195.cpp and segas16b.cpp (Aaron Giles; BSD-3-Clause): see machine.h.
#include "machine.h"

#include "../cpu/state.h"
#include "../runtime/native.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>

namespace s16 {

// The clocks: the 68000 at 10 MHz, the Z80 at 5 MHz; the screen 25.1748 MHz / 4 a pixel, 400 a line, 262 lines
static constexpr double kPixelClock = 25174800.0 / 4;
static constexpr double kMainPerLine = 10000000.0 * 400 / kPixelClock;
static constexpr double kSoundPerLine = 5000000.0 * 400 / kPixelClock;
static constexpr int kLines = 262, kVblankLine = 224, kLatchLine = 261;

Machine::Machine(const Roms &roms, RomBoard board)
    : workRam(0x4000), tileRam(0x10000), textRam(0x1000), spriteRam(0x800), paletteRam(0x1000),
      picture(Video::kWidth * Video::kHeight), cpu(*this),
      soundCpu(*this), video(roms.tiles, roms.sprites), m_roms(roms), m_board(board) {
    // (another set of the game than the one translated, game.cfg's other_set: the translated code leaves the instructions
    // that set has changed to the interpreter, tools/recomp.py --other-programs)
    cpu.patched = !roms.played.empty() && roms.played != roms.set;
    // (and its numbers: where its code is the translated code moved, which of the translated routines it has, and where)
    UseSet(cpu, roms.played.empty() ? roms.set.c_str() : roms.played.c_str());
    // the sprite banks: the 171-5358 boards' (MAME's alternate_banklist), or one for each
    static const uint8_t banks5358[16] = {0, 255, 255, 255, 255, 255, 255, 3, 255, 255, 255, 2, 255, 1, 0, 255};
    for (int i = 0; i < 16; i++) {
        video.spriteBank[i] = board == RomBoard::Board5358 || board == RomBoard::Board5358Small ? banks5358[i]
                                                                                                : static_cast<uint8_t>(i);
    }
    sound.drq = [this] { soundCpu.Nmi(); };
}

bool Machine::ParseRomBoard(const std::string &name, RomBoard &board) {
    if (name == "171-5358-small") board = RomBoard::Board5358Small;
    else if (name == "171-5358") board = RomBoard::Board5358;
    else if (name == "171-5521") board = RomBoard::Board5521;
    else if (name == "171-5704") board = RomBoard::Board5704;
    else return false;
    return true;
}

void Machine::Reset() {
    std::fill(std::begin(m_regs), std::end(m_regs), 0);
    m_toSound = m_fromSound = 0;
    m_soundIrq = false;
    m_irqFromMapper = 0;
    m_vblankIrq = false;
    m_soundBank = 0x10000;
    video.tileBank[0] = 0;
    video.tileBank[1] = 1;
    Remap();
    cpu.Reset(true);
    soundCpu.Reset();
    sound.Reset();
    cpu.cycles = 0;
    soundCpu.cycles = 0;
    m_mainCycles = m_soundCycles = 0;
    frame = 0;
}

// --- the 315-5195 ---

// What each of the eight regions holds, on the 171-5358 ROM board (MAME's segas16b_state::memory_mapper)
void Machine::Place(const uint8_t *regs, std::vector<Region> &regions) {
    static const uint32_t sizeMask[4] = {0x00FFFF, 0x01FFFF, 0x07FFFF, 0x1FFFFF};
    regions.clear();
    for (unsigned index = 0; index < 8; index++) {
        const uint32_t mask = sizeMask[regs[0x10 + 2 * index] & 3];
        const uint32_t base = (static_cast<uint32_t>(regs[0x11 + 2 * index]) << 16) & ~mask;
        auto place = [&](Kind kind, uint32_t offset, uint32_t length, uint32_t mirror, uint8_t *ram, uint32_t romOffset) {
            Region r{};
            r.kind = kind;
            r.mirror = mirror & mask;
            r.start = base + (offset & mask);
            r.end = r.start + std::min(length - 1, mask);
            r.ram = ram;
            r.romOffset = romOffset;
            r.romEnd = r.end;
            if (kind == Kind::Rom) {
                const uint32_t romSize = static_cast<uint32_t>(m_roms.maincpu.size());
                if (romOffset >= romSize) {
                    r.romEnd = r.start - 1; // (none to read: writes are still taken)
                } else if (romOffset + r.end + 1 - r.start >= romSize) {
                    r.romEnd = romSize - 1 - romOffset + r.start;
                }
            }
            regions.push_back(r);
        };
        const bool small = m_board == RomBoard::Board5358Small, big = m_board == RomBoard::Board5521 || m_board == RomBoard::Board5704;
        switch (index) {
        case 0:
            if (big) place(Kind::Rom, 0, 0x40000, 0xFC0000, nullptr, 0x00000);
            else place(Kind::Rom, 0, 0x20000, 0xFE0000, nullptr, 0x00000);
            break;
        case 1:
            if (big) place(Kind::Rom, 0, 0x40000, 0xFC0000, nullptr, 0x40000);
            else place(Kind::Rom, 0, 0x20000, 0xFE0000, nullptr, small ? 0x10000 : 0x20000);
            break;
        case 2:
            if (big) place(Kind::TileBank, 0, 0x10000, 0xFF0000, nullptr, 0); // (the tile banks: written, never read)
            else place(Kind::Rom, 0, 0x20000, 0xFE0000, nullptr, small ? 0x20000 : 0x40000);
            break;
        case 3: place(Kind::Ram, 0, 0x4000, ~(0x4000u - 1) & 0xFFFFFF, workRam.data(), 0); break;
        case 4: place(Kind::Ram, 0, 0x800, 0xFFF800, spriteRam.data(), 0); break;
        case 5:
            place(Kind::Ram, 0, 0x10000, 0xFE0000, tileRam.data(), 0);
            place(Kind::Ram, 0x10000, 0x1000, 0xFEF000, textRam.data(), 0);
            break;
        case 6: place(Kind::Ram, 0, 0x1000, 0xFFF000, paletteRam.data(), 0); break;
        case 7: place(Kind::Io, 0, 0x4000, 0xFFC000, nullptr, 0); break;
        }
    }
}

// The page table translated code reads and writes through (M68K::pages): a 64 KB page whose every address is in one
// ROM or RAM region. (Every region's edges and mirrored bits are multiples of 0x800, so 32 looks tell.)
void Machine::Pages(const std::vector<Region> &regions, M68K::Page *pages) const {
    for (uint32_t page = 0; page < 256; page++) {
        pages[page] = M68K::Page{};
        const uint32_t first = page << 16;
        const Region *r = FindIn(regions, first);
        if (!r || (r->kind != Kind::Rom && r->kind != Kind::Ram)) {
            continue;
        }
        bool one = true;
        for (uint32_t at = first + 0x800; at < first + 0x10000 && one; at += 0x800) {
            one = FindIn(regions, at) == r;
        }
        if (!one) {
            continue;
        }
        const uint32_t offset = (first & ~r->mirror) - r->start;
        if (r->kind == Kind::Rom) {
            pages[page].read = m_roms.maincpu.data() + r->romOffset + offset;
        } else {
            pages[page].read = pages[page].write = r->ram + offset;
        }
        pages[page].mask = ~r->mirror & 0xFFFF;
    }
}

bool Machine::SetProgramMap(const std::string &words) {
    uint8_t regs[0x20] = {};
    unsigned index = 0;
    for (size_t at = 0; at < words.size() && index < 8;) {
        while (at < words.size() && words[at] == ' ') {
            at++;
        }
        size_t end = at;
        while (end < words.size() && words[end] != ' ') {
            end++;
        }
        if (end == at) {
            break;
        }
        const unsigned long word = strtoul(words.substr(at, end - at).c_str(), nullptr, 16);
        regs[0x10 + 2 * index] = static_cast<uint8_t>(word >> 8);
        regs[0x11 + 2 * index] = static_cast<uint8_t>(word);
        index++;
        at = end;
    }
    if (index != 8) {
        return false;
    }
    std::vector<Region> regions;
    Place(regs, regions);
    M68K::Page pages[256];
    Pages(regions, pages);
    // (the ROM pages alone: the program as the 68000 sees it there, up to the last of them)
    uint32_t last = 0;
    for (uint32_t page = 0; page < 256; page++) {
        m_programPages[page] = (pages[page].read && !pages[page].write) ? pages[page] : M68K::Page{};
        if (m_programPages[page].read) {
            last = page + 1;
        }
    }
    program.assign(static_cast<size_t>(last) << 16, 0xFF);
    for (uint32_t page = 0; page < last; page++) {
        if (m_programPages[page].read) {
            for (uint32_t at = 0; at < 0x10000; at++) {
                program[(page << 16) + at] = m_programPages[page].read[at & m_programPages[page].mask];
            }
        }
    }
    m_haveProgramMap = true;
    cpu.romSize = static_cast<uint32_t>(program.size());
    Remap();
    return true;
}

void Machine::Remap() {
    Place(m_regs, m_regions);
    Pages(m_regions, cpu.pages);
    // (translated code is of the program as game.cfg's program_map shows it: run only while the ROM is there so)
    bool mapped = m_haveProgramMap;
    for (uint32_t page = 0; page < 256 && mapped; page++) {
        const M68K::Page &want = m_programPages[page];
        mapped = !want.read || (cpu.pages[page].read == want.read && cpu.pages[page].mask == want.mask);
    }
    cpu.programMapped = mapped;
    if (logMapper) {
        fprintf(stderr, "frame %llu: mapper", static_cast<unsigned long long>(frame));
        for (unsigned index = 0; index < 8; index++) {
            fprintf(stderr, " %u:%02X%02X", index, m_regs[0x10 + 2 * index], m_regs[0x11 + 2 * index]);
        }
        fprintf(stderr, "\n");
    }
}

const Machine::Region *Machine::FindIn(const std::vector<Region> &regions, uint32_t address) {
    for (const Region &r : regions) {
        // (a ROM region reads only as far as its ROM goes: past it, a region further down, or the mapper)
        if (r.Holds(address) && r.kind != Kind::TileBank && (r.kind != Kind::Rom || (address & ~r.mirror) <= r.romEnd)) {
            return &r;
        }
    }
    return nullptr;
}

uint8_t Machine::MapperRead(uint32_t offset) {
    switch (offset & 0x1F) {
    case 0x00:
    case 0x01: return m_regs[offset & 0x1F];
    case 0x02: return (m_regs[0x02] & 3) == 3 ? 0x00 : 0x0F;
    case 0x03: return m_fromSound;
    default: return static_cast<uint8_t>(OpenBus());
    }
}

// What an unclaimed read finds on the data bus: the word the 68000 last fetched, almost always the next
// instruction's (MAME's open_bus_r). Cotton tests a bit of an unclaimed address and needs it.
uint16_t Machine::OpenBus() {
    const uint32_t address = cpu.pc & 0xFFFFFE;
    openBusAt.insert(cpu.instruction); // (right when the interpreter is reading: game.cfg's interpret)
    const Region *r = Find(address);
    if (!r || r->kind == Kind::Io || r->kind == Kind::TileBank) {
        return 0xFFFF;
    }
    return ReadWord(address);
}

void Machine::MapperWrite(uint32_t offset, uint8_t value) {
    offset &= 0x1F;
    const uint8_t old = m_regs[offset];
    m_regs[offset] = value;
    switch (offset) {
    case 0x02:
        if ((old ^ value) & 3) {
            fprintf(stderr, "mapper: reset lines %02X (not done)\n", value);
        }
        break;
    case 0x03: // to the sound CPU, with its interrupt
        m_toSound = value;
        m_soundIrq = true;
        soundCpu.SetInterruptLine(true);
        break;
    case 0x04: // the 68000's interrupt lines, active low
        if ((value & 7) != 7) {
            m_irqFromMapper = ~value & 7;
            SetIrq(m_irqFromMapper);
        }
        break;
    case 0x05: // a word read or written for another bus master
        if (value == 0x01) {
            const uint32_t at = (m_regs[0x0A] << 17) | (m_regs[0x0B] << 9) | (m_regs[0x0C] << 1);
            WriteWord(at, static_cast<uint16_t>((m_regs[0x00] << 8) | m_regs[0x01]), true, true);
        } else if (value == 0x02) {
            const uint32_t at = (m_regs[0x07] << 17) | (m_regs[0x08] << 9) | (m_regs[0x09] << 1);
            const uint16_t word = ReadWord(at);
            m_regs[0x00] = static_cast<uint8_t>(word >> 8);
            m_regs[0x01] = static_cast<uint8_t>(word);
        }
        break;
    default:
        if (offset >= 0x10 && old != value) {
            Remap();
        }
        break;
    }
}

void Machine::SetIrq(unsigned level) {
    cpu.SetInterruptLevel(static_cast<uint8_t>(std::max(level, m_vblankIrq ? 4u : 0u)));
}

void Machine::InterruptAck(unsigned level) {
    // (held lines: the vertical blank's and the mapper's go down when the 68000 takes them)
    if (level == 4) {
        m_vblankIrq = false;
    }
    if (level == m_irqFromMapper) {
        m_irqFromMapper = 0;
    }
    SetIrq(m_irqFromMapper);
}

// --- the I/O (MAME's standard_io_r/w) ---

uint16_t Machine::IoRead(uint32_t offset) {
    offset &= 0x1FFF;
    switch (offset & (0x3000 / 2)) {
    case 0x1000 / 2: {
        const uint8_t ports[4] = {service, player1, 0xFF, player2};
        return ports[offset & 3];
    }
    case 0x2000 / 2: return (offset & 1) ? dsw1 : dsw2;
    }
    return OpenBus();
}

void Machine::IoWrite(uint32_t offset, uint16_t value) {
    offset &= 0x1FFF;
    if ((offset & (0x3000 / 2)) == 0) {
        // D6 the screen flipped, D5 the display on; D3, D2 the lamps, D1, D0 the coin counters
        video.flip = value & 0x40;
        video.displayEnable = value & 0x20;
    }
}

// --- the 68000's bus ---

uint16_t Machine::ReadWord(uint32_t address) {
    address &= 0xFFFFFE;
    const Region *r = Find(address);
    if (!r) {
        return static_cast<uint16_t>(0xFF00 | MapperRead(address >> 1));
    }
    const uint32_t at = (address & ~r->mirror) - r->start;
    switch (r->kind) {
    case Kind::Rom: {
        const uint32_t rom = r->romOffset + at;
        return static_cast<uint16_t>((m_roms.maincpu[rom] << 8) | m_roms.maincpu[rom + 1]);
    }
    case Kind::Ram: return static_cast<uint16_t>((r->ram[at] << 8) | r->ram[at + 1]);
    case Kind::Io: return IoRead(at / 2);
    case Kind::TileBank: break;
    }
    return 0xFFFF;
}

void Machine::WriteWord(uint32_t address, uint16_t value, bool high, bool low) {
    address &= 0xFFFFFE;
    for (const Region &r : m_regions) {
        // (a ROM region takes writes from its start to its end with the mirror bits set, and does nothing with them)
        if (r.kind == Kind::Rom ? (address >= r.start && address <= (r.end | r.mirror)) : r.Holds(address)) {
            const uint32_t at = (address & ~r.mirror) - r.start;
            switch (r.kind) {
            case Kind::Rom: return;
            case Kind::Ram:
                if (high) {
                    r.ram[at] = static_cast<uint8_t>(value >> 8);
                }
                if (low) {
                    r.ram[at + 1] = static_cast<uint8_t>(value);
                }
                return;
            case Kind::Io:
                IoWrite(at / 2, value);
                return;
            case Kind::TileBank:
                // (MAME's rom_5704_bank_w: the low byte sets the bank of tiles 0-0FFF or 1000-1FFF)
                if (low) {
                    video.tileBank[(at / 2) & 1] = value & 7;
                }
                return;
            }
        }
    }
    if (low) {
        MapperWrite(address >> 1, static_cast<uint8_t>(value));
    }
}

uint8_t Machine::Read8(uint32_t address) {
    const uint16_t word = ReadWord(address);
    return static_cast<uint8_t>((address & 1) ? word : word >> 8);
}
uint16_t Machine::Read16(uint32_t address) {
    return ReadWord(address);
}
void Machine::Write8(uint32_t address, uint8_t value) {
    // (a byte is on both halves of the data bus; the strobe says which one is written)
    WriteWord(address, static_cast<uint16_t>(value << 8 | value), !(address & 1), address & 1);
}
void Machine::Write16(uint32_t address, uint16_t value) {
    WriteWord(address, value, true, true);
}

// --- the Z80's side (MAME's sound_map and sound_portmap) ---

uint8_t Machine::Read(uint16_t address) {
    if (address < 0x8000) {
        return m_roms.soundcpu[address];
    }
    if (address < 0xE000) {
        if (m_roms.soundcpu.size() <= 0x10000) {
            return 0xFF; // (no samples: Wonder Boy III)
        }
        const uint32_t size = static_cast<uint32_t>(m_roms.soundcpu.size()) - 0x10000;
        return m_roms.soundcpu[0x10000 + (m_soundBank - 0x10000 + address - 0x8000) % size];
    }
    if (address == 0xE800) {
        m_soundIrq = false;
        soundCpu.SetInterruptLine(false);
        return m_toSound;
    }
    if (address >= 0xF800) {
        return m_soundRam[address & 0x7FF];
    }
    return 0xFF;
}

void Machine::Write(uint16_t address, uint8_t value) {
    if (address >= 0xF800) {
        m_soundRam[address & 0x7FF] = value;
    }
}

uint8_t Machine::In(uint16_t port) {
    switch (port & 0xC0) {
    case 0x00: return sound.ReadYm(soundCpu.cycles);
    case 0x80: return sound.UpdNotBusy(soundCpu.cycles) ? 0x80 : 0x00;
    case 0xC0:
        m_soundIrq = false;
        soundCpu.SetInterruptLine(false);
        return m_toSound;
    }
    return 0xFF;
}

void Machine::Out(uint16_t port, uint8_t value) {
    switch (port & 0xC0) {
    case 0x00: sound.WriteYm(port & 1, value, soundCpu.cycles); break;
    case 0x40: {
        sound.UpdControl(value, soundCpu.cycles);
        if (m_roms.soundcpu.size() <= 0x10000) {
            break; // (no samples to bank)
        }
        // the sample ROMs' bank (MAME's upd7759_control_w)
        uint32_t bank = 0;
        if (m_board == RomBoard::Board5358 || m_board == RomBoard::Board5358Small) {
            // D5-D2 a ROM's /CS, D1-D0 A15-A14
            if (!(value & 0x04)) bank = 0x00000;
            if (!(value & 0x08)) bank = 0x10000;
            if (!(value & 0x10)) bank = 0x20000;
            if (!(value & 0x20)) bank = 0x30000;
            bank += (value & 0x03) * 0x4000;
        } else {
            // D3 which ROM, D2-D0 A16-A14
            bank = ((value & 0x08) >> 3) * 0x20000 + (value & 0x07) * 0x4000;
        }
        const uint32_t size = static_cast<uint32_t>(m_roms.soundcpu.size()) - 0x10000;
        m_soundBank = 0x10000 + bank % size;
        break;
    }
    case 0x80: sound.UpdWrite(value, soundCpu.cycles); break;
    }
}

// --- a frame ---

void Machine::RunFrame(const std::function<void()> &atVblank) {
    for (int line = 0; line < kLines; line++) {
        if (line == kVblankLine) {
            // (drawn every frame: the sprite chip writes back to its RAM as it draws)
            Video::Ram ram{tileRam.data(), textRam.data(), spriteRam.data(), paletteRam.data()};
            video.Draw(ram, picture.data());
            if (atVblank) {
                atVblank();
            }
            m_vblankIrq = true;
            SetIrq(m_irqFromMapper);
        }
        m_mainCycles += kMainPerLine;
        m_soundCycles += kSoundPerLine;
        if (mode == M68K::Mode::Interpreter) {
            while (static_cast<double>(cpu.cycles) < m_mainCycles) {
                cpu.cycles += cpu.Step();
            }
        } else {
            cpu.Run(static_cast<uint64_t>(std::ceil(m_mainCycles)), mode);
        }
        while (static_cast<double>(soundCpu.cycles) < m_soundCycles) {
            soundCpu.cycles += soundCpu.Step();
            if (sound.NextEvent() <= soundCpu.cycles) {
                sound.RunTo(soundCpu.cycles); // (the uPD7759's DRQ is the Z80's NMI: run them in step)
            }
        }
        if (line == kLatchLine) {
            video.Latch(textRam.data());
        }
    }
    frame++;
}


void Machine::Serialize(cps2recomp::Archive &ar) {
    ar.Mark(0x53313642); // "S16B"
    ar.Vec(workRam);
    ar.Vec(tileRam);
    ar.Vec(textRam);
    ar.Vec(spriteRam);
    ar.Vec(paletteRam);
    ar.Vec(picture);
    ar.Pod(m_regs);
    ar.Pod(m_toSound);
    ar.Pod(m_fromSound);
    ar.Pod(m_soundIrq);
    ar.Pod(m_irqFromMapper);
    ar.Pod(m_vblankIrq);
    ar.Pod(m_soundRam);
    ar.Pod(m_soundBank);
    ar.Pod(m_mainCycles);
    ar.Pod(m_soundCycles);
    ar.Pod(frame);
    cpu.Serialize(ar);
    soundCpu.Serialize(ar);
    video.Serialize(ar);
    sound.Serialize(ar);
    if (!ar.Saving() && ar.Ok()) {
        Remap();
    }
}

} // namespace s16
