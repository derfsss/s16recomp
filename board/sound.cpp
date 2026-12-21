// SPDX-License-Identifier: GPL-3.0-only AND BSD-3-Clause
// After cps2recomp's machine/cps1_sound.cpp (Tommy McLeroy, GPL-3.0-only), its YM2151 timing; the uPD7759 in place
// of the OKI. System 16A's uPD7751 and its 8243 port expander are wired as MAME's segas16a.cpp and i8243.cpp have them
// (Aaron Giles), BSD-3-Clause: see THIRD_PARTY_NOTICES.md.
#include "sound.h"

#include "../cpu/mcs48.h"
#include "../cpu/state.h"
#include "../third_party/ymfm_opm.h"

#include <algorithm>
#include <iterator>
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
// The uPD7751 at 6 MHz, a machine cycle every 15 of its clocks; its DAC's share of the mix
constexpr uint64_t k7751Clock = 6000000;
constexpr int32_t k7751Share = 40;

// System 16A's uPD7751: its pins (MAME's upd7751_* handlers) and the 8243 on its P2 and PROG
struct N7751 : s16::Mcs48Bus {
    N7751() : cpu(*this) {}
    s16::Mcs48 cpu;
    std::vector<uint8_t> samples;
    uint32_t romAddress = 0;
    uint8_t command = 0, dac = 0xFF;
    bool reset = false; // (its /RESET held low)
    // the 8243: its four ports, the nibble the 8048 drives on P20-P23 and the one it drives back, the operation
    uint8_t ports[4] = {}, p2In = 0, p2Out = 0x0F, opcode = 0;
    bool prog = true;

    uint8_t BusRead() override {
        return romAddress < samples.size() ? samples[romAddress] : 0xFF;
    }
    uint8_t PortRead(unsigned port) override {
        // P24-P26 the Z80's command, P20-P23 the 8243 (P27 /BUSY is an output only: read high)
        return port == 2 ? static_cast<uint8_t>(0x80 | ((command & 7) << 4) | (p2Out & 0x0F)) : 0xFF;
    }
    void PortWrite(unsigned port, uint8_t value) override {
        if (port == 1) {
            dac = value;
        } else {
            p2In = value & 0x0F;
        }
    }
    void Prog(bool high) override {
        if (prog && !high) {
            opcode = p2In;
            // (a read: the port onto P20-P23; nothing drives the ports' pins here, so it is what was written)
            p2Out = (opcode >> 2) == 0 ? (ports[opcode & 3] & 0x0F) : 0x0F;
        } else if (!prog && high) {
            uint8_t &p = ports[opcode & 3];
            switch (opcode >> 2) {
            case 0: p2Out = 0x0F; break;
            case 1: p = p2In; break;
            case 2: p |= p2In; break;
            case 3: p &= p2In; break;
            }
            if (opcode >> 2) {
                // P4-P7: the sample ROM's address lines 0-3, 4-7, 8-11, 12-13
                const unsigned shift = (opcode & 3) * 4;
                const uint32_t mask = (0xFu << shift) & 0x3FFF;
                romAddress = (romAddress & ~mask) | ((static_cast<uint32_t>(p) << shift) & mask);
            }
        }
        prog = high;
    }
    bool Test(unsigned which) override {
        return false; // (T1 "TEST" to ground; T0 not connected)
    }
};
} // namespace

struct Sound::Chips : public ymfm::ymfm_interface {
    Chips() : ym(*this) {}
    ymfm::ym2151 ym;
    Upd7759 upd;

    std::unique_ptr<N7751> n7751;
    uint64_t n7751At16 = kNever, n7751Cycle16 = 0; // (sixteenths of the Z80's clocks)
    int32_t ymShare = 43;
    uint64_t z80Clock = kZ80Clock, ymSample = 64 * kZ80Clock / kYmClock;
    uint64_t now = 0;
    uint64_t timerAt[2] = {kNever, kNever};
    uint64_t ymAt = ymSample;
    uint64_t updAt16 = kNever; // (sixteenths of the Z80's clocks)
    uint64_t outCount = 0;
    int64_t ymSum = 0;
    int32_t ymCount = 0, ymLast = 0;

