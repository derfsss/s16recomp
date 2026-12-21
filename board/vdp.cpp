// SPDX-License-Identifier: GPL-3.0-only AND BSD-3-Clause
// After MAME's 315_5313.cpp (David Haywood), BSD-3-Clause: see vdp.h.
#include "vdp.h"

#include <algorithm>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>

namespace s16 {

void Vdp::Reset() {
    // (MAME's: its memories and registers as they were; the command forgotten)
    m_commandPending = false;
    m_vintPending = false;
    m_part1 = m_part2 = 0;
    m_code = 0;
    m_address = 0;
}

void Vdp::BeginTrial() {
    std::copy(std::begin(m_regs), std::end(m_regs), m_saved.regs);
    m_saved.commandPending = m_commandPending;
    m_saved.part1 = m_part1;
    m_saved.part2 = m_part2;
    m_saved.code = m_code;
    m_saved.address = m_address;
    m_journal.clear();
    m_trial = true;
}

void Vdp::EndTrial() {
    for (auto it = m_journal.rbegin(); it != m_journal.rend(); ++it) {
        *it->first = it->second;
    }
    m_journal.clear();
    std::copy(std::begin(m_saved.regs), std::end(m_saved.regs), m_regs);
    m_commandPending = m_saved.commandPending;
    m_part1 = m_saved.part1;
    m_part2 = m_saved.part2;
    m_code = m_saved.code;
    m_address = m_saved.address;
    m_trial = false;
}

void Vdp::ControlWrite(uint16_t data) {
    if (m_commandPending) {
        // the command's second word: its code's upper bits, the address's top two
        m_commandPending = false;
        m_part2 = data;
    } else if ((data & 0xC000) == 0x8000) {
        // a register
        const unsigned reg = (data >> 8) & 0x1F;
        // (in mode 4, registers past 10 are not written)
        if ((m_regs[0x01] & 0x04) || reg <= 10) {
            m_regs[reg] = static_cast<uint8_t>(data);
        }
        m_code = 0;
        m_address = 0;
        return;
    } else {
        m_commandPending = true;
        m_part1 = data;
    }
    m_code = static_cast<uint8_t>(((m_part1 & 0xC000) >> 14) | ((m_part2 & 0x00F0) >> 2));
    m_address = static_cast<uint16_t>((m_part1 & 0x3FFF) | ((m_part2 & 0x0003) << 14));
    if (!m_commandPending && (m_code & 0x20) && (m_regs[0x01] & 0x10) && !m_warnedDma) {
        fprintf(stderr, "the VDP: a DMA (not done yet)\n");
        m_warnedDma = true;
    }
}

void Vdp::DataWrite(uint16_t data) {
    m_commandPending = false;
    switch (m_code & 0x0F) {
    case 0x01:
        // video RAM (a byte address swaps the bytes)
        if (m_address & 1) {
            data = static_cast<uint16_t>((data >> 8) | (data << 8));
        }
        Store(m_vram[(m_address >> 1) & 0x7FFF], data);
        {
            // (the chip keeps its own copy of what is written to the sprite table, kept when the table moves)
            const bool wide = m_regs[0x0C] & 0x01;
            const unsigned base = wide ? (m_regs[0x05] & 0x7E) << 9 : (m_regs[0x05] & 0x7F) << 9;
            const unsigned size = wide ? 0x400 : 0x200;
            if (m_address >= base && m_address < base + size) {
                Store(m_spriteTable[(m_address & (size - 1)) >> 1], data);
            }
        }
        Next();
        break;
    case 0x03:
        Store(m_cram[(m_address & 0x7E) >> 1], data);
        Next();
        break;
    case 0x05:
        Store(m_vsram[(m_address & 0x7E) >> 1], data);
        Next();
        break;
    }
}

uint16_t Vdp::DataRead() {
    m_commandPending = false;
    uint16_t value = 0;
    switch (m_code & 0x0F) {
    case 0x00: value = m_vram[(m_address & 0xFFFE) >> 1]; Next(); break;
    case 0x04: value = m_vsram[(m_address & 0x7E) >> 1]; Next(); break;
    case 0x08: value = m_cram[(m_address & 0x7E) >> 1]; Next(); break;
    }
    return value;
}

uint16_t Vdp::Read(unsigned offset, bool vblank) {
    switch (offset & 7) {
    case 0:
    case 1: return DataRead();
    case 2:
    case 3: {
        // the status: always 0011 01, the FIFO empty, the V interrupt pending (set at the first vertical blank, and
        // never taken on System 18), the vertical blank (or the display off)
        m_commandPending = false;
        const bool blank = vblank || !(m_regs[0x01] & 0x40);
        return static_cast<uint16_t>(0x3400 | 0x0200 | (m_vintPending ? 0x0080 : 0) | (blank ? 0x0008 : 0));
    }
    default: return 0; // (the H/V counter: not kept)
    }
}

void Vdp::Write(unsigned offset, uint16_t value, bool high, bool low) {
    switch (offset & 7) {
    case 0:
    case 1:
        // (a byte to the data port is written to both halves)
        if (!high) {
            value = static_cast<uint16_t>((value & 0x00FF) | (value << 8));
        } else if (!low) {
            value = static_cast<uint16_t>((value & 0xFF00) | (value >> 8));
        }
        DataWrite(value);
        break;
    case 2:
    case 3: ControlWrite(value); break;
    }
}

// --- the picture (MAME's render_spriteline_to_spritebuffer, render_videoline_to_videobuffer and
// render_videobuffer_to_screenbuffer, without interlace) ---

namespace {
// A tile's row of eight pixels (four bits each, the word's high nibble first)
inline unsigned TilePixel(const uint16_t *vram, unsigned code, unsigned row, unsigned x) {
    const uint16_t word = vram[((code & 0x7FF) * 16 + row * 2 + x / 4) & 0x7FFF];
    return (word >> (12 - 4 * (x & 3))) & 0xF;
}
} // namespace

void Vdp::SpriteLine(int line) {
    const unsigned hres = ((m_regs[0x0C] >> 7) & 1) | ((m_regs[0x0C] & 0x01) << 1); // (MAME's get_hres: RS0, RS1)
    const bool wide = hres & 2;
    int maxSprites = wide ? 80 : 64, maxPixels = wide ? 320 : 256;
    const unsigned base = wide ? (m_regs[0x05] & 0x7E) << 9 : (m_regs[0x05] & 0x7F) << 9;
    std::memset(m_spriteLine, 0, sizeof m_spriteLine);
    int spriteMask = 0, number = 0;
    unsigned link;
    do {
        const unsigned entry = (base >> 1) + number * 4;
        const int y = m_spriteTable[(number * 4) & 0x1FF] & 0x1FF;
        const int height = ((m_spriteTable[(number * 4 + 1) & 0x1FF] & 0x0300) >> 8) + 1;
        const int width = ((m_spriteTable[(number * 4 + 1) & 0x1FF] & 0x0C00) >> 10) + 1;
        link = m_spriteTable[(number * 4 + 1) & 0x1FF] & 0x7F;
        const int x = m_vram[(entry + 3) & 0x7FFF] & 0x1FF;
        const int top = y - 128;
        if (top <= line && top + height * 8 > line) {
            const uint16_t attr = m_vram[(entry + 2) & 0x7FFF];
            const unsigned code = attr & 0x7FF;
            const bool xflip = attr & 0x0800, yflip = attr & 0x1000;
            const unsigned colour = (attr & 0x6000) >> 13;
            const unsigned priority = (attr & 0x8000) ? 0x80 : 0x40;
            // (MAME's masking: a sprite at X 0 then one from 1 to 3F ends the line)
            if (x == 0) {
                spriteMask |= 1;
            }
            if (x > 0 && x < 0x40) {
                spriteMask |= 2;
            }
            if (spriteMask == 3) {
                return;
            }
            const int yline = line - top;
            const int ytile = yline >> 3;
            const int row = yline & 7;
            for (int xtile = 0; xtile < width; xtile++) {
                const int xcode = (xflip ? width - xtile - 1 : xtile) * height;
                const int ycode = yflip ? height - ytile - 1 : ytile;
                const unsigned r = yflip ? 7 - row : row;
                const unsigned tile = (code + xcode + ycode) % 0x800;
                int at = (x + xtile * 8) & 0x1FF;
                for (int i = 0; i < 8; i++) {
                    const unsigned pixel = TilePixel(m_vram, tile, r, xflip ? 7 - i : i);
                    if (pixel && !m_spriteLine[at]) {
                        m_spriteLine[at] = static_cast<uint8_t>(pixel | (colour << 4) | priority);
                    }
                    at = (at + 1) & 0x1FF;
                    if (--maxPixels == 0) {
                        return;
                    }
                }
            }
        }
        number = static_cast<int>(link);
        maxSprites--;
    } while (maxSprites >= 0 && link != 0);
}

void Vdp::RenderLine(int line, uint16_t *raw) {
    constexpr int kWidth = 320;
    if (m_regs[0x0C] & 0x06) {
        if (!m_warnedInterlace) {
            fprintf(stderr, "the VDP: interlace (not drawn)\n");
            m_warnedInterlace = true;
        }
    }
    SpriteLine(line);
    uint32_t video[kWidth];
    uint8_t high[kWidth];
    for (int x = 0; x < kWidth; x++) {
        video[x] = (m_regs[0x07] & 0x3F) | 0x20000; // (the background colour)
    }
    std::memset(high, 0, sizeof high);
    const bool shadowHighlight = m_regs[0x0C] & 0x08;
    if ((m_regs[0x01] & 0x40) && !(m_regs[0x00] & 0x01)) {
        const unsigned baseA = ((m_regs[0x02] & 0x38) >> 3) << 13;
        const unsigned baseB = (m_regs[0x04] & 0x07) << 13;
        const unsigned size = (m_regs[0x10] & 0x03) | ((m_regs[0x10] & 0x30) >> 4 << 4);
        const bool windowRight = m_regs[0x11] & 0x80, windowDown = m_regs[0x12] & 0x80;
        const unsigned windowHpos = m_regs[0x11] & 0x1F, windowVpos = m_regs[0x12] & 0x1F;
        const unsigned hres = ((m_regs[0x0C] >> 7) & 1) | ((m_regs[0x0C] & 0x01) << 1); // (MAME's get_hres: RS0, RS1)
        const int screenHeight = (m_regs[0x01] & 0x08) ? 240 : 224;
        int columns, windowHsize, windowVsize;
        unsigned baseW;
        if (hres & 2) {
            columns = 40;
            windowHsize = 64;
            windowVsize = 32;
            baseW = ((m_regs[0x03] & 0x3E) >> 1 & 0x1E) << 11;
        } else {
            columns = 32;
            windowHsize = 32;
            windowVsize = 32;
            baseW = ((m_regs[0x03] & 0x3E) >> 1 & 0x1F) << 11;
        }
        int windowFirst, windowLast, plainFirst, plainLast;
        bool windowBugged = false;
        if (windowRight) {
            windowFirst = static_cast<int>(windowHpos) * 16;
            windowLast = columns * 8;
            windowFirst = std::min(windowFirst, windowLast);
            plainFirst = 0;
            plainLast = windowFirst;
        } else {
            windowFirst = 0;
            windowLast = std::min(static_cast<int>(windowHpos) * 16, columns * 8);
            plainFirst = windowLast;
            plainLast = columns * 8;
            windowBugged = windowLast != 0;
        }
        int windowTop, windowBottom;
        if (windowDown) {
            windowTop = std::min(static_cast<int>(windowVpos) * 8, screenHeight);
            windowBottom = screenHeight;
        } else {
            windowTop = 0;
            windowBottom = std::min(static_cast<int>(windowVpos) * 8, screenHeight);
        }
        if (line >= windowTop && line < windowBottom) {
            windowFirst = 0;
            windowLast = columns * 8;
            plainFirst = plainLast = 0;
        }
        int hsize = 64, vsize = 64;
        switch (size) {
        case 0x00: hsize = 32; vsize = 32; break;
        case 0x01: hsize = 64; vsize = 32; break;
        case 0x02: hsize = 64; vsize = 1; break;
        case 0x03: hsize = 128; vsize = 32; break;
        case 0x10: hsize = 32; vsize = 64; break;
        case 0x11: hsize = 64; vsize = 64; break;
        case 0x12: hsize = 64; vsize = 1; break;
        case 0x13: hsize = 128; vsize = 32; break;
        case 0x20: hsize = 32; vsize = 64; break;
        case 0x21: hsize = 64; vsize = 64; break;
        case 0x22: hsize = 64; vsize = 1; break;
        case 0x23: hsize = 128; vsize = 64; break;
        case 0x30: hsize = 32; vsize = 128; break;
        case 0x31: hsize = 64; vsize = 64; break;
        case 0x32: hsize = 64; vsize = 1; break;
        case 0x33: hsize = 128; vsize = 128; break;
        }
        const unsigned hscrollBase = (m_regs[0x0D] & 0x3F) << 10;
        unsigned hscrollAt = 0;
        switch (m_regs[0x0B] & 0x03) {
        case 0: hscrollAt = 0; break;
        case 1: hscrollAt = (line & 7) * 2; break;
        case 2: hscrollAt = (line & ~7) * 2; break;
        case 3: hscrollAt = line * 2; break;
        }
        const int hscrollA = m_vram[((hscrollBase >> 1) + hscrollAt) & 0x7FFF];
        const int hscrollB = m_vram[((hscrollBase >> 1) + 1 + hscrollAt) & 0x7FFF];
        const bool columnScroll = m_regs[0x0B] & 0x04;

        // One tile's pixels from `start` to `end`, at `pos` (MAME's get_nametable and draw_tile)
        auto drawTile = [&](unsigned tileBase, int vcolumn, int start, int end, int &pos, bool foreground) {
            const uint16_t data = m_vram[tileBase & 0x7FFF];
            const bool xflip = data & 0x0800, yflip = data & 0x1000;
            const unsigned colour = (data & 0x6000) >> 13;
            const bool priority = data & 0x8000;
            const unsigned row = yflip ? (7 - vcolumn) & 7 : vcolumn & 7;
            for (int i = start; i < end; i++) {
                const unsigned pixel = TilePixel(m_vram, data & 0x7FF, row, xflip ? 7 - i : i);
                if (!priority) {
                    if (pixel) {
                        video[pos] = pixel | (colour << 4);
                    }
                } else if (foreground) {
                    high[pos] = pixel ? static_cast<uint8_t>(pixel | (colour << 4) | 0x80) : (high[pos] | 0x80);
                } else {
                    high[pos] = static_cast<uint8_t>(pixel | (colour << 4) | 0x80);
                }
                pos++;
            }
        };
        auto tileBase = [&](unsigned base, int vscroll, int hcolumn, int &vcolumn) {
            vcolumn = (vscroll + line) & (vsize * 8 - 1);
            return ((base >> 1) + (vcolumn >> 3) * hsize + hcolumn) & 0x7FFF;
        };
        auto vscrollOf = [&](int column, int which, int hscroll, bool first) {
            if (!columnScroll) {
                return static_cast<int>(m_vsram[which]);
            }
            if (first && (hscroll & 0xF)) {
                return static_cast<int>(m_vsram[((column - 1) * 2 + which) & 0x3F]);
            }
            return static_cast<int>(m_vsram[(column * 2 + which) & 0x3F]);
        };

        // the low-priority B tiles (B's high ones to `high`)
        for (int column = 0; column < columns / 2; column++) {
            int pos = column * 16, vcolumn;
            const int part = 8 - (hscrollB & 7);
            int hcolumn = ((column * 2 - 1) - (hscrollB >> 3)) & (hsize - 1);
            unsigned at = tileBase(baseB, vscrollOf(column, 1, hscrollB, true), hcolumn, vcolumn);
            drawTile(at, vcolumn, part, 8, pos, false);
            hcolumn = ((column * 2) - (hscrollB >> 3)) & (hsize - 1);
            at = tileBase(baseB, vscrollOf(column, 1, hscrollB, true), hcolumn, vcolumn);
            drawTile(at, vcolumn, 0, 8, pos, false);
            hcolumn = ((column * 2 + 1) - (hscrollB >> 3)) & (hsize - 1);
            at = tileBase(baseB, vscrollOf(column, 1, hscrollB, false), hcolumn, vcolumn);
            drawTile(at, vcolumn, 0, part, pos, false);
        }
        // the window
        for (int column = windowFirst / 16; column < windowLast / 16; column++) {
            const int vcolumn = line & (windowVsize * 8 - 1);
            int pos = column * 16;
            for (int half = 0; half < 2; half++) {
                const int hcolumn = (column * 2 + half) & (windowHsize - 1);
                const unsigned at = ((baseW >> 1) + (vcolumn >> 3) * windowHsize + hcolumn) & 0x7FFF;
                drawTile(at, vcolumn, 0, 8, pos, true);
            }
        }
        // A, where the window is not
        for (int column = plainFirst / 16; column < plainLast / 16; column++) {
            int pos = column * 16, vcolumn;
            const int part = 8 - (hscrollA & 7);
            const bool plain = !windowBugged || (hscrollA & 0xF) == 0 || column > plainFirst / 16;
            int hcolumn = plain ? ((column * 2 - 1) - (hscrollA >> 3)) & (hsize - 1)
                                : ((column * 2 + 1) - (hscrollA >> 3)) & (hsize - 1);
            unsigned at = tileBase(baseA, vscrollOf(column, 0, hscrollA, true), hcolumn, vcolumn);
            drawTile(at, vcolumn, part, 8, pos, true);
            if (plain || (hscrollA & 0xF) < 8) {
                hcolumn = ((column * 2) - (hscrollA >> 3)) & (hsize - 1);
            } else {
                hcolumn = ((column * 2 + 2) - (hscrollA >> 3)) & (hsize - 1);
            }
            at = tileBase(baseA, vscrollOf(column, 0, hscrollA, true), hcolumn, vcolumn);
            drawTile(at, vcolumn, 0, 8, pos, true);
            hcolumn = ((column * 2 + 1) - (hscrollA >> 3)) & (hsize - 1);
            at = tileBase(baseA, vscrollOf(column, 0, hscrollA, false), hcolumn, vcolumn);
            drawTile(at, vcolumn, 0, part, pos, true);
        }

        // the low-priority sprites
        for (int x = 0; x < kWidth; x++) {
            const uint8_t sprite = m_spriteLine[x + 128];
            if (!(sprite & 0x40)) {
                continue;
            }
            const unsigned data = sprite & 0x3F;
            if (!shadowHighlight) {
                video[x] = data | 0x10000;
            } else if (data == 0x0E || data == 0x1E || data == 0x2E) {
                video[x] = data | 0x4000 | 0x10000;
            } else if (data == 0x3E) {
                video[x] |= 0x8000;
            } else if (data == 0x3F) {
                video[x] |= 0x2000;
            } else {
                video[x] = data | 0x10000;
            }
        }
        // the high-priority tiles
        for (int x = 0; x < kWidth; x++) {
            const uint8_t data = high[x];
            if (!(data & 0x80)) {
                continue;
            }
            if (!shadowHighlight) {
                if (data & 0x0F) {
                    video[x] = data & 0x3F;
                }
            } else if (data & 0x0F) {
                video[x] = (data & 0x3F) | 0x4000;
            } else {
                video[x] |= 0x4000;
            }
        }
        // the high-priority sprites
        for (int x = 0; x < kWidth; x++) {
            const uint8_t sprite = m_spriteLine[x + 128];
            if (!(sprite & 0x80)) {
                continue;
            }
            const unsigned data = sprite & 0x3F;
            if (!shadowHighlight) {
                video[x] = data | 0x10000;
            } else if (data == 0x3E) {
                video[x] |= 0x8000;
            } else if (data == 0x3F) {
                video[x] |= 0x2000;
            } else {
                video[x] = data | 0x4000 | 0x10000;
            }
        }
    }
    // What System 18 takes: 0x100 for a pixel that is not the background, and the colour (0-63)
    for (int x = 0; x < kWidth; x++) {
        raw[x] = static_cast<uint16_t>((video[x] & 0x20000 ? 0 : 0x100) | (video[x] & 0x3F));
    }
}

// CRAM's colour `index` (0-63) as 0x00RRGGBB (MAME's palette table: the non-linear levels)
uint32_t Vdp::Colour(unsigned index) const {
    static constexpr uint8_t kLevel[15] = {0, 29, 52, 70, 87, 101, 116, 130, 144, 158, 172, 187, 206, 228, 255};
    const uint16_t value = m_cram[index & 0x3F];
    const unsigned r = (value >> 1) & 7, g = (value >> 5) & 7, b = (value >> 9) & 7;
    return static_cast<uint32_t>(kLevel[r << 1] << 16 | kLevel[g << 1] << 8 | kLevel[b << 1]);
}

} // namespace s16
