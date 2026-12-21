// SPDX-License-Identifier: GPL-3.0-only AND BSD-3-Clause
// The logic follows MAME's segaic16.cpp, sega16sp.cpp, segas16b_v.cpp (Aaron Giles) and resnet.cpp (Couriersud),
// BSD-3-Clause: see video.h and THIRD_PARTY_NOTICES.md.
#include "video.h"

#include <algorithm>
#include <cstring>

namespace s16 {

static inline uint16_t Word(const uint8_t *ram, unsigned index) {
    return static_cast<uint16_t>((ram[index * 2] << 8) | ram[index * 2 + 1]);
}

// MAME's compute_resistor_weights for one network with no pull-up or pull-down, scaled so all bits on give 255
static void ResistorWeights(const int (&resistances)[6], double (&weights)[6]) {
    double w[6], sum = 0;
    for (int n = 0; n < 6; n++) {
        double r0 = 1.0 / 1e12, r1 = 1.0 / 1e12;
        for (int j = 0; j < 6; j++) {
            if (resistances[j] == 0) {
                continue;
            }
            if (j == n) {
                r1 += 1.0 / resistances[j];
            } else {
                r0 += 1.0 / resistances[j];
            }
        }
        r0 = 1.0 / r0;
        r1 = 1.0 / r1;
        w[n] = std::clamp(255.0 * r0 / (r1 + r0), 0.0, 255.0);
        sum += w[n];
    }
    const double scale = 255.0 / sum;
    for (int n = 0; n < 6; n++) {
        weights[n] = w[n] * scale;
    }
}

static uint8_t Combine(const double (&weights)[6], unsigned value, unsigned sixth) {
    double sum = sixth ? weights[5] : 0.0;
    for (int bit = 0; bit < 5; bit++) {
        if (value >> bit & 1) {
            sum += weights[bit];
        }
    }
    return static_cast<uint8_t>(static_cast<int>(sum + 0.5));
}

Video::Video(const std::vector<uint8_t> &tiles, const std::vector<uint8_t> &sprites) {
    // three bit planes, a third of the ROM each (the first the lowest bit), 0x80 the left pixel
    m_tileCount = static_cast<unsigned>(tiles.size() / 3 / 8);
    const size_t third = tiles.size() / 3;
    m_tilePixels.resize(static_cast<size_t>(m_tileCount) * 64);
    for (size_t row = 0; row < static_cast<size_t>(m_tileCount) * 8; row++) {
        for (unsigned x = 0; x < 8; x++) {
            const uint8_t bit = static_cast<uint8_t>(0x80 >> x);
            m_tilePixels[row * 8 + x] = static_cast<uint8_t>(((tiles[row + 2 * third] & bit) ? 4 : 0) |
                                                             ((tiles[row + third] & bit) ? 2 : 0) | ((tiles[row] & bit) ? 1 : 0));
        }
    }
    m_spriteWords.resize(sprites.size() / 2);
    for (size_t i = 0; i < m_spriteWords.size(); i++) {
        m_spriteWords[i] = static_cast<uint16_t>((sprites[i * 2] << 8) | sprites[i * 2 + 1]);
    }
    for (int i = 0; i < 16; i++) {
        spriteBank[i] = static_cast<uint8_t>(i);
    }
    // Five colour bits through 3.9K, 2K, 1K, 1K/2 and 1K/4; shadow and highlight add 470 ohms to ground or to Vcc
    static const int normal[6] = {3900, 2000, 1000, 1000 / 2, 1000 / 4, 0};
    static const int effects[6] = {3900, 2000, 1000, 1000 / 2, 1000 / 4, 470};
    double wn[6], we[6];
    ResistorWeights(normal, wn);
    ResistorWeights(effects, we);
    for (unsigned value = 0; value < 32; value++) {
        m_normal[value] = Combine(wn, value, 0);
        m_shadow[value] = Combine(we, value, 0);
        m_highlight[value] = Combine(we, value, 1);
    }
}

void Video::Latch(const uint8_t *text) {
    for (unsigned i = 0; i < 4; i++) {
        m_latchedPages[i] = Word(text, 0xE80 / 2 + i);
        m_latchedY[i] = Word(text, 0xE90 / 2 + i);
        m_latchedX[i] = Word(text, 0xE98 / 2 + i);
    }
}

uint32_t Video::Colour(const Ram &ram, unsigned pen) const {
    if (pen >= 0x1000) {
        // (System 18's VDP; a shadow over it, past the end of MAME's palette, is taken as its plain colour)
        return vdpColours[pen & 0x3F];
    }
    const uint16_t value = Word(ram.palette, pen & 0x7FF);
    // sBGR BBBB GGGG RRRR: each colour's low bit is with the others at the top
    const unsigned r = ((value >> 12) & 1) | ((value << 1) & 0x1E);
    const unsigned g = ((value >> 13) & 1) | ((value >> 3) & 0x1E);
    const unsigned b = ((value >> 14) & 1) | ((value >> 7) & 0x1E);
    const uint8_t *table = pen < 0x800 ? m_normal : (value & 0x8000) ? m_highlight : m_shadow;
    return static_cast<uint32_t>(table[r] << 16 | table[g] << 8 | table[b]);
}

// One of the two paged layers (0 the foreground, 1 the background). Each 8-line row takes its own scroll (row
// scroll, and the alternate layer); with column scroll, each 16-pixel column its own Y as well. The four pages tile
// a 1024x512 picture, two across and two down. MAME draws each layer twice, a category (a tile's bit 15) at a time,
// with its own priority mark; as each pixel is one tile's, one pass marking by the tile's category is the same.
// `opaque` draws pen 0 too, and marks nothing (the background's first pass).
void Video::DrawLayer(const Ram &ram, int which, bool opaque, const uint8_t (&mark)[2]) {
    const uint16_t xscroll = m_latchedX[which], yscroll = m_latchedY[which], pages = m_latchedPages[which];
    const bool columns = yscroll & 0x8000;
    for (int y = 0; y < kHeight; y++) {
        const uint16_t rowscroll = Word(ram.text, 0xF80 / 2 + 0x40 / 2 * which + y / 8);
        uint16_t effx = (xscroll & 0x8000) ? rowscroll : xscroll, effy = yscroll, effpages = pages;
        const bool alternate = rowscroll & 0x8000;
        if (alternate) {
            effx = m_latchedX[which + 2];
            effy = m_latchedY[which + 2];
            effpages = m_latchedPages[which + 2];
        }
        const unsigned xoffset = (0xC0 - effx) & 0x3FF;
        uint16_t *pen = m_pen[y];
        uint8_t *priority = m_priority[y];
        for (int x = 0; x < kWidth;) {
            if (columns && !alternate) {
                effy = Word(ram.text, 0xF16 / 2 + 0x40 / 2 * which + (x + 8) / 16);
            }
            const unsigned vx = (x + xoffset) & 0x3FF, vy = (y + (effy & 0x1FF)) & 0x1FF;
            const unsigned quarter = (vy >= 256 ? 2 : 0) + (vx >= 512 ? 1 : 0);
            const unsigned page = (effpages >> (4 * quarter)) & 0xF;
            const uint16_t data = Word(ram.tile, page * 64 * 32 + ((vy & 255) / 8) * 64 + (vx & 511) / 8);
            unsigned code = data & 0x1FFF;
            code = tileBank[(code / tileBankSize) & 7] * tileBankSize + code % tileBankSize;
            const uint8_t *row = TileRow(code, vy & 7);
            const uint16_t colour = static_cast<uint16_t>(((data >> 6) & 0x7F) * 8);
            const uint8_t m = opaque ? 0 : mark[data >> 15];
            // to the end of this tile, or of this 16-pixel column (column scroll), or of the screen
            int end = x + 8 - static_cast<int>(vx & 7);
            if (columns && !alternate) {
                end = std::min(end, ((x + 8) & ~15) + 8);
            }
            end = std::min(end, kWidth);
            for (unsigned px = vx & 7; x < end; x++, px++) {
                const uint8_t pixel = row[px];
                if (pixel == 0 && !opaque) {
                    continue;
                }
                pen[x] = static_cast<uint16_t>(colour + pixel);
                priority[x] |= m;
            }
        }
    }
}

// The text layer: 64x28 tiles, of which the 40 columns from 24 show
void Video::DrawText(const Ram &ram, const uint8_t (&mark)[2]) {
    for (int y = 0; y < kHeight; y++) {
        uint16_t *pen = m_pen[y];
        uint8_t *priority = m_priority[y];
        for (int column = 24; column < 64; column++) {
            const uint16_t data = Word(ram.text, (y / 8) * 64 + column);
            const uint8_t *row = TileRow(tileBank[0] * tileBankSize + (data & 0x1FF), y & 7);
            const uint16_t colour = static_cast<uint16_t>(((data >> 9) & 7) * 8);
            const uint8_t m = mark[data >> 15];
            const int x0 = (column - 24) * 8;
            for (int px = 0; px < 8; px++) {
                if (row[px]) {
                    pen[x0 + px] = static_cast<uint16_t>(colour + row[px]);
                    priority[x0 + px] |= m;
                }
            }
        }
    }
}

// The sprites, in list order (a later one over an earlier one), into m_spritePixel: pp cccccc pppp (priority,
// colour, pixel), or FFFF where none is. X 184 is the screen's left edge.
void Video::DrawSprites(const Ram &ram) {
    for (auto &row : m_spritePixel) {
        std::fill(std::begin(row), std::end(row), 0xFFFF);
    }
    const unsigned banks = static_cast<unsigned>(m_spriteWords.size() / 0x10000);
    for (unsigned entry = 0; entry < 128; entry++) {
        uint16_t data[8];
        for (unsigned i = 0; i < 8; i++) {
            data[i] = Word(ram.sprite, entry * 8 + i);
        }
        if (data[2] & 0x8000) {
            break; // (the end of the list)
        }
        const int bottom = data[0] >> 8, top = data[0] & 0xFF;
        const int xpos = data[1] & 0x1FF;
        const bool hide = data[2] & 0x4000, flipped = data[2] & 0x100;
        const int pitch = static_cast<int8_t>(data[2] & 0xFF);
        uint16_t addr = data[3];
        unsigned bank = spriteBank[(data[4] >> 8) & 0xF];
        const uint16_t colpri = static_cast<uint16_t>((data[4] & 0xFF) << 4);
        const int vzoom = (data[5] >> 5) & 0x1F, hzoom = data[5] & 0x1F;
        // (the chip keeps its place in +E, from the start address, and its zoom count in +A: written back, as the
        // game can read them)
        auto writeBack = [&](unsigned index, uint16_t value) {
            ram.sprite[(entry * 8 + index) * 2] = static_cast<uint8_t>(value >> 8);
            ram.sprite[(entry * 8 + index) * 2 + 1] = static_cast<uint8_t>(value);
        };
        writeBack(7, addr);
        if (hide || top >= bottom || bank == 255) {
            continue;
        }
        if (banks) {
            bank %= banks;
        }
        const uint16_t *words = &m_spriteWords[0x10000 * bank];
        uint16_t zoom = data[5] & 0x03FF;
        writeBack(5, zoom);
        for (int y = top; y < bottom; y++) {
            addr = static_cast<uint16_t>(addr + pitch);
            zoom = static_cast<uint16_t>(zoom + (vzoom << 10));
            if (zoom & 0x8000) {
                addr = static_cast<uint16_t>(addr + pitch);
                zoom &= ~0x8000;
            }
            writeBack(5, zoom);
            if (y < 0 || y >= kHeight) {
                continue;
            }
            uint16_t *dest = m_spritePixel[y];
            int xacc = 4 * hzoom;
            uint16_t at = static_cast<uint16_t>(flipped ? addr + 1 : addr - 1);
            for (int x = xpos; ((xpos - x) & 0x1FF) != 1;) {
                at = static_cast<uint16_t>(flipped ? at - 1 : at + 1);
                const uint16_t pixels = words[at];
                int pix = 0;
                for (int n = 0; n < 4; n++) {
                    const int shift = flipped ? n * 4 : 12 - n * 4;
                    pix = (pixels >> shift) & 0xF;
                    xacc = (xacc & 0x3F) + hzoom;
                    if (xacc < 0x40) {
                        const int sx = x - 184;
                        if (sx >= 0 && sx < kWidth && pix != 0 && pix != 15) {
                            dest[sx] = static_cast<uint16_t>(colpri | pix);
                        }
                        x++;
                    }
                }
                if (pix == 15) {
                    break; // (the last pixel of a group of four is 15: the end of the line)
                }
            }
            // (System 18's screen is drawn a line at a time, as its VDP's timer has MAME do it: each line's drawing
            // starts the place again, so what is left there is the last line's, or the start)
            if (!lineByLine || y == kHeight - 1) {
                writeBack(7, at);
            }
        }
    }
}

void Video::Draw(const Ram &ram, uint32_t *rgb) {
    if (!displayEnable) {
        std::fill(rgb, rgb + kWidth * kHeight, 0);
        return;
    }
    if (system16a) {
        Draw16A(ram, rgb);
        return;
    }
    std::memset(m_priority, 0, sizeof m_priority);
    // the background opaque; again to mark where its pixels are; the foreground; the text (each with a mark for
    // either category of tile: MAME's two passes a layer)
    DrawLayer(ram, 1, true, {0, 0});
    DrawVdp(0);
    DrawLayer(ram, 1, false, {0x01, 0x02});
    DrawVdp(1);
    DrawLayer(ram, 0, false, {0x02, 0x04});
    DrawVdp(2);
    DrawText(ram, {0x04, 0x08});
    DrawVdp(3);
    DrawSprites(ram);
    Mix(ram, rgb);
}

// System 18's VDP over the layers drawn so far, on the lines whose video control latch puts it at `layer` (MAME's
// draw_vdp): its pixels that are not the background, with a colour that is not a palette's first, as pens from 0x1000,
// marking the latch's priority
void Video::DrawVdp(unsigned layer) {
    if (!vdpLines) {
        return;
    }
    for (int y = 0; y < kHeight; y++) {
        const uint8_t mixing = vdpMixing[y];
        if (mixing == 0xFF || ((mixing >> 1) & 3) != layer) {
            continue;
        }
        const uint8_t mark = (mixing & 1) ? static_cast<uint8_t>(1u << layer) : 0;
        for (int x = 0; x < kWidth; x++) {
            const uint16_t raw = vdpLines[y][x];
            if ((raw & 0x100) && (raw & 0xF)) {
                m_pen[y][x] = static_cast<uint16_t>(0x1000 + (raw & 0x3F));
                m_priority[y][x] |= mark;
            }
        }
    }
}

// The sprites over the layers, by their priority against the layers' marks
void Video::Mix(const Ram &ram, uint32_t *rgb) {
    for (int y = 0; y < kHeight; y++) {
        for (int x = 0; x < kWidth; x++) {
            unsigned pen = m_pen[y][x];
            const uint16_t pix = m_spritePixel[y][x];
            if (pix != 0xFFFF && (1u << ((pix >> 10) & 3)) > m_priority[y][x]) {
                // colour 63 shadows what is under it; any other is the sprites' palette, from 0x400
                pen = (pix & 0x3F0) == 0x3F0 ? pen + 0x800 : 0x400 | (pix & 0x3FF);
            }
            rgb[y * kWidth + x] = Colour(ram, pen);
        }
    }
}

// --- System 16A (MAME's TILEMAP_16A in segaic16.cpp and sega_sys16a_sprite_device) ---

// One of the two paged layers (0 the foreground, 1 the background). Eight pages of 64x32; the four a layer shows are
// in text RAM at E9E (the foreground) and E9C, their nibbles swapped across; its scroll at FF8/FFA (X) and F24/F26
// (Y), with row scroll (F80, an 8-line row) and column scroll (F30, a 16-pixel column) when the 8255 says so.
void Video::DrawLayer16A(const Ram &ram, int which, bool opaque, const uint8_t (&mark)[2]) {
    const uint16_t xscroll = Word(ram.text, 0xFF8 / 2 + which) & 0x1FF, yscroll = Word(ram.text, 0xF24 / 2 + which) & 0xFF;
    uint16_t pages = Word(ram.text, 0xE9E / 2 - which);
    pages = static_cast<uint16_t>(((pages >> 4) & 0x0707) | ((pages << 4) & 0x7070));
    for (int y = 0; y < kHeight; y++) {
        uint16_t effx = xscroll;
        if (rowScroll) {
            effx = Word(ram.text, 0xF80 / 2 + (y / 8) * 2 + which) & 0x1FF;
        }
        const unsigned xoffset = (0xC8 - effx) & 0x3FF;
        uint16_t *pen = m_pen[y];
        uint8_t *priority = m_priority[y];
        for (int x = 0; x < kWidth;) {
            uint16_t effy = yscroll;
            if (columnScroll) {
                effy = Word(ram.text, 0xF30 / 2 + (x / 16) * 2 + which) & 0xFF;
            }
            const unsigned vx = (x + xoffset) & 0x3FF, vy = (y + (effy & 0x1FF)) & 0x1FF;
            const unsigned quarter = (vy >= 256 ? 2 : 0) + (vx >= 512 ? 1 : 0);
            const unsigned page = (pages >> (4 * quarter)) & 0x7;
            const uint16_t data = Word(ram.tile, page * 64 * 32 + ((vy & 255) / 8) * 64 + (vx & 511) / 8);
            const unsigned code = ((data >> 1) & 0x1000) | (data & 0xFFF);
            const uint8_t *row = TileRow(code, vy & 7);
            const uint16_t colour = static_cast<uint16_t>(((data >> 5) & 0x7F) * 8);
            const uint8_t m = opaque ? 0 : mark[(data >> 12) & 1];
            int end = x + 8 - static_cast<int>(vx & 7);
            if (columnScroll) {
                end = std::min(end, (x & ~15) + 16);
            }
            end = std::min(end, kWidth);
            for (unsigned px = vx & 7; x < end; x++, px++) {
                const uint8_t pixel = row[px];
                if (pixel == 0 && !opaque) {
                    continue;
                }
                pen[x] = static_cast<uint16_t>(colour + pixel);
                priority[x] |= m;
            }
        }
    }
}

// The text layer: 64x28 tiles, of which the 40 columns from 24 show; a tile's code its low byte
void Video::DrawText16A(const Ram &ram, const uint8_t (&mark)[2]) {
    for (int y = 0; y < kHeight; y++) {
        uint16_t *pen = m_pen[y];
        uint8_t *priority = m_priority[y];
        for (int column = 24; column < 64; column++) {
            const uint16_t data = Word(ram.text, (y / 8) * 64 + column);
            const uint8_t *row = TileRow(data & 0xFF, y & 7);
            const uint16_t colour = static_cast<uint16_t>(((data >> 8) & 7) * 8);
            const uint8_t m = mark[(data >> 11) & 1];
            const int x0 = (column - 24) * 8;
            for (int px = 0; px < 8; px++) {
                if (row[px]) {
                    pen[x0 + px] = static_cast<uint16_t>(colour + row[px]);
                    priority[x0 + px] |= m;
                }
            }
        }
    }
}

// The sprites: in list order to the first whose bottom is past F0. X 189 is the screen's left edge, and a line's
// Y one less than the screen's. The address carries into its top bit, which reads the pixels backwards.
void Video::DrawSprites16A(const Ram &ram) {
    for (auto &row : m_spritePixel) {
        std::fill(std::begin(row), std::end(row), 0xFFFF);
    }
    const unsigned banks = static_cast<unsigned>(m_spriteWords.size() / 0x8000);
    for (unsigned entry = 0; entry < 128; entry++) {
        uint16_t data[8];
        for (unsigned i = 0; i < 8; i++) {
            data[i] = Word(ram.sprite, entry * 8 + i);
        }
        const int bottom = data[0] >> 8;
        if (bottom > 0xF0) {
            break;
        }
        const int top = data[0] & 0xFF;
        const int xpos = data[1] & 0x1FF;
        const int pitch = static_cast<int16_t>(data[2]);
        uint16_t addr = data[3];
        const uint16_t colpri = static_cast<uint16_t>((((data[4] >> 8) & 0x3F) << 4) | ((data[4] & 3) << 10));
        unsigned bank = spriteBank[(data[4] >> 4) & 7];
        auto writeBack = [&](uint16_t value) {
            ram.sprite[(entry * 8 + 7) * 2] = static_cast<uint8_t>(value >> 8);
            ram.sprite[(entry * 8 + 7) * 2 + 1] = static_cast<uint8_t>(value);
        };
        writeBack(addr);
        if (top >= bottom || bank == 255) {
            continue;
        }
        if (banks) {
            bank %= banks;
        }
        const uint16_t *words = &m_spriteWords[0x8000 * bank];
        for (int y = top; y < bottom; y++) {
            addr = static_cast<uint16_t>(addr + pitch);
            const int sy = y + 1;
            if (sy < 0 || sy >= kHeight) {
                continue;
            }
            uint16_t *dest = m_spritePixel[sy];
            const bool backwards = addr & 0x8000;
            uint16_t at = static_cast<uint16_t>(backwards ? addr + 1 : addr - 1);
            for (int x = xpos; ((xpos - x) & 0x1FF) != 1;) {
                at = static_cast<uint16_t>(backwards ? at - 1 : at + 1);
                const uint16_t pixels = words[at & 0x7FFF];
                int pix = 0;
                for (int n = 0; n < 4; n++, x++) {
                    pix = (pixels >> (backwards ? n * 4 : 12 - n * 4)) & 0xF;
                    const int sx = x - 189;
                    if (sx >= 0 && sx < kWidth && pix != 0 && pix != 15) {
                        dest[sx] = static_cast<uint16_t>(colpri | pix);
                    }
                }
                if (pix == 15) {
                    break;
                }
            }
            writeBack(at);
        }
    }
}

void Video::Draw16A(const Ram &ram, uint32_t *rgb) {
    std::memset(m_priority, 0, sizeof m_priority);
    DrawLayer16A(ram, 1, true, {0, 0});
    DrawLayer16A(ram, 1, false, {0x01, 0x02});
    DrawLayer16A(ram, 0, false, {0x02, 0x04});
    DrawText16A(ram, {0x04, 0x08});
    DrawSprites16A(ram);
    Mix(ram, rgb);
}

} // namespace s16
