// SPDX-License-Identifier: GPL-3.0-only AND BSD-3-Clause
// s16recomp: the System 16B board around its CPUs: the 315-5195 memory mapper, the RAM, the I/O, the sound latch
// and the Z80's side, and a frame's timing. Also System 16A's: its memory fixed, and an 8255 between the 68000, the
// Z80 and the video. And System 18's: the mapper again, its 315-5296 I/O chip, its ROM boards, and its sound (two
// YM3438s and an RF5C68) on a Z80 at 8 MHz.
//
// The mapper and the boards follow MAME's 315_5195.cpp, segas16b.cpp, segas16a.cpp, segas18.cpp, 315_5296.cpp and
// i8255.cpp (copyright-holders: Aaron Giles; Curt Coder for i8255.cpp; license: BSD-3-Clause; the notice is in
// THIRD_PARTY_NOTICES.md).
#pragma once

#include "../cpu/m68k.h"
#include "../cpu/z80.h"
#include "roms.h"
#include "sound.h"
#include "vdp.h"
#include "video.h"

#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <vector>

namespace s16 {

using cps2recomp::M68K;
using cps2recomp::M68KBus;
using cps2recomp::Z80;
using cps2recomp::Z80Bus;

class Machine : public M68KBus, public Z80Bus {
public:
    // The ROM boards (MAME's segas16b_rom_board): where the program's ROMs go, what the mapper's region 2 is, the
    // sprite and sample banks. System16A: the System 16A board, with no mapper. System 18's ROM boards (MAME's
    // segas18_rom_board): Shadow Dancer's, and the 171-5874.
    enum class RomBoard { Board5358Small, Board5358, Board5521, Board5704, System16A, System18Shadow, System18_5874, System18_5987,
                           System18_7525 };
    // From game.cfg's rom_board (171-5358-small, 171-5358, 171-5521, 171-5704, system16a, 171-shadow, 171-5874);
    // false if unknown
    static bool ParseRomBoard(const std::string &name, RomBoard &board);

    Machine(const Roms &roms, RomBoard board);

    void Reset();
    // One frame: the 224 lines, then the picture drawn from the RAM as it is there (where MAME's frame ends), then
    // `atVblank`, then the vertical blank with its interrupt
    void RunFrame(const std::function<void()> &atVblank = {});
    // Save states (cpu/state.h): the whole board between frames; the mapper's regions made again from its registers
    void Serialize(cps2recomp::Archive &ar);

    // The board's RAM, big-endian words as the 68000 sees them
    std::vector<uint8_t> workRam, tileRam, textRam, spriteRam, paletteRam;
    // The last frame's picture (Video::kWidth * kHeight, 0x00RRGGBB)
    std::vector<uint32_t> picture;

    // Inputs, active low: SERVICE (coins, test, service, starts), the two players; the DIP switches. A player's byte
    // as the board has it: System 16's buttons 1-3 at 02, 04, 01, System 18's at 01, 02, 04 (the stick's the same).
    bool PlayerButtonsInOrder() const {
        return Is18();
    }
    bool HasVdp() const {
        return Is18();
    }
    uint8_t service = 0xFF, player1 = 0xFF, player2 = 0xFF, dsw1 = 0xFF, dsw2 = 0xFF;
    // System 18: the 8255 that D. D. Crew's 4-player boards add for players 3 and 4 (game.cfg's extra_8255; set before
    // Reset). Nothing drives its inputs: they read high.
    bool extra8255 = false;

    M68K cpu;
    Z80 soundCpu;
    Video video;
    Vdp vdp; // (System 18's)
    Sound sound; // (its `audio` fills as frames run: take the samples from it)
    uint64_t frame = 0;
    bool logMapper = false;
    // How the 68000 is run: the interpreter an instruction at a time (the default), or by blocks, translated or not
    M68K::Mode mode = M68K::Mode::Interpreter;
    // game.cfg's program_map: the mapper's eight region registers once the game has set them up (as --log-mapper shows
    // them; "fixed" on System 16A, whose memory does not move). From it, `program`: the ROM as the 68000 sees it then,
    // what the translator reads; translated code runs only while the ROM is mapped so. False if the words are not eight.
    bool SetProgramMap(const std::string &words);
    std::vector<uint8_t> program;
    // The instructions that read an address nothing answers (the open bus: the next instruction's word, which translated
    // code does not keep; game.cfg's interpret leaves them to the interpreter). Right only when the interpreter ran them.
    std::set<uint32_t> openBusAt;

    // M68KBus
    uint8_t Read8(uint32_t address) override;
    uint16_t Read16(uint32_t address) override;
    void Write8(uint32_t address, uint8_t value) override;
    void Write16(uint32_t address, uint16_t value) override;
    uint16_t Fetch16(uint32_t address) override {
        return Read16(address);
    }
    void InterruptAck(unsigned level) override;
    bool ReadsBackWrites(uint32_t address) override;
    void BeginCheck() override;
    void CheckWrite(uint32_t address, unsigned size, uint32_t value) override;
    void EndCheck() override;

