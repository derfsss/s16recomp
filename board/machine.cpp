// SPDX-License-Identifier: GPL-3.0-only AND BSD-3-Clause
// The mapper and the boards follow MAME's 315_5195.cpp, segas16b.cpp, segas16a.cpp, segas18.cpp, 315_5296.cpp
// (Aaron Giles) and i8255.cpp (Curt Coder), BSD-3-Clause: see machine.h.
#include "machine.h"

#include "../cpu/state.h"
#include "../runtime/native.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>

namespace s16 {

// The clocks: the 68000 at 10 MHz, the Z80 at 5 MHz; the screen 25.1748 MHz / 4 a pixel, 400 a line, 262 lines.
// System 16A: the Z80 at 4 MHz, and the screen 60 frames a second (MAME's, 262 lines too).
static constexpr double kPixelClock = 25174800.0 / 4;
static constexpr double kMainPerLine = 10000000.0 * 400 / kPixelClock;
static constexpr double kSoundPerLine = 5000000.0 * 400 / kPixelClock;
static constexpr int kLines = 262, kVblankLine = 224, kLatchLine = 261;
static constexpr uint64_t kSound16A = 4000000;
// System 18: the Z80 at 8 MHz, the screen 57.23 frames a second (MAME's, measured on a board), 262 lines
static constexpr double kFrames18 = 57.23;
static constexpr uint64_t kSound18 = 8000000;

Machine::Machine(const Roms &roms, RomBoard board)
    : workRam(0x4000), tileRam(0x10000), textRam(0x1000), spriteRam(0x800), paletteRam(0x1000),
      picture(Video::kWidth * Video::kHeight), cpu(*this),
      soundCpu(*this), video(roms.tiles, roms.sprites), m_roms(roms), m_board(board) {
    m_mainPerLine = kMainPerLine;
    m_soundPerLine = kSoundPerLine;
    if (Is16A()) {
        m_mainPerLine = 10000000.0 / 60 / kLines;
        m_soundPerLine = static_cast<double>(kSound16A) / 60 / kLines;
        sound.SetZ80Clock(kSound16A);
        sound.SetYmShare(50);
        if (!roms.upd7751.empty()) {
            sound.Set7751(roms.upd7751, roms.upd7751data); // (the YM2151 at 0.43 then)
        }
        video.system16a = true;
    }
    if (Is18()) {
        m_mainPerLine = 10000000.0 / kFrames18 / kLines;
        m_soundPerLine = static_cast<double>(kSound18) / kFrames18 / kLines;
        sound.Set18();
        sound.opnIrq = [this](bool on) { soundCpu.SetInterruptLine(on); };
        video.tileBankSize = 0x400;
        video.lineByLine = true;
        m_vdpLines.assign(Video::kHeight * Video::kWidth, 0);
        video.vdpLines = reinterpret_cast<const uint16_t(*)[Video::kWidth]>(m_vdpLines.data());
        video.vdpMixing = m_vdpLineMixing;
        video.vdpColours = m_vdpColours;
    }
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
    // (System 16A has no uPD7759: its DRQ never comes)
    sound.drq = [this] { soundCpu.Nmi(); };
}

bool Machine::ParseRomBoard(const std::string &name, RomBoard &board) {
    if (name == "171-5358-small") board = RomBoard::Board5358Small;
    else if (name == "171-5358") board = RomBoard::Board5358;
    else if (name == "171-5521") board = RomBoard::Board5521;
    else if (name == "171-5704") board = RomBoard::Board5704;
    else if (name == "system16a") board = RomBoard::System16A;
    else if (name == "171-shadow") board = RomBoard::System18Shadow;
    else if (name == "171-5874") board = RomBoard::System18_5874;
    else if (name == "171-5987") board = RomBoard::System18_5987;
    else if (name == "837-7525") board = RomBoard::System18_7525;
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
    if (Is16A()) {
        m_ppi = Ppi{};
        PpiSetMode(0x9B); // (all ports inputs: PC7 low, so the NMI line is held from the start, with no edge)
        m_nmiLine = !(m_ppi.pc & 0x80);
        video.displayEnable = false;
        video.flip = false;
    }
    if (Is18()) {
        // (the 315-5296 as it resets: its ports inputs, each output's callback given 0, its CNT pins low)
        m_io5296 = Io5296{};
        m_extra8255 = Extra8255{};
        for (unsigned port = 0; port < 8; port++) {
            Io5296Out(port, 0);
        }
        video.displayEnable = false;
        m_vdpEnable = false;
        m_vdpMixing = 0;
        m_soundPbf = false;
        m_soundBank18 = 0;
        m_startInVblank = true;
        vdp.Reset();
        if (m_board == RomBoard::System18_5987 || m_board == RomBoard::System18_7525) {
            for (uint8_t i = 0; i < 8; i++) {
                video.tileBank[i] = i; // (their banks as MAME starts them; port H does nothing on these boards)
            }
        }
    }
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
    if (Is16A()) {
        // System 16A's memory, fixed (MAME's system16a_map): the ROM, tile, text, sprite and palette RAM, the I/O,
        // work RAM; each with the bits it does not decode mirrored
        auto fixed = [&](Kind kind, uint32_t start, uint32_t length, uint32_t mirror, uint8_t *ram) {
            Region r{};
            r.kind = kind;
            r.start = start;
            r.end = start + length - 1;
            r.mirror = mirror;
            r.ram = ram;
            r.romOffset = 0;
            r.romEnd = kind == Kind::Rom ? std::min<uint32_t>(r.end, static_cast<uint32_t>(m_roms.maincpu.size()) - 1) : r.end;
            regions.push_back(r);
        };
        fixed(Kind::Rom, 0x000000, 0x40000, 0x380000, nullptr);
        fixed(Kind::Ram, 0x400000, 0x8000, 0xB88000, tileRam.data());
        fixed(Kind::Ram, 0x410000, 0x1000, 0xB8F000, textRam.data());
        fixed(Kind::Ram, 0x440000, 0x800, 0x3BF800, spriteRam.data());
        fixed(Kind::Ram, 0x840000, 0x1000, 0x3BF000, paletteRam.data());
        fixed(Kind::Io, 0xC40000, 0x4000, 0x39C000, nullptr);
        fixed(Kind::Ram, 0xC70000, 0x4000, 0x38C000, workRam.data());
        return;
    }
    for (unsigned index = 0; index < 8; index++) {
        const uint32_t mask = sizeMask[regs[0x10 + 2 * index] & 3];
        const uint32_t base = (static_cast<uint32_t>(regs[0x11 + 2 * index]) << 16) & ~mask;
        auto place = [&](Kind kind, uint32_t offset, uint32_t length, uint32_t mirror, uint8_t *ram, uint32_t romOffset,
                         bool bankWrite = false) {
            Region r{};
            r.kind = kind;
            r.bankWrite = bankWrite;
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
        if (Is18() && index < 3) {
            // (MAME's segas18_state::memory_mapper: the ROMs in halves of 512 KB, or of 1 MB on a 171-5987 with more
            // than 1 MB; the second half's writes the banks on the 171-5987 and 837-7525; the VDP's 16 bytes)
            const bool shadow = m_board == RomBoard::System18Shadow;
            const bool banked = m_board == RomBoard::System18_5987 || m_board == RomBoard::System18_7525;
            const uint32_t half = m_board == RomBoard::System18_5987 && m_roms.maincpu.size() > 0x100000 ? 0x100000 : 0x80000;
            if (index == 0) {
                place(Kind::Rom, 0, half, ~(half - 1) & 0xFFFFFF, nullptr, 0x00000);
            } else if (index == 1) {
                if (shadow) place(Kind::Vdp, 0, 0x10, 0xFFFFF0, nullptr, 0);
                else place(Kind::Rom, 0, half, ~(half - 1) & 0xFFFFFF, nullptr, half, banked);
            } else if (!shadow) {
                place(Kind::Vdp, 0, 0x10, 0xFFFFF0, nullptr, 0);
            }
            continue;
        }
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
    unsigned index = Is16A() && words == "fixed" ? 8 : 0; // (System 16A's memory: no registers)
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
    if (logMapper && !Is16A()) {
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
    if (Is16A()) {
        return 0xFFFF; // (MAME's System 16A map: unclaimed reads high)
    }
    openBusAt.insert(cpu.instruction); // (right when the interpreter is reading: game.cfg's interpret)
    const Region *r = Find(address);
    if (!r || r->kind == Kind::Io || r->kind == Kind::TileBank || r->kind == Kind::Vdp) {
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
        if (Is18()) {
            // (System 18: /PBF, the Z80's NMI)
            if (!m_soundPbf && !m_checking) {
                soundCpu.Nmi();
            }
            m_soundPbf = true;
            break;
        }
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
        if (Is16A()) {
            return 0xFFFF; // (the watchdog at C60000 too)
        }
        return static_cast<uint16_t>(0xFF00 | MapperRead(address >> 1));
    }
    const uint32_t at = (address & ~r->mirror) - r->start;
    switch (r->kind) {
    case Kind::Rom: {
        const uint32_t rom = r->romOffset + at;
        return static_cast<uint16_t>((m_roms.maincpu[rom] << 8) | m_roms.maincpu[rom + 1]);
    }
    case Kind::Ram: return static_cast<uint16_t>((r->ram[at] << 8) | r->ram[at + 1]);
    case Kind::Io: return Is16A() ? Io16ARead(at / 2) : Is18() ? Io18Read(at / 2) : IoRead(at / 2);
    case Kind::TileBank: break;
    case Kind::Vdp: return vdp.Read(at / 2, m_line >= kVblankLine);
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
            case Kind::Rom:
                if (r.bankWrite && low) {
                    RomBankWrite(at / 2, value);
                }
                return;
            case Kind::Ram:
                if (high) {
                    r.ram[at] = static_cast<uint8_t>(value >> 8);
                }
                if (low) {
                    r.ram[at + 1] = static_cast<uint8_t>(value);
                }
                return;
            case Kind::Io:
                if (Is16A()) {
                    Io16AWrite(at / 2, value, low);
                } else if (Is18()) {
                    Io18Write(at / 2, value, low);
                } else {
                    IoWrite(at / 2, value);
                }
                return;
            case Kind::Vdp: vdp.Write(at / 2, value, high, low); return;
            case Kind::TileBank:
                // (MAME's rom_5704_bank_w: the low byte sets the bank of tiles 0-0FFF or 1000-1FFF)
                if (low) {
                    video.tileBank[(at / 2) & 1] = value & 7;
                }
                return;
            }
        }
    }
    if (low && !Is16A()) {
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

// --- System 16A's I/O and its 8255 ---

// (its reads are the inputs, the DIP switches and the 8255's ports, never what was written)
bool Machine::ReadsBackWrites(uint32_t address) {
    if (!Is16A() && !Is18()) {
        return true;
    }
    const Region *r = Find(address & 0xFFFFFF);
    return !r || (r->kind != Kind::Io && r->kind != Kind::Vdp && !r->bankWrite);
}

void Machine::BeginCheck() {
    if (Is18()) {
        m_checkSaved18 = {m_io5296, m_toSound, m_soundPbf, m_vdpMixing, m_vdpEnable, video.displayEnable, video.flip, {}, {},
                          m_extra8255};
        std::copy(std::begin(video.tileBank), std::end(video.tileBank), m_checkSaved18.tileBank);
        std::copy(std::begin(video.spriteBank), std::end(video.spriteBank), m_checkSaved18.spriteBank);
        vdp.BeginTrial();
        m_checking = true;
        return;
    }
    if (!Is16A()) {
        return;
    }
    m_checkSaved = {m_ppi, m_nmiLine, m_toSound, video.displayEnable, video.flip, video.rowScroll, video.columnScroll};
    m_checking = true;
}

void Machine::CheckWrite(uint32_t address, unsigned size, uint32_t value) {
    if (!m_checking) {
        return;
    }
    auto word = [&](uint32_t at, uint16_t data, bool high, bool low) {
        const Region *r = Find(at & 0xFFFFFF);
        if (r && r->kind == Kind::Vdp) {
            vdp.Write(((at & ~r->mirror) - r->start) / 2, data, high, low);
        } else if (r && r->bankWrite) {
            if (low) {
                RomBankWrite(((at & ~r->mirror) - r->start) / 2, data);
            }
        } else if (r && r->kind == Kind::Io) {
            if (Is18()) {
                Io18Write((at & 0x3FFF) / 2, data, low);
            } else {
                Io16AWrite((at & 0x3FFF) / 2, data, low);
            }
        }
    };
    if (size == 0) {
        const bool low = address & 1;
        word(address & ~1u, static_cast<uint16_t>(low ? (value & 0xFF) : (value & 0xFF) << 8), !low, low);
    } else if (size == 1) {
        word(address, static_cast<uint16_t>(value), true, true);
    } else {
        word(address, static_cast<uint16_t>(value >> 16), true, true);
        word(address + 2, static_cast<uint16_t>(value), true, true);
    }
}

void Machine::EndCheck() {
    if (!m_checking) {
        return;
    }
    if (Is18()) {
        m_io5296 = m_checkSaved18.io;
        m_extra8255 = m_checkSaved18.extra8255;
        m_toSound = m_checkSaved18.toSound;
        m_soundPbf = m_checkSaved18.pbf;
        m_vdpMixing = m_checkSaved18.vdpMixing;
        m_vdpEnable = m_checkSaved18.vdpEnable;
        video.displayEnable = m_checkSaved18.displayEnable;
        video.flip = m_checkSaved18.flip;
        std::copy(std::begin(m_checkSaved18.tileBank), std::end(m_checkSaved18.tileBank), video.tileBank);
        std::copy(std::begin(m_checkSaved18.spriteBank), std::end(m_checkSaved18.spriteBank), video.spriteBank);
        vdp.EndTrial();
        m_checking = false;
        return;
    }
    m_ppi = m_checkSaved.ppi;
    m_nmiLine = m_checkSaved.nmiLine;
    m_toSound = m_checkSaved.toSound;
    video.displayEnable = m_checkSaved.displayEnable;
    video.flip = m_checkSaved.flip;
    video.rowScroll = m_checkSaved.rowScroll;
    video.columnScroll = m_checkSaved.columnScroll;
    m_checking = false;
}

uint16_t Machine::Io16ARead(uint32_t offset) {
    offset &= 0x3FFF / 2;
    switch (offset & (0x3000 / 2)) {
    case 0x0000 / 2: return PpiRead(offset & 3);
    case 0x1000 / 2: {
        const uint8_t ports[4] = {service, player1, 0xFF, player2};
        return ports[offset & 3];
    }
    case 0x2000 / 2: return (offset & 1) ? dsw2 : dsw1;
    }
    return 0xFFFF;
}

void Machine::Io16AWrite(uint32_t offset, uint16_t value, bool low) {
    offset &= 0x3FFF / 2;
    if ((offset & (0x3000 / 2)) == 0 && low) {
        PpiWrite(offset & 3, static_cast<uint8_t>(value));
    }
}

// --- System 18's I/O and its 315-5296 ---

uint16_t Machine::Io18Read(uint32_t offset) {
    offset &= 0x1FFF;
    switch (offset & (0x3000 / 2)) {
    case 0x0000 / 2:
    case 0x1000 / 2: {
        // (the chip drives the low byte; the high byte is the bus's)
        const unsigned reg = offset & 0x3F;
        uint8_t value = 0xFF;
        if (reg < 8) {
            if (m_io5296.dir & (1u << reg)) {
                value = m_io5296.latch[reg];
            } else {
                const uint8_t inputs[8] = {player1, player2, 0xFF, 0xFF, service, dsw1, dsw2, 0xFF};
                value = inputs[reg];
            }
        } else if (reg < 12) {
            value = static_cast<uint8_t>("SEGA"[reg - 8]);
        } else if (reg == 0x0C || reg == 0x0E) {
            value = m_io5296.cnt;
        } else if (reg == 0x0D || reg == 0x0F) {
            value = m_io5296.dir;
        }
        return static_cast<uint16_t>((OpenBus() & 0xFF00) | value);
    }
    case 0x2000 / 2: return (offset & 1) ? dsw1 : service;
    case 0x3000 / 2:
        // (MAME's ddcrew_custom_io_r: the extra 8255's ports A-C at 3020-3024, a byte with the high byte clear)
        if (extra8255 && offset >= 0x3020 / 2 && offset <= 0x3024 / 2) {
            return Extra8255Read(offset - 0x3020 / 2);
        }
        break;
    }
    return OpenBus();
}

uint8_t Machine::Extra8255Read(unsigned port) const {
    const uint8_t c = m_extra8255.control, in = 0xFF;
    switch (port) {
    case 0: return (c & 0x10) ? in : m_extra8255.out[0];
    case 1: return (c & 0x02) ? in : m_extra8255.out[1];
    default:
        return static_cast<uint8_t>(((c & 0x08) ? (in & 0xF0) : (m_extra8255.out[2] & 0xF0)) |
                                    ((c & 0x01) ? (in & 0x0F) : (m_extra8255.out[2] & 0x0F)));
    }
}

void Machine::Extra8255Write(unsigned port, uint8_t value) {
    if (port < 3) {
        m_extra8255.out[port] = value;
    } else if (value & 0x80) {
        m_extra8255 = Extra8255{value, {}}; // (a mode set clears the outputs)
    } else {
        const uint8_t bit = static_cast<uint8_t>(1u << ((value >> 1) & 7));
        m_extra8255.out[2] = (value & 1) ? (m_extra8255.out[2] | bit) : (m_extra8255.out[2] & ~bit);
    }
}

void Machine::Io18Write(uint32_t offset, uint16_t value, bool low) {
    offset &= 0x1FFF;
    if (!low) {
        return;
    }
    switch (offset & (0x3000 / 2)) {
    case 0x0000 / 2:
    case 0x1000 / 2: Io5296Write(offset & 0x3F, static_cast<uint8_t>(value)); break;
    case 0x2000 / 2: m_vdpMixing = static_cast<uint8_t>(value); break; // (the video control latch: the VDP's mixing)
    case 0x3000 / 2:
        // (MAME's ddcrew_custom_io_w: the extra 8255 at 3020-3026)
        if (extra8255 && offset >= 0x3020 / 2 && offset <= 0x3026 / 2) {
            Extra8255Write(offset - 0x3020 / 2, static_cast<uint8_t>(value));
        }
        break;
    }
}

void Machine::Io5296Write(unsigned reg, uint8_t value) {
    if (reg < 8) {
        if (m_io5296.dir & (1u << reg)) {
            Io5296Out(reg, value);
        }
        m_io5296.latch[reg] = value;
    } else if (reg == 0x0E) {
        // CNT0-2: CNT1 the display on, CNT2 the VDP's picture on
        m_io5296.cnt = value;
        video.displayEnable = value & 0x02;
        const bool vdp = value & 0x04;
        m_vdpEnable = vdp;
    } else if (reg == 0x0F) {
        // (a port that changes direction: its output, or 0 as it becomes an input)
        for (unsigned port = 0; port < 8; port++) {
            if ((m_io5296.dir ^ value) & (1u << port)) {
                Io5296Out(port, (value & (1u << port)) ? m_io5296.latch[port] : 0);
            }
        }
        m_io5296.dir = value;
    }
}

// What the ports' outputs do (MAME's misc_outputs_w and rom_5874_bank_w)
void Machine::Io5296Out(unsigned port, uint8_t value) {
    if (port == 3) {
        // D6 low grey (MAME draws nothing of it), D5 the screen flipped, D3-D2 the coin lockouts, D1-D0 the counters
        video.flip = value & 0x20;
    } else if (port == 7 && (m_board == RomBoard::System18_5874 || m_board == RomBoard::System18Shadow)) {
        // the tile banks: 0-3 four from the low nibble's, 4-7 from the high nibble's
        for (unsigned i = 0; i < 4; i++) {
            video.tileBank[i] = static_cast<uint8_t>((value & 0x0F) * 4 + i);
            video.tileBank[4 + i] = static_cast<uint8_t>(((value >> 4) & 0x0F) * 4 + i);
        }
    }
}

// The 171-5987's and 837-7525's bank latches, in their ROM's second half (MAME's rom_5987_bank_w and
// rom_837_7525_bank_w): 0-7 the tile banks; on the 171-5987, 8-15 the sprite banks, two of 128 KB each
void Machine::RomBankWrite(uint32_t offset, uint16_t value) {
    offset &= 0xF;
    unsigned data = value & 0xFF;
    if (m_board == RomBoard::System18_7525) {
        if (offset < 8) {
            data &= 0x9F;
            if (data & 0x80) {
                data += 0x20;
            }
            video.tileBank[offset] = static_cast<uint8_t>(data & 0x3F);
        }
        return;
    }
    if (offset < 8) {
        const unsigned banks = static_cast<unsigned>(m_roms.tiles.size() / 3 / 8) >> 10;
        video.tileBank[offset] = static_cast<uint8_t>(data % banks);
    } else {
        const unsigned banks = static_cast<unsigned>(m_roms.sprites.size() >> 18);
        if (data >= banks) {
            data = 255;
        }
        video.spriteBank[(offset - 8) * 2] = static_cast<uint8_t>(data * 2);
        video.spriteBank[(offset - 8) * 2 + 1] = static_cast<uint8_t>(data * 2 + 1);
    }
}

// (the control word's fields: group A's mode D6-D5, port A an input D4, port C's upper half an input D3; group B's
// mode D2, port B an input D1, port C's lower half an input D0. The games set mode 2, port A both ways, of which the
// 68000 only writes: its /OBF, PC7, is the Z80's NMI, its ACK, PC6, the Z80's read.)
uint8_t Machine::PpiRead(unsigned port) {
    const uint8_t c = m_ppi.control;
    switch (port) {
    case 0:
    case 1: return m_ppi.out[port]; // (what is read back; nothing drives the inputs)
    case 2: return m_ppi.pc;
    default: return c;
    }
}

// MAME's output_pc: port C as the 8255 drives it, and what the board does with it (tilemap_sound_w)
void Machine::PpiOutputs() {
    const uint8_t c = m_ppi.control;
    const unsigned modeA = (c >> 5) & 3;
    uint8_t data = 0, mask = 0, lower = 0x0F;
    if (modeA == 0) {
        if (!(c & 0x08)) {
            mask |= 0xF0;
        }
    } else if (modeA == 1) {
        data |= m_ppi.intr ? 0x08 : 0;
        if (!(c & 0x10)) {
            data |= m_ppi.obf ? 0x80 : 0;
            mask |= 0x30;
        } else {
            data |= m_ppi.ibf ? 0x20 : 0;
            mask |= 0xC0;
        }
    } else {
        lower = 0x07;
        data |= (m_ppi.intr ? 0x08 : 0) | (m_ppi.ibf ? 0x20 : 0) | (m_ppi.obf ? 0x80 : 0);
    }
    if (!(c & 0x04) && !(c & 0x01)) {
        mask |= lower; // (group B in mode 0, the lower half an output: its latch)
    }
    data |= m_ppi.out[2] & mask;
    m_ppi.pc = data;
    // PC7 low holds the Z80's NMI; PC2 low column scroll, PC1 low row scroll
    const bool nmi = !(data & 0x80);
    if (nmi && !m_nmiLine && !m_checking) {
        soundCpu.Nmi();
    }
    m_nmiLine = nmi;
    video.columnScroll = !(data & 0x04);
    video.rowScroll = !(data & 0x02);
}

void Machine::PpiSetMode(uint8_t control) {
    m_ppi.control = control;
    m_ppi.out[0] = m_ppi.out[1] = m_ppi.out[2] = 0;
    m_ppi.obf = 1;
    m_ppi.ibf = (control & 0x10) ? 0 : 1; // (as MAME has it for port A an output)
    m_ppi.inte = m_ppi.inte1 = m_ppi.inte2 = 0;
    m_ppi.intr = 0;
    // (each port's callback with its cleared latch, or 0 for an input)
    m_toSound = 0;
    PpiWrite(1, 0);
    PpiOutputs();
}

void Machine::PpiSetPcBit(unsigned bit, bool state) {
    m_ppi.out[2] = static_cast<uint8_t>((m_ppi.out[2] & ~(1u << bit)) | (state ? 1u << bit : 0));
    const unsigned modeA = (m_ppi.control >> 5) & 3;
    if (modeA == 1 && !(m_ppi.control & 0x10)) {
        if (bit == 3) m_ppi.intr = state;
        if (bit == 6) m_ppi.inte = state;
        if (bit == 7) m_ppi.obf = state;
    } else if (modeA >= 2) {
        if (bit == 3) m_ppi.intr = state;
        if (bit == 4) m_ppi.inte2 = state;
        if (bit == 5) m_ppi.ibf = state;
        if (bit == 6) m_ppi.inte1 = state;
        if (bit == 7) m_ppi.obf = state;
    }
    PpiOutputs();
}

void Machine::PpiWrite(unsigned port, uint8_t value) {
    const uint8_t c = m_ppi.control;
    switch (port) {
    case 0:
        if (!PpiHandshake() && (c & 0x10)) {
            break; // (an input)
        }
        m_ppi.out[0] = value;
        m_toSound = value; // (the sound latch)
        if (PpiHandshake()) {
            m_ppi.obf = 0; // (output buffer full: /OBF low, the Z80's NMI)
            m_ppi.intr = 0;
            PpiOutputs();
        }
        break;
    case 1:
        if (c & 0x02) {
            value = 0; // (an input: floats to 0, MAME's tri_pb)
        }
        m_ppi.out[1] = value;
        // MAME's misc_control_w: D7 the screen flipped, D4 the display on; D3-D2 lamps, D1-D0 coin counters
        video.flip = value & 0x80;
        video.displayEnable = value & 0x10;
        break;
    case 2:
        m_ppi.out[2] = value;
        PpiOutputs();
        break;
    case 3:
        if (value & 0x80) {
            PpiSetMode(value);
        } else {
            PpiSetPcBit((value >> 1) & 7, value & 1);
        }
        break;
    }
}

// The Z80 reading the latch: ACK, PC6 low (MAME's sound_data_r): /OBF goes high, the NMI line with it
void Machine::PpiAck() {
    if (PpiHandshake() && !m_ppi.obf) {
        m_ppi.obf = 1;
        const unsigned modeA = (m_ppi.control >> 5) & 3;
        m_ppi.intr = modeA >= 2 ? ((m_ppi.inte1 && m_ppi.obf) || (m_ppi.inte2 && m_ppi.ibf)) : m_ppi.inte;
        PpiOutputs();
    }
}

// --- the Z80's side (MAME's sound_map and sound_portmap) ---

uint8_t Machine::Read(uint16_t address) {
    if (Is18()) {
        // (MAME's System 18 sound_map: the ROM to 9FFF, its 8 KB bank at A000, the RF5C68 at C000, the RAM at E000)
        if (address < 0xA000) {
            return m_roms.soundcpu[address % m_roms.soundcpu.size()];
        }
        if (address < 0xC000) {
            const size_t at = static_cast<size_t>(m_soundBank18) * 0x2000 + (address - 0xA000);
            return at < m_roms.soundcpu.size() ? m_roms.soundcpu[at] : 0xFF;
        }
        if (address < 0xE000) {
            return sound.ReadPcm(address - 0xC000, soundCpu.cycles);
        }
        return m_soundRam[address & 0x1FFF];
    }
    if (Is16A()) {
        // (MAME's System 16A sound_map: the ROM, the latch at E800, the RAM at F800)
        if (address < 0x8000) {
            return address < m_roms.soundcpu.size() ? m_roms.soundcpu[address] : 0xFF;
        }
        if (address == 0xE800) {
            PpiAck();
            return m_toSound;
        }
        if (address >= 0xF800) {
            return m_soundRam[address & 0x7FF];
        }
        return 0x00;
    }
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
    if (Is18()) {
        if (address >= 0xE000) {
            m_soundRam[address & 0x1FFF] = value;
        } else if (address >= 0xC000) {
            sound.WritePcm(address - 0xC000, value, soundCpu.cycles);
        }
        return;
    }
    if (address >= 0xF800) {
        m_soundRam[address & 0x7FF] = value;
    }
}

uint8_t Machine::In(uint16_t port) {
    if (Is18()) {
        // (the YM3438s at 80 and 90, the latch from the 68000 at C0: its read lets /PBF go)
        switch (port & 0xF0) {
        case 0x80: return sound.ReadOpn(0, port & 3, soundCpu.cycles);
        case 0x90: return sound.ReadOpn(1, port & 3, soundCpu.cycles);
        case 0xC0:
        case 0xD0: m_soundPbf = false; return m_toSound;
        }
        return 0xFF;
    }
    if (Is16A()) {
        // (the YM2151 at 00, the latch at C0; the uPD7751's port at 80 is write only)
        switch (port & 0xC0) {
        case 0x00: return sound.ReadYm(soundCpu.cycles);
        case 0xC0: PpiAck(); return m_toSound;
        }
        return 0x00;
    }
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
    if (Is18()) {
        switch (port & 0xF0) {
        case 0x80: sound.WriteOpn(0, port & 3, value, soundCpu.cycles); break;
        case 0x90: sound.WriteOpn(1, port & 3, value, soundCpu.cycles); break;
        case 0xA0:
        case 0xB0: m_soundBank18 = value; break;
        case 0xC0:
        case 0xD0: m_fromSound = value; break; // (to the 68000: the mapper's register 3)
        }
        return;
    }
    if (Is16A()) {
        if ((port & 0xC0) == 0x00) {
            sound.WriteYm(port & 1, value, soundCpu.cycles);
        } else if ((port & 0xC0) == 0x80) {
            sound.Command7751(value, soundCpu.cycles);
        }
        return;
    }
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
    if (m_startInVblank) {
        // (System 18: MAME's machine starts where its screen's vertical blank does, so the 68000 runs 262 lines to
        // its first vertical blank interrupt, the Z80 alongside)
        m_startInVblank = false;
        for (int line = kVblankLine; line < kLines; line++) {
            m_line = line;
            RunLine(line);
        }
    }
    for (int line = 0; line < kLines; line++) {
        m_line = line;
        if (Is18() && line < kVblankLine) {
            // (System 18's VDP draws its line as the line begins; the screen takes the video control latch as it was)
            if (m_vdpEnable) {
                vdp.RenderLine(line, &m_vdpLines[static_cast<size_t>(line) * Video::kWidth]);
                m_vdpLineMixing[line] = m_vdpMixing;
            } else {
                m_vdpLineMixing[line] = 0xFF;
            }
        }
        if (line == kVblankLine) {
            if (Is18()) {
                vdp.VblankStart();
                for (unsigned i = 0; i < 64; i++) {
                    m_vdpColours[i] = vdp.Colour(i);
                }
            }
            // (drawn every frame: the sprite chip writes back to its RAM as it draws)
            Video::Ram ram{tileRam.data(), textRam.data(), spriteRam.data(), paletteRam.data()};
            video.Draw(ram, picture.data());
            if (atVblank) {
                atVblank();
            }
            m_vblankIrq = true;
            SetIrq(m_irqFromMapper);
        }
        RunLine(line);
    }
    frame++;
}

// A line's clocks for both CPUs, the sound chips with the Z80
void Machine::RunLine(int line) {
    {
        m_mainCycles += m_mainPerLine;
        m_soundCycles += m_soundPerLine;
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
        if (line == kLatchLine && !Is16A()) {
            video.Latch(textRam.data());
        }
    }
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
    // (System 16's 2 KB, or System 18's 8 KB)
    if (Is18()) {
        ar.Pod(m_soundRam);
    } else {
        ar.Pod(*reinterpret_cast<uint8_t(*)[0x800]>(m_soundRam));
    }
    ar.Pod(m_soundBank);
    ar.Pod(m_mainCycles);
    ar.Pod(m_soundCycles);
    ar.Pod(frame);
    cpu.Serialize(ar);
    soundCpu.Serialize(ar);
    video.Serialize(ar);
    sound.Serialize(ar);
    if (Is16A()) {
        ar.Pod(m_ppi);
        ar.Pod(m_nmiLine);
    }
    if (Is18()) {
        ar.Pod(m_io5296);
        ar.Pod(m_vdpMixing);
        ar.Pod(m_vdpEnable);
        ar.Pod(m_soundPbf);
        ar.Pod(m_soundBank18);
        ar.Pod(m_startInVblank);
        if (extra8255) {
            ar.Pod(m_extra8255); // (only on its boards: the other games' states are as they were)
        }
        vdp.Serialize(ar);
    }
    if (!ar.Saving() && ar.Ok()) {
        Remap();
    }
}

} // namespace s16
