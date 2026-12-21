// SPDX-License-Identifier: GPL-3.0-only AND BSD-3-Clause
// After MAME's rf5c68.cpp (Olivier Galibert, Aaron Giles), BSD-3-Clause: see rf5c68.h.
#include "rf5c68.h"

#include <algorithm>
#include <iterator>

namespace s16 {

void Rf5c68::Reset() {
    // (MAME's device has no reset: its state is as it starts, zeros; the RAM as it was, zeros at first)
    std::fill(std::begin(m_chan), std::end(m_chan), Channel{});
    m_cbank = 0;
    m_wbank = 0;
    m_enable = 0;
}

void Rf5c68::WriteRegister(unsigned offset, uint8_t value) {
    Channel &chan = m_chan[m_cbank];
    switch (offset) {
    case 0x00: chan.env = value; break;
    case 0x01: chan.pan = value; break;
    case 0x02: chan.step = static_cast<uint16_t>((chan.step & 0xFF00) | value); break;
    case 0x03: chan.step = static_cast<uint16_t>((chan.step & 0x00FF) | (value << 8)); break;
    case 0x04: chan.loopst = static_cast<uint16_t>((chan.loopst & 0xFF00) | value); break;
    case 0x05: chan.loopst = static_cast<uint16_t>((chan.loopst & 0x00FF) | (value << 8)); break;
    case 0x06:
        chan.start = value;
        if (!chan.enable) {
            chan.addr = static_cast<uint32_t>(chan.start) << (8 + 11);
        }
        break;
    case 0x07:
        m_enable = (value >> 7) & 1;
        if (value & 0x40) {
            m_cbank = value & 7;
        } else {
            m_wbank = static_cast<uint32_t>(value & 0x0F) << 12;
        }
        break;
    case 0x08:
        for (int i = 0; i < 8; i++) {
            m_chan[i].enable = (~value >> i) & 1;
            if (!m_chan[i].enable) {
                m_chan[i].addr = static_cast<uint32_t>(m_chan[i].start) << (8 + 11);
            }
        }
        break;
    }
}

void Rf5c68::Generate(int32_t &left, int32_t &right) {
    left = right = 0;
    if (!m_enable) {
        return;
    }
    for (Channel &chan : m_chan) {
        if (!chan.enable) {
            continue;
        }
        const int lv = (chan.pan & 0x0F) * chan.env;
        const int rv = ((chan.pan >> 4) & 0x0F) * chan.env;
        int sample = m_ram[(chan.addr >> 11) & 0xFFFF];
        if (sample == 0xFF) {
            chan.addr = static_cast<uint32_t>(chan.loopst) << 11;
            sample = m_ram[(chan.addr >> 11) & 0xFFFF];
            if (sample == 0xFF) {
                continue; // (looped to a loop point: silent, where it is)
            }
        }
        chan.addr += chan.step;
        if (sample & 0x80) {
            sample &= 0x7F;
            left += (sample * lv) >> 5;
            right += (sample * rv) >> 5;
        } else {
            left -= (sample * lv) >> 5;
            right -= (sample * rv) >> 5;
        }
    }
    // (10 bits out: the low 6 clear, then as MAME's put_int_clamp)
    left = std::clamp(left & ~0x3F, -32768, 32767);
    right = std::clamp(right & ~0x3F, -32768, 32767);
}

} // namespace s16
