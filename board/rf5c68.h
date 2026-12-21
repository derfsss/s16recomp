// SPDX-License-Identifier: GPL-3.0-only AND BSD-3-Clause
// s16recomp: System 18's RF5C68, eight channels of 8-bit samples (sign and magnitude) from its own 64 KB of RAM, which
// the Z80 fills. A sample every 384 of its clocks; its output 10 bits a side.
//
// It follows MAME's rf5c68.cpp (copyright-holders: Olivier Galibert, Aaron Giles; license: BSD-3-Clause; the notice
// is in THIRD_PARTY_NOTICES.md).
#pragma once

#include <cstdint>

namespace s16 {

class Rf5c68 {
public:
    void Reset();
    // The Z80's window: the registers (0-8), the RAM's 4 KB bank
    void WriteRegister(unsigned offset, uint8_t value);
    uint8_t ReadRam(unsigned offset) const {
        return m_ram[(m_wbank | (offset & 0xFFF)) & 0xFFFF];
    }
    void WriteRam(unsigned offset, uint8_t value) {
        m_ram[(m_wbank | (offset & 0xFFF)) & 0xFFFF] = value;
    }
    // The next sample: left and right, each as MAME's stream has it (-32768 to 32767, the low 6 bits clear)
    void Generate(int32_t &left, int32_t &right);

    template <typename Ar> void Serialize(Ar &ar) {
        ar.Pod(m_chan);
        ar.Pod(m_cbank);
        ar.Pod(m_wbank);
        ar.Pod(m_enable);
        ar.Pod(m_ram);
    }

private:
    struct Channel {
        uint8_t enable = 0, env = 0, pan = 0, start = 0;
        uint32_t addr = 0;
        uint16_t step = 0, loopst = 0;
    };
    Channel m_chan[8];
    uint8_t m_cbank = 0;
    uint32_t m_wbank = 0;
    uint8_t m_enable = 0;
    uint8_t m_ram[0x10000] = {};
};

} // namespace s16
