// SPDX-License-Identifier: GPL-3.0-only AND BSD-3-Clause
// The 8048 (MCS-48) as System 16A's uPD7751 sample player has it: 1 KB of program ROM inside, 64 bytes of RAM. After
// MAME's mcs48.cpp (Dan Boris, Mirko Buffoni, Aaron Giles, Couriersud), BSD-3-Clause: see THIRD_PARTY_NOTICES.md.
//
// An interpreter: Step runs one instruction (or takes an interrupt first) and says how many machine cycles it took
// (one machine cycle is 15 of the chip's clocks).
#pragma once

#include <cstdint>
#include <vector>

namespace cps2recomp {
class Archive;
}

namespace s16 {

// What the chip's pins are connected to
struct Mcs48Bus {
    virtual ~Mcs48Bus() = default;
    virtual uint8_t BusRead() { return 0xFF; }  // INS A,BUS
    virtual void BusWrite(uint8_t value) {}     // OUTL BUS,A
    virtual uint8_t ExtRead(uint8_t address) { return 0x00; } // MOVX: the external RAM (none on System 16A)
    virtual void ExtWrite(uint8_t address, uint8_t value) {}
    virtual uint8_t PortRead(unsigned port) { return 0xFF; } // P1, P2 (as the pins are driven from outside)
    virtual void PortWrite(unsigned port, uint8_t value) {}  // P1, P2 latches
    virtual void Prog(bool high) {}             // the PROG pin (an 8243 port expander's strobe)
    virtual bool Test(unsigned which) { return false; }      // T0, T1
};

class Mcs48 {
public:
    explicit Mcs48(Mcs48Bus &bus) : m_bus(bus) {}
    // The program ROM inside (1 KB on the 8048)
    std::vector<uint8_t> rom;

    void Reset();
    int Step();
    // The /INT pin, low (true) asks for the external interrupt
    void SetIrq(bool asserted) { m_irqState = asserted; }

    void Serialize(cps2recomp::Archive &ar);

private:
    enum ExpanderOp : uint8_t { kRead = 0, kWrite = 1, kOr = 2, kAnd = 3 };

    uint8_t Fetch();
    uint8_t ProgramRead(uint16_t address) const;
    uint8_t &R(unsigned n) { return m_ram[((m_psw & 0x10) ? 24 : 0) + n]; }
    uint8_t &Ram(uint8_t address) { return m_ram[address & 0x3F]; }
    void Burn(int cycles);
    void Add(uint8_t value, bool withCarry);
    void Jmp(uint16_t address);
    void Call(uint16_t address);
    void Jcc(bool taken);
    void PushPcPsw();
    void PullPc(bool psw);
    void Expander(ExpanderOp op, unsigned port);
    void P1(uint8_t value) { m_bus.PortWrite(1, m_p1 = value); }
    void P2(uint8_t value) { m_bus.PortWrite(2, m_p2 = value); }
    bool CheckIrqs();

    Mcs48Bus &m_bus;
    uint16_t m_pc = 0, m_prevPc = 0, m_a11 = 0;
    uint8_t m_a = 0, m_psw = 0, m_p1 = 0xFF, m_p2 = 0xFF, m_timer = 0, m_prescaler = 0, m_t1History = 0;
    uint8_t m_timeCount = 0; // (1 the timer, 2 the counter)
    bool m_f1 = false, m_irqState = false, m_irqInProgress = false, m_irqPolled = false;
    bool m_xirqEnabled = false, m_tirqEnabled = false, m_timerFlag = false, m_timerOverflow = false;
    uint8_t m_ram[64] = {};
    int m_cycles = 0; // (the instruction's, as Step counts them)
};

} // namespace s16
