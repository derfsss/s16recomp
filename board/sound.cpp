// SPDX-License-Identifier: GPL-3.0-only
// After cps2recomp's machine/cps1_sound.cpp (Tommy McLeroy, GPL-3.0-only), its YM2151 timing; the uPD7759 in place
// of the OKI.
#include "sound.h"

#include "../cpu/state.h"
#include "../third_party/ymfm_opm.h"

#include <algorithm>
#include <limits>

namespace s16 {

namespace {
constexpr uint64_t kNever = std::numeric_limits<uint64_t>::max();
// The YM2151 at 4 MHz makes a sample every 64 of its clocks: 80 of the Z80's 5 MHz ones (64 of System 16A's 4 MHz
// ones). Its timers count in its own clocks too: 5/4 of the Z80's (or the same).
constexpr uint64_t kYmClock = 4000000;
// The uPD7759's clock, 640 kHz, is 125/16 of the Z80's: its times are kept in sixteenths of the Z80's clocks
constexpr uint64_t kUpdTicks = 125;
constexpr int32_t kUpdShare = 48;
} // namespace

struct Sound::Chips : public ymfm::ymfm_interface {
    Chips() : ym(*this) {}
    ymfm::ym2151 ym;
    Upd7759 upd;

    int32_t ymShare = 43;
    uint64_t z80Clock = kZ80Clock, ymSample = 64 * kZ80Clock / kYmClock;
    uint64_t now = 0;
    uint64_t timerAt[2] = {kNever, kNever};
    uint64_t ymAt = ymSample;
    uint64_t updAt16 = kNever; // (sixteenths of the Z80's clocks)
    uint64_t outCount = 0;
    int64_t ymSum = 0;
    int32_t ymCount = 0, ymLast = 0;

    void ymfm_set_timer(uint32_t tnum, int32_t duration) override {
        timerAt[tnum] = duration < 0 ? kNever : now + static_cast<uint64_t>(duration) * z80Clock / kYmClock;
    }
    void Expire(uint32_t which) {
        m_engine->engine_timer_expired(which);
    }
    uint64_t OutAt() const {
        return (outCount + 1) * z80Clock / kSampleRate;
    }
    uint64_t UpdAt() const {
        return updAt16 == kNever ? kNever : (updAt16 + 15) / 16;
    }
    void ScheduleUpd(uint64_t from16) {
        updAt16 = upd.TimerOn() ? from16 + static_cast<uint64_t>(std::max(upd.ClocksLeft(), 0)) * kUpdTicks : kNever;
    }
};

Sound::Sound() : m(std::make_unique<Chips>()) {
    Reset();
}
Sound::~Sound() = default;

void Sound::SetYmShare(int32_t hundredths) {
    m->ymShare = hundredths;
}

void Sound::SetZ80Clock(uint64_t hz) {
    m->z80Clock = hz;
    m->ymSample = 64 * hz / kYmClock;
    Reset();
}

void Sound::Reset() {
    m->ym.reset();
    m->upd.Reset();
    m->now = 0;
    m->timerAt[0] = m->timerAt[1] = kNever;
    m->ymAt = m->ymSample;
    m->updAt16 = kNever;
    m->outCount = 0;
    m->ymSum = 0;
    m->ymCount = m->ymLast = 0;
    audio.clear();
}

void Sound::WriteYm(unsigned port, uint8_t value, uint64_t now) {
    RunTo(now);
    m->now = now;
    if (port == 0) {
        m->ym.write_address(value);
    } else {
        m->ym.write_data(value);
    }
}

uint8_t Sound::ReadYm(uint64_t now) {
    RunTo(now);
    return m->ym.read_status();
}

void Sound::UpdControl(uint8_t value, uint64_t now) {
    RunTo(now);
    // (in this order: /MD going low as /RESET does starts nothing)
    const bool wasOn = m->upd.TimerOn();
    m->upd.SetMd(!(value & 0x80));
    m->upd.SetReset(value & 0x40);
    if (!m->upd.TimerOn()) {
        m->updAt16 = kNever;
    } else if (!wasOn) {
        m->ScheduleUpd(now * 16); // (started: at once)
    }
}

void Sound::UpdWrite(uint8_t value, uint64_t now) {
    RunTo(now);
    m->upd.Write(value);
}

bool Sound::UpdNotBusy(uint64_t now) {
    RunTo(now);
    return m->upd.NotBusy();
}

uint64_t Sound::NextEvent() const {
    return std::min({m->timerAt[0], m->timerAt[1], m->ymAt, m->UpdAt(), m->OutAt()});
}

void Sound::RunTo(uint64_t now) {
    Chips &c = *m;
    for (;;) {
        const uint64_t at = NextEvent();
        if (at > now) {
            break;
        }
        if (c.timerAt[0] == at || c.timerAt[1] == at) {
            c.now = at; // (the chip restarts the timer from here)
            const uint32_t which = c.timerAt[0] == at ? 0 : 1;
            c.timerAt[which] = kNever;
            c.Expire(which);
        } else if (c.ymAt == at) {
            ymfm::ym2151::output_data out;
            c.ym.generate(&out);
            c.ymLast = out.data[0] + out.data[1];
            c.ymSum += c.ymLast;
            c.ymCount++;
            c.ymAt += c.ymSample;
        } else if (c.UpdAt() == at) {
            const uint64_t from16 = c.updAt16;
            if (c.upd.Advance() && drq) {
                drq();
            }
            c.ScheduleUpd(from16);
        } else {
            // the output: the YM2151's samples since the last averaged, with the uPD7759's as it is now
            const int32_t ym = c.ymCount ? static_cast<int32_t>(c.ymSum / c.ymCount) : c.ymLast;
            c.ymSum = 0;
            c.ymCount = 0;
            const int32_t mix = (ym * c.ymShare + c.upd.Sample() * 128 * kUpdShare) / 100;
            audio.push_back(static_cast<int16_t>(std::clamp(mix, -32768, 32767)));
            c.outCount++;
        }
    }
}

// The YM2151 as ymfm keeps it, the uPD7759, and the timing (as cps2recomp's Cps1Sound::Serialize)
void Sound::Serialize(cps2recomp::Archive &ar) {
    ar.Mark(0x53313653); // "S16S"
    std::vector<uint8_t> chip;
    if (ar.Saving()) {
        ymfm::ymfm_saved_state state(chip, true);
        m->ym.save_restore(state);
    }
    ar.Vec(chip);
    if (!ar.Saving() && ar.Ok()) {
        ymfm::ymfm_saved_state state(chip, false);
        m->ym.save_restore(state);
    }
    m->upd.Serialize(ar);
    ar.Pod(m->now);
    ar.Pod(m->timerAt);
    ar.Pod(m->ymAt);
    ar.Pod(m->updAt16);
    ar.Pod(m->outCount);
    ar.Pod(m->ymSum);
    ar.Pod(m->ymCount);
    ar.Pod(m->ymLast);
}

} // namespace s16
