// SPDX-License-Identifier: BSD-3-Clause
// The NEC uPD7759 ADPCM speech chip, in slave mode (as System 16B uses it: no ROM of its own; the Z80 hands it each
// byte when it raises DRQ).
//
// Ported from MAME's src/devices/sound/upd7759.cpp (license: BSD-3-Clause; copyright-holders: Juergen Buchmueller,
// Mike Balfour, Howie Cohen, Olivier Galibert, Aaron Giles): the stand-alone mode and the uPD7756 left out. The
// notice is in THIRD_PARTY_NOTICES.md.
#pragma once

#include <cstdint>

namespace s16 {

class Upd7759 {
public:
    static constexpr uint32_t kClock = 640000;

    void Reset();
    // The lines and the data port, as the board drives them
    void SetReset(bool high);
    void SetMd(bool high);
    void Write(uint8_t value) {
        m_fifoIn = value;
    }
    // /BUSY: true when idle
    bool NotBusy() const {
        return m_state == kIdle;
    }
    bool Drq() const {
        return m_drq;
    }

    // Clocks (of kClock) until the chip next does something; 0 when it is idle and waits for nothing
    int32_t ClocksLeft() const {
        return m_timerOn ? m_clocksLeft : 0;
    }
    bool TimerOn() const {
        return m_timerOn;
    }
    // The timer ran out: the next step. Returns true when DRQ went up.
    bool Advance();
    // The output: the last sample while it plays, otherwise silence (MAME's scale: a 16-bit sample is this * 128)
    int16_t Sample() const {
        return m_state == kIdle ? 0 : m_sample;
    }
    // (save states: the chip is plain values, kept whole)
    template <typename Ar> void Serialize(Ar &ar) {
        ar.Pod(*this);
    }

private:
    enum : int8_t {
        kIdle, kDropDrq, kStart, kFirstReq, kLastSample, kDummy1, kAddrMsb, kAddrLsb, kDummy2, kBlockHeader,
        kNibbleCount, kNibbleMsn, kNibbleLsn
    };
    void AdvanceState();
    void UpdateAdpcm(int data);
    void DeviceReset();

    uint8_t m_fifoIn = 0;
    bool m_reset = true, m_drq = false, m_md = true, m_slave = false;
    bool m_timerOn = false;
    int8_t m_state = kIdle;
    int32_t m_clocksLeft = 0;
    uint16_t m_nibblesLeft = 0;
    uint8_t m_repeatCount = 0;
    int8_t m_postDrqState = 0;
    int32_t m_postDrqClocks = 0;
    uint8_t m_reqSample = 0, m_lastSample = 0, m_blockHeader = 0, m_sampleRate = 0, m_firstValidHeader = 0;
    uint32_t m_offset = 0, m_repeatOffset = 0;
    int8_t m_adpcmState = 0;
    uint8_t m_adpcmData = 0;
    int16_t m_sample = 0;
};

} // namespace s16