    // The YM2151's output port, CT1 and CT2: the uPD7751's /RESET and /INT
    void ymfm_external_write(ymfm::access_class type, uint32_t address, uint8_t data) override {
        if (type != ymfm::ACCESS_IO || !n7751) {
            return;
        }
        // (as MAME has a reset line: held low, the chip stops where it is, its ports as they are; let go, it starts
        // again from its reset)
        const bool reset = !(data & 0x01);
        if (reset && !n7751->reset) {
            n7751At16 = kNever;
        } else if (!reset && n7751->reset) {
            n7751->cpu.Reset();
            n7751At16 = now * 16;
        }
        n7751->reset = reset;
        n7751->cpu.SetIrq(!(data & 0x02));
    }
    uint64_t N7751At() const {
        return n7751At16 == kNever ? kNever : (n7751At16 + 15) / 16;
    }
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
    if (N7751 *n = m->n7751.get()) {
        n->romAddress = 0;
        n->command = 0;
        n->reset = false;
        std::fill(std::begin(n->ports), std::end(n->ports), 0);
        n->p2In = 0;
        n->p2Out = 0x0F;
        n->opcode = 0;
        n->prog = true;
        n->cpu.Reset(); // (its P1 all ones: the DAC at FF)
        n->cpu.SetIrq(false);
        m->n7751Cycle16 = 15 * 16 * m->z80Clock / k7751Clock;
        m->n7751At16 = 0;
    }
    audio.clear();
}

void Sound::Set7751(const std::vector<uint8_t> &program, const std::vector<uint8_t> &samples) {
    m->n7751 = std::make_unique<N7751>();
    m->n7751->cpu.rom = program;
    m->n7751->samples = samples;
    m->ymShare = 43;
    Reset();
}

void Sound::Command7751(uint8_t value, uint64_t now) {
    RunTo(now);
    N7751 *n = m->n7751.get();
    if (!n) {
        return;
    }
    const size_t roms = n->samples.size() / 0x8000;
    n->romAddress = (n->romAddress & 0x3FFF) | ((value & 0x01u) << 14);
    if (!(value & 0x04) && roms >= 2) n->romAddress |= 0x08000;
    if (!(value & 0x08) && roms >= 3) n->romAddress |= 0x10000;
    if (!(value & 0x10) && roms >= 4) n->romAddress |= 0x18000;
    n->command = value >> 5;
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
    return std::min({m->timerAt[0], m->timerAt[1], m->ymAt, m->UpdAt(), m->OutAt(), m->N7751At()});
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
        } else if (c.N7751At() == at) {
            // its instructions up to the next of the other events
            const uint64_t until = std::min({c.timerAt[0], c.timerAt[1], c.ymAt, c.UpdAt(), c.OutAt(), now});
            do {
                c.n7751At16 += static_cast<uint64_t>(c.n7751->cpu.Step()) * c.n7751Cycle16;
            } while (c.N7751At() <= until);
        } else {
            // the output: the YM2151's samples since the last averaged, with the uPD7759's as it is now
            const int32_t ym = c.ymCount ? static_cast<int32_t>(c.ymSum / c.ymCount) : c.ymLast;
            c.ymSum = 0;
            c.ymCount = 0;
            int32_t mix = (ym * c.ymShare + c.upd.Sample() * 128 * kUpdShare) / 100;
            if (c.n7751) {
                // (MAME's 8-bit DAC: -1 to 255/128 - 1)
                mix += (static_cast<int32_t>(c.n7751->dac) - 128) * 256 * k7751Share / 100;
            }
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
    if (N7751 *n = m->n7751.get()) {
        n->cpu.Serialize(ar);
        ar.Pod(n->romAddress);
        ar.Pod(n->command);
        ar.Pod(n->dac);
        ar.Pod(n->reset);
        ar.Pod(n->ports);
        ar.Pod(n->p2In);
        ar.Pod(n->p2Out);
        ar.Pod(n->opcode);
        ar.Pod(n->prog);
        ar.Pod(m->n7751At16);
    }
}

} // namespace s16
