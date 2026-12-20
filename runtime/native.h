// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of cps2recomp.
// Modified for s16recomp, 2026-12-20: taken from cps2recomp (see cpu/COMMIT); memory through the board's page table.
//
// What translated code is written in terms of (tools/recomp.py writes the code; this is included by it).
//
// A translated routine is a C++ function over the CPU's state: the game's instructions as statements, its
// branches as gotos. It is entered at the block cpu.pc names and returns when control leaves the routine
// (a return, a computed jump, a call that did not come back where expected) or when time is up, with
// cpu.pc saying where to go on. Nothing is kept on the host's stack that is not also in the CPU's state, so
// returning early is always right, and calls between routines on the host's stack are only a short cut.
#pragma once

#include "../cpu/m68k.h"
#include "lift.h"

#include <bit>
#include <cstdint>

namespace cps2recomp {

// A block's start and the routine it is in; and the stretch of program a block covers
struct NativeEntry {
    uint32_t address;
    NativeFn fn;
};
struct NativeRange {
    uint32_t start, end;
};
// (s16recomp) Another set of the game whose code is the translated code moved (tools/recomp.py --other-programs): the
// translated routines it has, each `delta` on from where the translated program has it, and the numbers it has otherwise
// (K(n), M68K::k)
struct NativeShift {
    uint32_t head;
    int32_t delta;
};
struct NativeSet {
    const char *set;
    const uint32_t *k;
    const NativeShift *shifts; // (nullptr: the code is where the translated program has it, with changes: M68K::patched)
    size_t shiftCount;
};
struct NativeCode {
    const NativeEntry *entries;
    size_t entryCount;
    const NativeRange *ranges;
    size_t rangeCount;
    const uint32_t *hooks; // the addresses at which the translated code stops by for a hook (lift.h)
    size_t hookCount;
    // Set by the build without translated code only (runtime/no_blocks.cpp): words a release's check looks for in a
    // program (tools/release/check_archive.sh), to tell that build from a release's
    const char *none = nullptr;
    // (s16recomp) the translated program's own numbers (K(n)), and the other sets'; nullptr and 0 for none
    const uint32_t *k = nullptr;
    const NativeSet *sets = nullptr;
    size_t setCount = 0;
};
// (s16recomp) The set to be played: its numbers, and the translated code where that set has it (before the first Run)
void UseSet(M68K &c, const char *set);
// The game's translated code (generated; an empty set when there is none)
extern const NativeCode kNativeCode;
bool HasNativeCode();

#ifdef CPS2RECOMP_CHECK
namespace check {
    extern bool side, noting;
    extern bool handed; // the block has an instruction a patched set changed: the interpreter's alone (RunPatched)
    void Note(uint32_t address, unsigned size, uint32_t value);
} // namespace check
uint64_t BlocksChecked();
#endif

namespace native {

    constexpr unsigned kMaxDepth = 64;

    // A routine was entered at an address none of its blocks starts at (the tables are wrong)
    [[noreturn]] void NotHere(M68K &c, uint32_t routine);

#ifdef CPS2RECOMP_CHECK
    // The check build: translated code runs a block at a time on the side, its writes kept in a list and
    // compared with what the interpreter does (runtime/recomp.cpp)
    uint32_t CheckRead(M68K &c, uint32_t address, unsigned size);
    void CheckWrite(M68K &c, uint32_t address, unsigned size, uint32_t value);
    inline uint32_t R8(M68K &c, uint32_t address) {
        c.BusWait(address);
        return CheckRead(c, address, 0);
    }
    inline uint32_t R16(M68K &c, uint32_t address) {
        c.BusWait(address);
        return CheckRead(c, address, 1);
    }
    inline uint32_t R32(M68K &c, uint32_t address) {
        c.BusWait(address);
        c.BusWait(address + 2);
        return CheckRead(c, address, 2);
    }
    inline void W8(M68K &c, uint32_t address, uint32_t value) {
        c.BusWait(address);
        CheckWrite(c, address, 0, value);
    }
    inline void W16(M68K &c, uint32_t address, uint32_t value) {
        c.BusWait(address);
        CheckWrite(c, address, 1, value);
    }
    inline void W32(M68K &c, uint32_t address, uint32_t value) {
        c.BusWait(address);
        c.BusWait(address + 2);
        CheckWrite(c, address, 2, value);
    }
#else
    // Memory as data: through the board's page table (M68K::pages: the 64 KB pages that are all ROM or all RAM of
    // one region, as the mapper has them now), everything else through the machine
    inline uint32_t R8(M68K &c, uint32_t address) {
        c.BusWait(address);
        address &= 0xFFFFFF;
        const M68K::Page &p = c.pages[address >> 16];
        if (p.read) {
            return p.read[address & p.mask];
        }
        return c.bus.Read8(address);
    }
    inline uint32_t R16(M68K &c, uint32_t address) {
        c.BusWait(address);
        address &= 0xFFFFFE;
        const M68K::Page &p = c.pages[address >> 16];
        if (p.read) {
            const uint8_t *b = &p.read[address & p.mask];
            return static_cast<uint32_t>((b[0] << 8) | b[1]);
        }
        return c.bus.Read16(address);
    }
    inline uint32_t R32(M68K &c, uint32_t address) {
        const uint32_t high = R16(c, address);
        return (high << 16) | R16(c, address + 2);
    }
    inline void W8(M68K &c, uint32_t address, uint32_t value) {
        c.BusWait(address);
        address &= 0xFFFFFF;
        const M68K::Page &p = c.pages[address >> 16];
        if (p.write) {
            p.write[address & p.mask] = static_cast<uint8_t>(value);
        } else {
            c.bus.Write8(address, static_cast<uint8_t>(value));
        }
    }
    inline void W16(M68K &c, uint32_t address, uint32_t value) {
        c.BusWait(address);
        address &= 0xFFFFFE;
        const M68K::Page &p = c.pages[address >> 16];
        if (p.write) {
            uint8_t *b = &p.write[address & p.mask];
            b[0] = static_cast<uint8_t>(value >> 8);
            b[1] = static_cast<uint8_t>(value);
        } else {
            c.bus.Write16(address, static_cast<uint16_t>(value));
        }
    }
    inline void W32(M68K &c, uint32_t address, uint32_t value) {
        W16(c, address, value >> 16);
        W16(c, address + 2, value);
    }
#endif

