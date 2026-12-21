// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of cps2recomp.
// Modified for s16recomp, 2026-12-20: taken from cps2recomp (see cpu/COMMIT); no hooks, rewrites or waits (no game sources
// yet); translated code runs only while the mapper shows the program as it was translated (M68K::programMapped).
//
// Running the 68000: the loop around translated code and the interpreter (M68K::Run).
//
// Time and interrupts are looked at only where a block starts (or at any instruction that has no
// translation). The interpreter can be run the same way (Mode::Blocks), and then does exactly what the
// translated code does, cycle for cycle: that is what translated code is checked against.
#include "native.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>

namespace cps2recomp {

namespace {
    // By address / 2: the routine a block starting there is in; whether a block starts there; whether the
    // instruction there is inside a translated block
    struct Tables {
        std::vector<NativeFn> fn;
        std::vector<uint8_t> covered;
        uint32_t limit = 0; // addresses below this are in the tables
        // (s16recomp) for a set whose code is the translated code moved, by address / 2 there: the translated program's
        // address of the block that starts there (M68K::mainOf)
        std::vector<uint32_t> mainOf;
        // The translated program's blocks; or, with `set`'s shifts, those of the routines that set has, where it has them
        explicit Tables(const NativeSet *set = nullptr) {
            // (the entries and the ranges are both in the order of their addresses: one entry and one range a block)
            std::vector<int64_t> delta(kNativeCode.entryCount, 0);
            if (set && set->shifts) {
                std::unordered_map<NativeFn, int64_t> by;
                for (size_t n = 0; n < set->shiftCount; n++) {
                    for (size_t e = 0; e < kNativeCode.entryCount; e++) {
                        if (kNativeCode.entries[e].address == set->shifts[n].head) {
                            by[kNativeCode.entries[e].fn] = set->shifts[n].delta;
                            break;
                        }
                    }
                }
                for (size_t e = 0; e < kNativeCode.entryCount; e++) {
                    const auto it = by.find(kNativeCode.entries[e].fn);
                    delta[e] = it == by.end() ? -1 : it->second; // (-1: an odd delta, a block the set has not)
                }
            }
            auto has = [&](size_t e) { return !(delta[e] & 1); };
            for (size_t n = 0; n < kNativeCode.entryCount; n++) {
                if (has(n)) {
                    limit = std::max<uint32_t>(limit, static_cast<uint32_t>(kNativeCode.ranges[n].end + delta[n]));
                    limit = std::max<uint32_t>(limit, static_cast<uint32_t>(kNativeCode.entries[n].address + delta[n] + 2));
                }
            }
            fn.assign(limit / 2 + 1, nullptr);
            covered.assign(limit / 2 + 1, 0);
            if (set && set->shifts) {
                mainOf.assign(limit / 2 + 1, M68K::kNotTranslated);
            }
            for (size_t n = 0; n < kNativeCode.entryCount; n++) {
                if (!has(n)) {
                    continue;
                }
                const uint32_t at = static_cast<uint32_t>(kNativeCode.entries[n].address + delta[n]);
                fn[at / 2] = kNativeCode.entries[n].fn;
                if (!mainOf.empty()) {
                    mainOf[at / 2] = kNativeCode.entries[n].address;
                }
                for (uint32_t a = static_cast<uint32_t>(kNativeCode.ranges[n].start + delta[n]);
                     a < static_cast<uint32_t>(kNativeCode.ranges[n].end + delta[n]); a += 2) {
                    covered[a / 2] = 1;
                }
            }
        }
        NativeFn At(uint32_t pc) const {
            return (pc < limit && !(pc & 1)) ? fn[pc / 2] : nullptr;
        }
        // Inside a block, not at its start: time is not looked at here
        bool Inside(uint32_t pc) const {
            return pc < limit && !(pc & 1) && covered[pc / 2] && !fn[pc / 2];
        }
    };
    const Tables *g_tables = nullptr;
    const Tables &GetTables() {
        if (!g_tables) {
            g_tables = new Tables();
        }
        return *g_tables;
    }
} // namespace

void UseSet(M68K &c, const char *set) {
    c.k = kNativeCode.k;
    c.moved = false;
    c.mainOf = nullptr;
    c.mainOfCount = 0;
    const NativeSet *found = nullptr;
    for (size_t n = 0; n < kNativeCode.setCount; n++) {
        if (strcmp(kNativeCode.sets[n].set, set) == 0) {
            found = &kNativeCode.sets[n];
        }
    }
    delete g_tables;
    g_tables = new Tables(found);
    if (found) {
        c.k = found->k;
        if (found->shifts) {
            c.moved = true;
            c.mainOf = g_tables->mainOf.data();
            c.mainOfCount = static_cast<uint32_t>(g_tables->mainOf.size());
            size_t blocks = 0;
            for (size_t n = 0; n < g_tables->fn.size(); n++) {
                blocks += g_tables->fn[n] != nullptr;
            }
            fprintf(stderr, "%s: the translated code moved: %zu routines, %zu blocks of it; the rest by the interpreter\n", set,
                    found->shiftCount, blocks);
        }
    }
}

void RunPatched(M68K &c, uint32_t address) {
#ifdef CPS2RECOMP_CHECK
    if (check::side) {
        check::handed = true; // (there is nothing of the translation's left to compare: the interpreter runs the block)
        return;
    }
#endif
    c.pc = address;
    do {
        c.Interpret(c.pc);
        c.interpreted++;
    } while (!c.stopped && GetTables().Inside(c.pc));
}

namespace native {
    void NotHere(M68K &c, uint32_t routine) {
        fprintf(stderr, "translated routine %06X entered at %06X, where it has no block\n", routine, c.pc);
        abort();
    }
} // namespace native

// --- hooks and watches: none yet (no game sources); the translator is given none ---
const uint8_t *g_watchMap = nullptr;
uint32_t g_watchMapSize = 0;
void RunWatch(M68K &, uint32_t) {}
bool RunHook(M68K &, uint32_t) {
    return false;
}
bool HasHook(uint32_t) {
    return false;
}

bool HasNativeCode() {
    return kNativeCode.entryCount != 0;
}

void M68K::Record(uint32_t address) {
    if (recording && address < romSize && !(address & 1) && !GetTables().At(address)) {
        newEntries.push_back(address);
        if (newEntries.size() > 100000) {
            // (kept small: the same places come again and again)
            std::sort(newEntries.begin(), newEntries.end());
            newEntries.erase(std::unique(newEntries.begin(), newEntries.end()), newEntries.end());
        }
    }
}

void M68K::Run(uint64_t until, Mode mode) {
    const Tables &tables = GetTables();
    budget = until;
    if (mode == Mode::Check) {
        RunChecked(until);
        return;
    }
    for (;;) {
        // (an interrupt can only have become takable since the last look where the loop is come back to:
        // the lines change between runs, and instructions that change the mask end their block and leave
        // their routine)
        if (TakeInterrupt()) {
            cycles += 44;
            Record(pc);
        }
        if (waitArmed && pc == waitResume && a[7] == waitStack) {
            const uint64_t spent = std::min<uint64_t>(waitCycles, cycles < until ? until - cycles : 0);
            cycles += spent;
            waitCycles -= spent;
            if (waitCycles == 0) {
                FinishWait();
            }
        }
        budget = until;
        if (cycles >= until) {
            return;
        }
        if (stopped) {
            cycles = until;
            return;
        }
        if (keepHistory) {
            Remember(pc);
        }
        if (mode == Mode::Native && programMapped) {
            if (const NativeFn fn = tables.At(pc)) {
                depth = 0;
                fn(*this); // (which stops by at hooks itself)
                Record(pc); // (where translated code came out, if no block starts there)
                // (a patched set's code can have called it from where the game's own has the middle of a block: that block
                // goes on to its end before the time is looked at, as it does in Mode::Blocks)
                if (!patched || stopped || !tables.Inside(pc)) {
                    continue;
                }
                goto inside;
            }
        }
        // The interpreter: one instruction; on through the rest of a block when inside one
    inside:
        do {
            m_cycles = 0;
            m_jumped = false;
            if (keepHistory) {
                Remember(pc);
            }
            const bool inRam = pc >= romSize;
            ExecuteOne();
            cycles += m_cycles;
            interpreted++;
            interpretedRam += inRam;
            if (m_jumped) {
                Record(pc); // (a computed jump, a return, an exception: a place the translator should start from)
            }
        } while (mode != Mode::Interpreter && !stopped && tables.Inside(pc));
    }
}

#ifndef CPS2RECOMP_CHECK
void M68K::RunChecked(uint64_t until) {
    fprintf(stderr, "this build cannot check translated code (build the check target)\n");
    exit(1);
}
#else

namespace {
    struct Access {
        uint32_t address;
        uint8_t size;
        uint32_t value;
        bool operator==(const Access &) const = default;
    };
    std::vector<Access> g_nativeWrites, g_interpreterWrites;
    uint64_t g_blocksChecked = 0;

