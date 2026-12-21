// SPDX-License-Identifier: GPL-3.0-only AND BSD-3-Clause
// After MAME's 315_5313.cpp (David Haywood), BSD-3-Clause: see vdp.h.
#include "vdp.h"

#include <algorithm>
#include <cstdio>
#include <iterator>

namespace s16 {

void Vdp::Reset() {
    // (MAME's: its memories and registers as they were; the command forgotten)
    m_commandPending = false;
}

void Vdp::BeginTrial() {
    std::copy(std::begin(m_regs), std::end(m_regs), m_saved.regs);
    m_saved.commandPending = m_commandPending;
    m_saved.part1 = m_part1;
    m_saved.part2 = m_part2;
    m_saved.code = m_code;
    m_saved.address = m_address;
    m_journal.clear();
    m_trial = true;
}

void Vdp::EndTrial() {
    for (auto it = m_journal.rbegin(); it != m_journal.rend(); ++it) {
        *it->first = it->second;
    }
    m_journal.clear();
    std::copy(std::begin(m_saved.regs), std::end(m_saved.regs), m_regs);
    m_commandPending = m_saved.commandPending;
    m_part1 = m_saved.part1;
    m_part2 = m_saved.part2;
    m_code = m_saved.code;
    m_address = m_saved.address;
    m_trial = false;
}

void Vdp::ControlWrite(uint16_t data) {
    if (m_commandPending) {
        // the command's second word: its code's upper bits, the address's top two
        m_commandPending = false;
        m_part2 = data;
    } else if ((data & 0xC000) == 0x8000) {
        // a register
        const unsigned reg = (data >> 8) & 0x1F;
        // (in mode 4, registers past 10 are not written)
        if ((m_regs[0x01] & 0x04) || reg <= 10) {
            m_regs[reg] = static_cast<uint8_t>(data);
        }
        m_code = 0;
        m_address = 0;
        return;
    } else {
        m_commandPending = true;
        m_part1 = data;
    }
    m_code = static_cast<uint8_t>(((m_part1 & 0xC000) >> 14) | ((m_part2 & 0x00F0) >> 2));
    m_address = static_cast<uint16_t>((m_part1 & 0x3FFF) | ((m_part2 & 0x0003) << 14));
    if (!m_commandPending && (m_code & 0x20) && (m_regs[0x01] & 0x10) && !m_warnedDma) {
        fprintf(stderr, "the VDP: a DMA (not done yet)\n");
        m_warnedDma = true;
    }
}

void Vdp::DataWrite(uint16_t data) {
    m_commandPending = false;
    switch (m_code & 0x0F) {
    case 0x01:
        // video RAM (a byte address swaps the bytes)
        if (m_address & 1) {
            data = static_cast<uint16_t>((data >> 8) | (data << 8));
        }
        Store(m_vram[(m_address >> 1) & 0x7FFF], data);
        Next();
        break;
    case 0x03:
        Store(m_cram[(m_address & 0x7E) >> 1], data);
        Next();
        break;
    case 0x05:
        Store(m_vsram[(m_address & 0x7E) >> 1], data);
        Next();
        break;
    }
}

uint16_t Vdp::DataRead() {
    m_commandPending = false;
    uint16_t value = 0;
    switch (m_code & 0x0F) {
    case 0x00: value = m_vram[(m_address & 0xFFFE) >> 1]; Next(); break;
    case 0x04: value = m_vsram[(m_address & 0x7E) >> 1]; Next(); break;
    case 0x08: value = m_cram[(m_address & 0x7E) >> 1]; Next(); break;
    }
    return value;
}

uint16_t Vdp::Read(unsigned offset, bool vblank) {
    switch (offset & 7) {
    case 0:
    case 1: return DataRead();
    case 2:
    case 3: {
        // the status: always 0011 01, the FIFO empty, the vertical blank (or the display off)
        m_commandPending = false;
        const bool blank = vblank || !(m_regs[0x01] & 0x40);
        return static_cast<uint16_t>(0x3400 | 0x0200 | (blank ? 0x0008 : 0));
    }
    default: return 0; // (the H/V counter: not kept)
    }
}

void Vdp::Write(unsigned offset, uint16_t value, bool high, bool low) {
    switch (offset & 7) {
    case 0:
    case 1:
        // (a byte to the data port is written to both halves)
        if (!high) {
            value = static_cast<uint16_t>((value & 0x00FF) | (value << 8));
        } else if (!low) {
            value = static_cast<uint16_t>((value & 0xFF00) | (value >> 8));
        }
        DataWrite(value);
        break;
    case 2:
    case 3: ControlWrite(value); break;
    }
}

} // namespace s16