    // Memory as program (what addressing relative to the PC reads): the same (no encrypted program on this board)
    inline uint32_t P16(M68K &c, uint32_t address) {
        c.BusWait(address);
        address &= 0xFFFFFE;
        const M68K::Page &p = c.pages[address >> 16];
        if (p.read) {
            const uint8_t *b = &p.read[address & p.mask];
            return static_cast<uint32_t>((b[0] << 8) | b[1]);
        }
        return c.bus.Fetch16(address);
    }
    inline uint32_t P8(M68K &c, uint32_t address) {
        const uint32_t word = P16(c, address);
        return (address & 1) ? (word & 0xFF) : (word >> 8);
    }
    inline uint32_t P32(M68K &c, uint32_t address) {
        const uint32_t high = P16(c, address);
        return (high << 16) | P16(c, address + 2);
    }

    inline uint32_t S8(uint32_t value) {
        return static_cast<uint32_t>(static_cast<int8_t>(value));
    }
    inline uint32_t S16(uint32_t value) {
        return static_cast<uint32_t>(static_cast<int16_t>(value));
    }
    // A register's low byte or word replaced
    inline void Set8(uint32_t &reg, uint32_t value) {
        reg = (reg & 0xFFFFFF00) | (value & 0xFF);
    }
    inline void Set16(uint32_t &reg, uint32_t value) {
        reg = (reg & 0xFFFF0000) | (value & 0xFFFF);
    }

} // namespace native

} // namespace cps2recomp

// --- how a routine's control flow is written ---

// (s16recomp) A number another set of the game has otherwise: the played set's (M68K::k)
#define K(n) (c.k[n])
// Where a routine starts: by the block the PC is at, as the translated program has it (a set with the code moved: that
// set's block there, if it is in this routine; else the routine is left for the run loop to find the block)
#define ENTRY(c) ((c).moved ? (c).ToMain((c).pc) : (c).pc)
#define NOT_HERE(head)                                                                                                 \
    if (c.moved) {                                                                                                     \
        return;                                                                                                        \
    }                                                                                                                  \
    cps2recomp::native::NotHere(c, head);

// The start of a block: time is checked here, and nowhere else
#define BLOCK(label, address)                                                                                          \
    label:                                                                                                             \
    if (c.cycles >= c.budget) {                                                                                        \
        c.pc = address;                                                                                                \
        return;                                                                                                        \
    }
// A block the game's sources have a hook at (lift.h)
#define HOOK(address)                                                                                                  \
    if (cps2recomp::RunHook(c, address)) {                                                                             \
        return;                                                                                                        \
    }
// An instruction with a watch (lift.h, AddWatch): told before it runs; the block goes on
#define WATCH(address) cps2recomp::RunWatch(c, address);
// An instruction a patched set of the game has changed (game.cfg's patched_at): with such a set, the interpreter does
// the block from here to its end, as it does when the code is run that way (Mode::Blocks), and the routine is left
#define PATCHED(address)                                                                                               \
    if (c.patched) {                                                                                                   \
        cps2recomp::RunPatched(c, address);                                                                            \
        return;                                                                                                        \
    }
// Leaving the routine for the block at `address`
#define LEAVE(address)                                                                                                 \
    do {                                                                                                               \
        c.pc = address;                                                                                                \
        return;                                                                                                        \
    } while (0)

#ifdef CPS2RECOMP_CHECK
// (the check build runs one block per call)
#define GOTO(label, address) LEAVE(address)
#define FALL(address) LEAVE(address)
#define CALL(fn, address, label, back) LEAVE(address)
#define CALL_AWAY(fn, address) LEAVE(address)
#else
// To a block of this routine
#define GOTO(label, address) goto label
// Running on into the next block
#define FALL(address)
// A call of the game's (the return address is already on its stack) to the block at `address`, in routine
// `fn`; `label` is the block after the call, at `back`. If the routine comes back anywhere else (its time ran
// out, it switched stacks, it dropped its return address), so does this one.
#define CALL(fn, address, label, back)                                                                                 \
    do {                                                                                                               \
        c.pc = address;                                                                                                \
        if (c.depth >= cps2recomp::native::kMaxDepth) {                                                                \
            return;                                                                                                    \
        }                                                                                                              \
        c.depth++;                                                                                                     \
        fn(c);                                                                                                         \
        c.depth--;                                                                                                     \
        if (c.pc != back) {                                                                                            \
            return;                                                                                                    \
        }                                                                                                              \
        goto label;                                                                                                    \
    } while (0)
// The same where the block after the call is not in this routine
#define CALL_AWAY(fn, address) LEAVE(address)
#endif
