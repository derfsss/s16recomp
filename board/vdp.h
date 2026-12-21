// SPDX-License-Identifier: GPL-3.0-only AND BSD-3-Clause
// s16recomp: System 18's 315-5313, the Mega Drive's VDP, as the 68000 sees it: its registers, its command word, its
// video, colour and scroll RAM through the data port, and its status. (Its picture, which most of the boards' games
// draw over the tiles, is not drawn yet; nor is its DMA done.)
//
// It follows MAME's 315_5313.cpp (copyright-holders: David Haywood; license: BSD-3-Clause; the notice is
// in THIRD_PARTY_NOTICES.md).
#pragma once

#include <cstdint>
#include <utility>
#include <vector>

namespace s16 {

class Vdp {
public:
    void Reset();
    // The 68000's word at `offset` (0-7, words: the data port, the control port, the H/V counter), with which halves
    // of the bus it takes. `vblank`: whether the screen is in its vertical blank now.
    uint16_t Read(unsigned offset, bool vblank);
    void Write(unsigned offset, uint16_t value, bool high, bool low);

    // The block checker's trial: what it changes is put back after it (the registers and the command kept, the
    // memories' words written logged)
    void BeginTrial();
    void EndTrial();

    template <typename Ar> void Serialize(Ar &ar) {
        ar.Pod(m_regs);
        ar.Pod(m_vram);
        ar.Pod(m_cram);
        ar.Pod(m_vsram);
        ar.Pod(m_commandPending);
        ar.Pod(m_part1);
        ar.Pod(m_part2);
        ar.Pod(m_code);
        ar.Pod(m_address);
    }

    uint8_t m_regs[0x20] = {};
    uint16_t m_vram[0x8000] = {};
    uint16_t m_cram[0x40] = {};
    uint16_t m_vsram[0x40] = {};

private:
    void ControlWrite(uint16_t data);
    void DataWrite(uint16_t data);
    uint16_t DataRead();
    void Store(uint16_t &word, uint16_t value) {
        if (m_trial) {
            m_journal.emplace_back(&word, word);
        }
        word = value;
    }
    void Next() {
        m_address = static_cast<uint16_t>(m_address + m_regs[0x0F]);
    }

    bool m_commandPending = false;
    uint16_t m_part1 = 0, m_part2 = 0;
    uint8_t m_code = 0;
    uint16_t m_address = 0;
    bool m_warnedDma = false;
    bool m_trial = false;
    std::vector<std::pair<uint16_t *, uint16_t>> m_journal;
    struct Saved {
        uint8_t regs[0x20];
        bool commandPending;
        uint16_t part1, part2;
        uint8_t code;
        uint16_t address;
    } m_saved{};
};

} // namespace s16
