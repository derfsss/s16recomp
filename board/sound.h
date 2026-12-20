// SPDX-License-Identifier: GPL-3.0-only
// s16recomp: System 16B's sound chips on the Z80's side: a YM2151 (ymfm's, at 4 MHz) and a uPD7759 (at 640 kHz),
// timed in the Z80's clocks (5 MHz; System 16A's 4 MHz, SetZ80Clock) and mixed to one 44.1 kHz channel as MAME's driver mixes them without its
// netlist (the YM2151 at 0.43, the uPD7759 at 0.48).
#pragma once

#include "upd7759.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace cps2recomp {
class Archive;
}

namespace s16 {

class Sound {
public:
    static constexpr uint64_t kZ80Clock = 5000000;
    static constexpr uint32_t kSampleRate = 44100;

    Sound();
    // The Z80's clock, which the times given are in (kZ80Clock unless set)
    void SetZ80Clock(uint64_t hz);
    // The YM2151's share of the mix, in hundredths (MAME's route: 43 on System 16B, 50 on a System 16A board with
    // no uPD7751)
    void SetYmShare(int32_t hundredths);
    ~Sound();
    void Reset();

    // The Z80's accesses, at its clock `now`
    void WriteYm(unsigned port, uint8_t value, uint64_t now);
    uint8_t ReadYm(uint64_t now);
    // The uPD7759's control (MAME's upd7759_control_w: D7 /MD, D6 /RESET) and data port, and its /BUSY
    void UpdControl(uint8_t value, uint64_t now);
    void UpdWrite(uint8_t value, uint64_t now);
    bool UpdNotBusy(uint64_t now);

    // Runs the chips to `now`; samples go to `audio`, and `drq` is called each time the uPD7759 raises DRQ (the
    // board turns it into the Z80's NMI)
    void RunTo(uint64_t now);
    uint64_t NextEvent() const;
    std::function<void()> drq;
    std::vector<int16_t> audio;
    // Save states (cpu/state.h)
    void Serialize(cps2recomp::Archive &ar);

private:
    struct Chips;
    std::unique_ptr<Chips> m;
};

} // namespace s16