    // Z80Bus
    uint8_t Read(uint16_t address) override;
    void Write(uint16_t address, uint8_t value) override;
    uint8_t In(uint16_t port) override;
    void Out(uint16_t port, uint8_t value) override;

private:
    enum class Kind : uint8_t { Rom, Ram, Io, TileBank, Vdp };
    // Where a mapper region is, as MAME's compute_region has it: addresses whose bits outside `mirror` fall in
    // start..end. A ROM region reads up to `romEnd`, from `romOffset`, and takes (ignores) writes over its whole range.
    struct Region {
        Kind kind;
        uint32_t start, end, mirror, romEnd, romOffset;
        uint8_t *ram;
        bool bankWrite; // (a ROM region whose writes are the ROM board's tile and sprite banks)
        bool Holds(uint32_t address) const {
            const uint32_t a = address & ~mirror;
            return a >= start && a <= end;
        }
    };
    void Remap();
    // The regions the mapper's registers make; the page table over them
    void Place(const uint8_t *regs, std::vector<Region> &regions);
    void Pages(const std::vector<Region> &regions, M68K::Page *pages) const;
    static const Region *FindIn(const std::vector<Region> &regions, uint32_t address);
    const Region *Find(uint32_t address) const {
        return FindIn(m_regions, address);
    }
    uint8_t MapperRead(uint32_t offset);
    uint16_t OpenBus();
    void MapperWrite(uint32_t offset, uint8_t value);
    uint16_t IoRead(uint32_t offset);
    void IoWrite(uint32_t offset, uint16_t value);
    uint16_t ReadWord(uint32_t address);
    void WriteWord(uint32_t address, uint16_t value, bool high, bool low);
    void SetIrq(unsigned level);
    bool Is16A() const {
        return m_board == RomBoard::System16A;
    }
    bool Is18() const {
        return m_board == RomBoard::System18Shadow || m_board == RomBoard::System18_5874 ||
               m_board == RomBoard::System18_5987 || m_board == RomBoard::System18_7525;
    }
    // System 18's I/O (MAME's misc_io_r/w) and its 315-5296: eight ports (A-C the players, D the screen's flip and the
    // coin counters, E SERVICE, F and G the DIP switches, H the tile banks), their directions, and its CNT pins (CNT1
    // the display on, CNT2 the VDP's picture on)
    uint16_t Io18Read(uint32_t offset);
    void Io18Write(uint32_t offset, uint16_t value, bool low);
    void Io5296Write(unsigned reg, uint8_t value);
    void Io5296Out(unsigned port, uint8_t value);
    void RomBankWrite(uint32_t offset, uint16_t value);
    void RunLine(int line);
    struct Io5296 {
        uint8_t dir = 0, latch[8] = {}, cnt = 0;
    } m_io5296;
    // (the extra 8255, in mode 0 only: its control word, as it resets all inputs, and what each port outputs)
    struct Extra8255 {
        uint8_t control = 0x9B, out[3] = {};
    } m_extra8255;
    uint8_t Extra8255Read(unsigned port) const;
    void Extra8255Write(unsigned port, uint8_t value);
    uint8_t m_vdpMixing = 0;
    bool m_startInVblank = false; // (System 18: the first frame begins with the vertical blank's 38 lines)
    std::vector<uint16_t> m_vdpLines;  // (System 18: the VDP's lines this frame, kHeight of kWidth)
    uint8_t m_vdpLineMixing[224] = {}; // (and the video control latch as each began, 0xFF the VDP off)
    uint32_t m_vdpColours[64] = {};
    bool m_vdpEnable = false;
    int m_line = 0; // (the frame's line being run)
    // (the sound latch's /PBF: the Z80's NMI, as it goes low)
    bool m_soundPbf = false;
    uint8_t m_soundBank18 = 0;
    // System 16A's I/O (MAME's standard_io_r/w there) and its 8255 (MAME's i8255_device, as port A an output): port A the
    // sound latch, B the video's controls, C (PC7 its /OBF, the Z80's NMI) the scroll modes and the sound
    uint16_t Io16ARead(uint32_t offset);
    void Io16AWrite(uint32_t offset, uint16_t value, bool low);
    uint8_t PpiRead(unsigned port);
    void PpiWrite(unsigned port, uint8_t value);
    void PpiSetMode(uint8_t control);
    void PpiSetPcBit(unsigned bit, bool state);
    void PpiOutputs();
    void PpiAck();
    // (port A handshaken: mode 2, or mode 1 as an output)
    bool PpiHandshake() const {
        const unsigned mode = (m_ppi.control >> 5) & 3;
        return mode >= 2 || (mode == 1 && !(m_ppi.control & 0x10));
    }
    struct Ppi {
        uint8_t control = 0x9B, out[3] = {}, obf = 1, ibf = 0, inte = 0, inte1 = 0, inte2 = 0, intr = 0, pc = 0xFF;
    } m_ppi;
    bool m_nmiLine = false;
    // The block checker's trial on System 16A: its 8255 writes are done (the reads that follow depend on them), and
    // what they change is put back after it; the Z80's NMI is not raised
    struct CheckSaved {
        Ppi ppi;
        bool nmiLine;
        uint8_t toSound;
        bool displayEnable, flip, rowScroll, columnScroll;
    } m_checkSaved{};
    struct CheckSaved18 {
        Io5296 io;
        uint8_t toSound;
        bool pbf;
        uint8_t vdpMixing;
        bool vdpEnable, displayEnable, flip;
        uint8_t tileBank[8];
        uint8_t spriteBank[16];
        Extra8255 extra8255;
    } m_checkSaved18{};
    bool m_checking = false;
    // A frame's clocks a line: the 68000's, the Z80's (by the board)
    double m_mainPerLine, m_soundPerLine;

    const Roms &m_roms;
    RomBoard m_board;
    std::vector<Region> m_regions; // lowest index first: the first that holds an address has it
    uint8_t m_regs[32] = {};
    M68K::Page m_programPages[256];
    bool m_haveProgramMap = false;
    uint8_t m_toSound = 0, m_fromSound = 0;
    bool m_soundIrq = false;
    unsigned m_irqFromMapper = 0;
    bool m_vblankIrq = false;
    uint8_t m_soundRam[0x2000] = {}; // (System 16's 2 KB, System 18's 8 KB)
    uint32_t m_soundBank = 0x10000;
    double m_mainCycles = 0, m_soundCycles = 0;
};

} // namespace s16
