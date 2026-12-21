// SPDX-License-Identifier: GPL-3.0-only AND BSD-3-Clause
// After MAME's mcs48.cpp (Dan Boris, Mirko Buffoni, Aaron Giles, Couriersud), BSD-3-Clause: see mcs48.h. The 8048's
// instructions only (no UPI-41 or 8021/8022 ones), with MAME's timer, interrupt and expander timing.
#include "mcs48.h"

#include "state.h"

namespace s16 {

namespace {
constexpr uint8_t kC = 0x80, kAc = 0x40, kF0 = 0x20, kBs = 0x10;
constexpr uint8_t kTimerOn = 1, kCounterOn = 2;
} // namespace

void Mcs48::Reset() {
    m_pc = 0;
    m_psw &= kC | kAc;
    m_f1 = false;
    m_a11 = 0;
    m_tirqEnabled = m_xirqEnabled = false;
    m_timeCount = 0;
    m_timerFlag = false;
    m_irqInProgress = false;
    m_timerOverflow = false;
    m_irqPolled = false;
    // (the bus floats; ports 1 and 2 as inputs, their latches all ones)
    P1(0xFF);
    P2(0xFF);
}

uint8_t Mcs48::ProgramRead(uint16_t address) const {
    address &= 0xFFF;
    return address < rom.size() ? rom[address] : 0x00;
}

uint8_t Mcs48::Fetch() {
    const uint16_t address = m_pc;
    m_pc = static_cast<uint16_t>(((m_pc + 1) & 0x7FF) | (m_pc & 0x800));
    return ProgramRead(address);
}

void Mcs48::Burn(int cycles) {
    if (m_timeCount) {
        bool over = false;
        if (m_timeCount & kTimerOn) {
            const uint8_t old = m_timer;
            m_prescaler = static_cast<uint8_t>(m_prescaler + cycles);
            m_timer = static_cast<uint8_t>(m_timer + (m_prescaler >> 5));
            m_prescaler &= 0x1F;
            over = m_timer < old;
        } else if (m_timeCount & kCounterOn) {
            for (int i = 0; i < cycles; i++) {
                m_t1History = static_cast<uint8_t>((m_t1History << 1) | (m_bus.Test(1) ? 1 : 0));
                if ((m_t1History & 3) == 2 && ++m_timer == 0) {
                    over = true;
                }
            }
        }
        if (over) {
            m_timerFlag = true;
            // (an overflow with the interrupt off is not kept)
            if (m_tirqEnabled) {
                m_timerOverflow = true;
            }
        }
    }
    m_cycles += cycles;
}

void Mcs48::Add(uint8_t value, bool withCarry) {
    const unsigned carry = withCarry ? (m_psw >> 7) : 0;
    const unsigned sum = m_a + value + carry;
    const unsigned low = (m_a & 0x0F) + (value & 0x0F) + carry;
    m_psw &= static_cast<uint8_t>(~(kC | kAc));
    m_psw |= static_cast<uint8_t>(((low << 2) & kAc) | ((sum >> 1) & kC));
    m_a = static_cast<uint8_t>(sum);
}

void Mcs48::Jmp(uint16_t address) {
    m_pc = static_cast<uint16_t>(address | (m_irqInProgress ? 0 : m_a11));
}

void Mcs48::PushPcPsw() {
    const uint8_t sp = m_psw & 7;
    Ram(static_cast<uint8_t>(8 + 2 * sp)) = static_cast<uint8_t>(m_pc);
    Ram(static_cast<uint8_t>(9 + 2 * sp)) = static_cast<uint8_t>(((m_pc >> 8) & 0x0F) | (m_psw & 0xF0));
    m_psw = static_cast<uint8_t>((m_psw & 0xF0) | ((sp + 1) & 7));
}

void Mcs48::Call(uint16_t address) {
    PushPcPsw();
    Jmp(address);
}

// RET (psw false) and RETR (psw true: the upper half of the PSW back too)
void Mcs48::PullPc(bool psw) {
    const uint8_t sp = (m_psw - 1) & 7;
    uint16_t pc = static_cast<uint16_t>(Ram(static_cast<uint8_t>(8 + 2 * sp)) | (Ram(static_cast<uint8_t>(9 + 2 * sp)) << 8));
    m_psw = psw ? static_cast<uint8_t>(((pc >> 8) & 0xF0) | sp) : static_cast<uint8_t>((m_psw & 0xF0) | sp);
    m_pc = pc & (m_irqInProgress ? 0x7FF : 0xFFF);
}

void Mcs48::Jcc(bool taken) {
    const uint16_t page = m_pc & 0xF00;
    const uint8_t offset = Fetch();
    if (taken) {
        m_pc = page | offset;
    }
}

// MOVD, ANLD and ORLD: the operation and port on P20-P23, PROG low, the data on P20-P23 (or read from them), PROG high
void Mcs48::Expander(ExpanderOp op, unsigned port) {
    P2(static_cast<uint8_t>((m_p2 & 0xF0) | (op << 2) | (port & 3)));
    m_bus.Prog(false);
    if (op != kRead) {
        P2(static_cast<uint8_t>((m_p2 & 0xF0) | (m_a & 0x0F)));
    } else {
        P2(m_p2 | 0x0F);
        m_a = m_bus.PortRead(2) & 0x0F;
    }
    m_bus.Prog(true);
}

bool Mcs48::CheckIrqs() {
    if (m_irqInProgress) {
        return false;
    }
    if (m_irqState && m_xirqEnabled) {
        Burn(2);
        m_irqInProgress = true;
        // (MAME's: a JNI polling the line is taken first)
        if (m_irqPolled) {
            m_pc = static_cast<uint16_t>(((m_prevPc + 1) & 0x7FF) | (m_prevPc & 0x800));
            Jcc(true);
        }
        Call(0x03);
        return true;
    }
    if (m_timerOverflow && m_tirqEnabled) {
        Burn(2);
        m_irqInProgress = true;
        Call(0x07);
        m_timerOverflow = false;
        return true;
    }
    return false;
}

int Mcs48::Step() {
    m_cycles = 0;
    CheckIrqs();
    m_irqPolled = false;
    m_prevPc = m_pc;
    const uint8_t op = Fetch();
    const unsigned r = op & 7;
    switch (op) {
    // one cycle, on A and a register or @R0/@R1
    case 0x68: case 0x69: case 0x6A: case 0x6B: case 0x6C: case 0x6D: case 0x6E: case 0x6F: Burn(1); Add(R(r), false); break;
    case 0x60: case 0x61: Burn(1); Add(Ram(R(op & 1)), false); break;
    case 0x78: case 0x79: case 0x7A: case 0x7B: case 0x7C: case 0x7D: case 0x7E: case 0x7F: Burn(1); Add(R(r), true); break;
    case 0x70: case 0x71: Burn(1); Add(Ram(R(op & 1)), true); break;
    case 0x58: case 0x59: case 0x5A: case 0x5B: case 0x5C: case 0x5D: case 0x5E: case 0x5F: Burn(1); m_a &= R(r); break;
    case 0x50: case 0x51: Burn(1); m_a &= Ram(R(op & 1)); break;
    case 0x48: case 0x49: case 0x4A: case 0x4B: case 0x4C: case 0x4D: case 0x4E: case 0x4F: Burn(1); m_a |= R(r); break;
    case 0x40: case 0x41: Burn(1); m_a |= Ram(R(op & 1)); break;
    case 0xD8: case 0xD9: case 0xDA: case 0xDB: case 0xDC: case 0xDD: case 0xDE: case 0xDF: Burn(1); m_a ^= R(r); break;
    case 0xD0: case 0xD1: Burn(1); m_a ^= Ram(R(op & 1)); break;
    case 0x18: case 0x19: case 0x1A: case 0x1B: case 0x1C: case 0x1D: case 0x1E: case 0x1F: Burn(1); R(r)++; break;
    case 0x10: case 0x11: Burn(1); Ram(R(op & 1))++; break;
    case 0xC8: case 0xC9: case 0xCA: case 0xCB: case 0xCC: case 0xCD: case 0xCE: case 0xCF: Burn(1); R(r)--; break;
    case 0xF8: case 0xF9: case 0xFA: case 0xFB: case 0xFC: case 0xFD: case 0xFE: case 0xFF: Burn(1); m_a = R(r); break;
    case 0xF0: case 0xF1: Burn(1); m_a = Ram(R(op & 1)); break;
    case 0xA8: case 0xA9: case 0xAA: case 0xAB: case 0xAC: case 0xAD: case 0xAE: case 0xAF: Burn(1); R(r) = m_a; break;
    case 0xA0: case 0xA1: Burn(1); Ram(R(op & 1)) = m_a; break;
    case 0x28: case 0x29: case 0x2A: case 0x2B: case 0x2C: case 0x2D: case 0x2E: case 0x2F: {
        Burn(1);
        const uint8_t t = m_a;
        m_a = R(r);
        R(r) = t;
        break;
    }
    case 0x20: case 0x21: {
        Burn(1);
        uint8_t &m = Ram(R(op & 1));
        const uint8_t t = m_a;
        m_a = m;
        m = t;
        break;
    }
    case 0x30: case 0x31: {
        Burn(1);
        uint8_t &m = Ram(R(op & 1));
        const uint8_t old = m;
        m = static_cast<uint8_t>((old & 0xF0) | (m_a & 0x0F));
        m_a = static_cast<uint8_t>((m_a & 0xF0) | (old & 0x0F));
        break;
    }
    // two cycles: an immediate byte
    case 0x03: Burn(2); Add(Fetch(), false); break;
    case 0x13: Burn(2); Add(Fetch(), true); break;
    case 0x53: Burn(2); m_a &= Fetch(); break;
    case 0x43: Burn(2); m_a |= Fetch(); break;
    case 0xD3: Burn(2); m_a ^= Fetch(); break;
    case 0x23: Burn(2); m_a = Fetch(); break;
    case 0xB8: case 0xB9: case 0xBA: case 0xBB: case 0xBC: case 0xBD: case 0xBE: case 0xBF: Burn(2); R(r) = Fetch(); break;
    case 0xB0: case 0xB1: Burn(2); Ram(R(op & 1)) = Fetch(); break;
    // the accumulator and flags
    case 0x27: Burn(1); m_a = 0; break;
    case 0x37: Burn(1); m_a ^= 0xFF; break;
    case 0x17: Burn(1); m_a++; break;
    case 0x07: Burn(1); m_a--; break;
    case 0x47: Burn(1); m_a = static_cast<uint8_t>((m_a << 4) | (m_a >> 4)); break;
    case 0xE7: Burn(1); m_a = static_cast<uint8_t>((m_a << 1) | (m_a >> 7)); break;
    case 0x77: Burn(1); m_a = static_cast<uint8_t>((m_a >> 1) | (m_a << 7)); break;
    case 0xF7: {
        Burn(1);
        const uint8_t c = m_a & kC;
        m_a = static_cast<uint8_t>((m_a << 1) | (m_psw >> 7));
        m_psw = static_cast<uint8_t>((m_psw & ~kC) | c);
        break;
    }
    case 0x67: {
        Burn(1);
        const uint8_t c = static_cast<uint8_t>((m_a << 7) & kC);
        m_a = static_cast<uint8_t>((m_a >> 1) | (m_psw & kC));
        m_psw = static_cast<uint8_t>((m_psw & ~kC) | c);
        break;
    }
    case 0x57:
        Burn(1);
        if ((m_a & 0x0F) > 0x09 || (m_psw & kAc)) {
            if (m_a > 0xF9) {
                m_psw |= kC;
            }
            m_a = static_cast<uint8_t>(m_a + 0x06);
        }
        if ((m_a & 0xF0) > 0x90 || (m_psw & kC)) {
            m_a = static_cast<uint8_t>(m_a + 0x60);
            m_psw |= kC;
        }
        break;
    case 0x97: Burn(1); m_psw &= static_cast<uint8_t>(~kC); break;
    case 0xA7: Burn(1); m_psw ^= kC; break;
    case 0x85: Burn(1); m_psw &= static_cast<uint8_t>(~kF0); break;
    case 0x95: Burn(1); m_psw ^= kF0; break;
    case 0xA5: Burn(1); m_f1 = false; break;
    case 0xB5: Burn(1); m_f1 = !m_f1; break;
    case 0xC7: Burn(1); m_a = m_psw | 0x08; break;
    case 0xD7: Burn(1); m_psw = m_a & static_cast<uint8_t>(~0x08); break;
    case 0xC5: Burn(1); m_psw &= static_cast<uint8_t>(~kBs); break;
    case 0xD5: Burn(1); m_psw |= kBs; break;
    case 0xE5: Burn(1); m_a11 = 0x000; break;
    case 0xF5: Burn(1); m_a11 = 0x800; break;
    // interrupts, the timer
    case 0x05: Burn(1); m_xirqEnabled = true; break;
    case 0x15: Burn(1); m_xirqEnabled = false; break;
    case 0x25: Burn(1); m_tirqEnabled = true; break;
    case 0x35: Burn(1); m_tirqEnabled = false; m_timerOverflow = false; break;
    case 0x42: Burn(1); m_a = m_timer; break;
    case 0x62: Burn(1); m_timer = m_a; break;
    case 0x55: Burn(1); m_timeCount = kTimerOn; m_prescaler = 0; break;
    case 0x45:
        Burn(1);
        if (!(m_timeCount & kCounterOn)) {
            m_t1History = m_bus.Test(1) ? 1 : 0;
        }
        m_timeCount = kCounterOn;
        break;
    case 0x65: Burn(1); m_timeCount = 0; break;
    case 0x75: Burn(1); break; // (ENT0 CLK: T0 as a clock output, not used here)
    // jumps and calls
    case 0x04: case 0x24: case 0x44: case 0x64: case 0x84: case 0xA4: case 0xC4: case 0xE4: {
        Burn(2);
        const uint8_t low = Fetch();
        Jmp(static_cast<uint16_t>(((op & 0xE0) << 3) | low));
        break;
    }
    case 0x14: case 0x34: case 0x54: case 0x74: case 0x94: case 0xB4: case 0xD4: case 0xF4: {
        Burn(2);
        const uint8_t low = Fetch();
        Call(static_cast<uint16_t>(((op & 0xE0) << 3) | low));
        break;
    }
    case 0xB3: Burn(2); m_pc = static_cast<uint16_t>((m_pc & 0xF00) | ProgramRead(static_cast<uint16_t>((m_pc & 0xF00) | m_a))); break;
    case 0x83: Burn(2); PullPc(false); break;
    case 0x93: Burn(2); m_irqInProgress = false; PullPc(true); break;
    case 0xE8: case 0xE9: case 0xEA: case 0xEB: case 0xEC: case 0xED: case 0xEE: case 0xEF: Burn(2); Jcc(--R(r) != 0); break;
    case 0x12: case 0x32: case 0x52: case 0x72: case 0x92: case 0xB2: case 0xD2: case 0xF2:
        Burn(2);
        Jcc((m_a >> (op >> 5)) & 1);
        break;
    case 0xF6: Burn(2); Jcc(m_psw & kC); break;
    case 0xE6: Burn(2); Jcc(!(m_psw & kC)); break;
    case 0xB6: Burn(2); Jcc(m_psw & kF0); break;
    case 0x76: Burn(2); Jcc(m_f1); break;
    case 0x86: Burn(2); m_irqPolled = !m_irqState; Jcc(m_irqState); break;
    case 0x26: Burn(2); Jcc(!m_bus.Test(0)); break;
    case 0x36: Burn(2); Jcc(m_bus.Test(0)); break;
    case 0x46: Burn(2); Jcc(!m_bus.Test(1)); break;
    case 0x56: Burn(2); Jcc(m_bus.Test(1)); break;
    case 0x16: {
        Burn(2);
        const bool flag = m_timerFlag;
        Jcc(flag);
        m_timerFlag = false;
        break;
    }
    case 0x96: Burn(2); Jcc(m_a != 0); break;
    case 0xC6: Burn(2); Jcc(m_a == 0); break;
    // tables in the program
    case 0xA3: Burn(2); m_a = ProgramRead(static_cast<uint16_t>((m_pc & 0xF00) | m_a)); break;
    case 0xE3: Burn(2); m_a = ProgramRead(static_cast<uint16_t>(0x300 | m_a)); break;
    // the bus, the ports, the expander
    case 0x08: Burn(2); m_a = m_bus.BusRead(); break;
    case 0x02: Burn(2); m_bus.BusWrite(m_a); break;
    case 0x88: Burn(2); m_bus.BusWrite(m_bus.BusRead() | Fetch()); break;
    case 0x98: Burn(2); m_bus.BusWrite(m_bus.BusRead() & Fetch()); break;
    case 0x80: case 0x81: Burn(2); m_a = m_bus.ExtRead(R(op & 1)); break;
    case 0x90: case 0x91: Burn(2); m_bus.ExtWrite(R(op & 1), m_a); break;
    case 0x09: Burn(2); m_a = m_bus.PortRead(1) & m_p1; break;
    case 0x0A: Burn(2); m_a = m_bus.PortRead(2) & m_p2; break;
    case 0x39: Burn(2); P1(m_a); break;
    case 0x3A: Burn(2); P2(m_a); break;
    case 0x89: Burn(2); P1(m_p1 | Fetch()); break;
    case 0x8A: Burn(2); P2(m_p2 | Fetch()); break;
    case 0x99: Burn(2); P1(m_p1 & Fetch()); break;
    case 0x9A: Burn(2); P2(m_p2 & Fetch()); break;
    case 0x0C: case 0x0D: case 0x0E: case 0x0F: Burn(2); Expander(kRead, op & 3); break;
    case 0x3C: case 0x3D: case 0x3E: case 0x3F: Burn(2); Expander(kWrite, op & 3); break;
    case 0x8C: case 0x8D: case 0x8E: case 0x8F: Burn(2); Expander(kOr, op & 3); break;
    case 0x9C: case 0x9D: case 0x9E: case 0x9F: Burn(2); Expander(kAnd, op & 3); break;
    case 0x00: Burn(1); break;
    default: Burn(1); break; // (an illegal opcode)
    }
    return m_cycles;
}

void Mcs48::Serialize(cps2recomp::Archive &ar) {
    ar.Mark(0x4D435334); // "MCS4"
    ar.Pod(m_pc);
    ar.Pod(m_prevPc);
    ar.Pod(m_a11);
    ar.Pod(m_a);
    ar.Pod(m_psw);
    ar.Pod(m_p1);
    ar.Pod(m_p2);
    ar.Pod(m_timer);
    ar.Pod(m_prescaler);
    ar.Pod(m_t1History);
    ar.Pod(m_timeCount);
    ar.Pod(m_f1);
    ar.Pod(m_irqState);
    ar.Pod(m_irqInProgress);
    ar.Pod(m_irqPolled);
    ar.Pod(m_xirqEnabled);
    ar.Pod(m_tirqEnabled);
    ar.Pod(m_timerFlag);
    ar.Pod(m_timerOverflow);
    ar.Pod(m_ram);
}

} // namespace s16