    uint32_t RawRead(M68K &c, uint32_t address, unsigned size) {
        switch (size) {
        case 0: return c.bus.Read8(address & 0xFFFFFF);
        case 1: return c.bus.Read16(address & 0xFFFFFE);
        default: {
            const uint32_t high = c.bus.Read16(address & 0xFFFFFE);
            return (high << 16) | c.bus.Read16((address + 2) & 0xFFFFFE);
        }
        }
    }

    // The bytes of the side run's own writes that cover a read (not where the board reads something else back)
    uint32_t Overlay(M68K &c, uint32_t address, unsigned size, uint32_t value) {
        if (!c.bus.ReadsBackWrites(address)) {
            return value;
        }
        const uint32_t bytes = M68K::kBytes[size];
        for (const Access &w : g_nativeWrites) {
            const uint32_t wBytes = M68K::kBytes[w.size];
            for (uint32_t i = 0; i < bytes; i++) {
                const uint32_t at = (address + i) & 0xFFFFFF;
                const uint32_t offset = (at - w.address) & 0xFFFFFF;
                if (offset < wBytes) {
                    const uint32_t byte = (w.value >> ((wBytes - 1 - offset) * 8)) & 0xFF;
                    const unsigned shift = (bytes - 1 - i) * 8;
                    value = (value & ~(0xFFu << shift)) | (byte << shift);
                }
            }
        }
        return value;
    }
} // namespace

namespace native {
    uint32_t CheckRead(M68K &c, uint32_t address, unsigned size) {
        address &= size == 0 ? 0xFFFFFF : 0xFFFFFE;
        const uint32_t value = RawRead(c, address, size);
        return g_nativeWrites.empty() ? value : Overlay(c, address, size, value);
    }
    void CheckWrite(M68K &c, uint32_t address, unsigned size, uint32_t value) {
        address &= size == 0 ? 0xFFFFFF : 0xFFFFFE;
        g_nativeWrites.push_back({address, static_cast<uint8_t>(size), value & M68K::kMask[size]});
        c.bus.CheckWrite(address, size, value);
    }
} // namespace native

// The check's two hooks in the interpreter's memory access (m68k.cpp): during the side run the interpreter
// (doing a rare instruction for translated code) reads and writes as translated code does; during the real
// run its writes are noted as well as done
namespace check {
    bool side = false, noting = false, handed = false;
    void Note(uint32_t address, unsigned size, uint32_t value) {
        if (size == 2) {
            g_interpreterWrites.push_back({address & 0xFFFFFE, 1, value >> 16});
            g_interpreterWrites.push_back({(address + 2) & 0xFFFFFE, 1, value & 0xFFFF});
        } else {
            g_interpreterWrites.push_back({address & (size == 0 ? 0xFFFFFFu : 0xFFFFFEu), static_cast<uint8_t>(size),
                                           value & M68K::kMask[size]});
        }
    }
} // namespace check

uint64_t BlocksChecked() {
    return g_blocksChecked;
}

void M68K::RunChecked(uint64_t until) {
    const Tables &tables = GetTables();
    struct Regs {
        uint32_t d[8], a[8], otherSP, pc;
        bool c, v, z, n, x, supervisor, trace, stopped;
        uint8_t mask;
        uint64_t cycles, soundBusAt;
        uint32_t soundBusPlace;
        bool operator==(const Regs &) const = default;
    };
    auto save = [&]() {
        Regs r;
        memcpy(r.d, d, sizeof(d));
        memcpy(r.a, a, sizeof(a));
        r.otherSP = otherSP;
        r.pc = pc;
        r.c = flagC, r.v = flagV, r.z = flagZ, r.n = flagN, r.x = flagX;
        r.supervisor = supervisor, r.trace = trace, r.stopped = stopped;
        r.mask = interruptMask;
        r.cycles = cycles;
        r.soundBusAt = soundBusAt, r.soundBusPlace = soundBusPlace;
        return r;
    };
    auto load = [&](const Regs &r) {
        memcpy(d, r.d, sizeof(d));
        memcpy(a, r.a, sizeof(a));
        otherSP = r.otherSP;
        pc = r.pc;
        flagC = r.c, flagV = r.v, flagZ = r.z, flagN = r.n, flagX = r.x;
        supervisor = r.supervisor, trace = r.trace, stopped = r.stopped;
        interruptMask = r.mask;
        cycles = r.cycles;
        soundBusAt = r.soundBusAt, soundBusPlace = r.soundBusPlace;
    };
    for (;;) {
        if (TakeInterrupt()) {
            cycles += 44;
        }
        if (cycles >= until) {
            return;
        }
        if (stopped) {
            cycles = until;
            return;
        }
        const NativeFn fn = programMapped ? tables.At(pc) : nullptr;
        Regs before = save(), native;
        check::handed = false;
        if (fn) {
            // The translated block on the side: its writes go to a list, nothing else changes
            g_nativeWrites.clear();
            depth = 0;
            bus.BeginCheck();
            check::side = true;
            fn(*this);
            check::side = false;
            bus.EndCheck();
            native = save();
            load(before);
        }
        g_interpreterWrites.clear();
        check::noting = true;
        do {
            m_cycles = 0;
            ExecuteOne();
            cycles += m_cycles;
            // (a patched set's call over the game's code can come back inside one of its instructions: a place no block
            // starts at, where the translated code leaves off all the same. What follows is the interpreter's alone.)
        } while (!stopped && tables.Inside(pc) && !(patched && fn && !check::handed && pc == native.pc && cycles == native.cycles));
        check::noting = false;
        if (!fn || check::handed) {
            continue;
        }
        g_blocksChecked++;
        // (the interpreter writes a long word as two words; put the translated code's the same way)
        std::vector<Access> split;
        for (const Access &w : g_nativeWrites) {
            if (w.size == 2) {
                split.push_back({w.address, 1, w.value >> 16});
                split.push_back({(w.address + 2) & 0xFFFFFE, 1, w.value & 0xFFFF});
            } else {
                split.push_back(w);
            }
        }
        const Regs after = save();
        if (!(native == after) || split != g_interpreterWrites) {
            fprintf(stderr, "(budget %+lld from the block's start, until %+lld)\n", static_cast<long long>(budget - before.cycles),
                    static_cast<long long>(until - before.cycles));
            fprintf(stderr, "translated block at %06X differs from the interpreter (after %llu blocks checked)\n", before.pc,
                    static_cast<unsigned long long>(g_blocksChecked));
            auto show = [](const char *name, const Regs &r) {
                fprintf(stderr, "  %-12s pc %06X cycles +%llu  ccr %c%c%c%c%c mask %d%s\n", name, r.pc,
                        static_cast<unsigned long long>(r.cycles), r.x ? 'X' : '-', r.n ? 'N' : '-', r.z ? 'Z' : '-',
                        r.v ? 'V' : '-', r.c ? 'C' : '-', r.mask, r.stopped ? " stopped" : "");
                fprintf(stderr, "    d");
                for (uint32_t v : r.d) {
                    fprintf(stderr, " %08X", v);
                }
                fprintf(stderr, "\n    a");
                for (uint32_t v : r.a) {
                    fprintf(stderr, " %08X", v);
                }
                fprintf(stderr, "\n");
            };
            Regs b = before, n = native, i = after;
            n.cycles -= before.cycles;
            i.cycles -= before.cycles;
            b.cycles = 0;
            show("before", b);
            show("interpreter", i);
            show("translated", n);
            auto list = [](const char *name, const std::vector<Access> &writes) {
                fprintf(stderr, "  %s writes:", name);
                for (const Access &w : writes) {
                    fprintf(stderr, " %06X.%c=%X", w.address, "bwl"[w.size], w.value);
                }
                fprintf(stderr, "\n");
            };
            list("interpreter", g_interpreterWrites);
            list("translated", split);
            exit(3);
        }
    }
}
#endif

} // namespace cps2recomp
