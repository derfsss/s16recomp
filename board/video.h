// SPDX-License-Identifier: GPL-3.0-only AND BSD-3-Clause
// s16recomp: the System 16B picture (the 315-5197 tile and text layers, the 315-5196 sprites, the palette with its
// shadow and highlight), drawn a frame at a time from the board's RAM. System 16A's too (`system16a`): its tile
// layers' eight pages and registers, its text and its sprites.
//
// The logic follows MAME's segaic16.cpp, sega16sp.cpp and segas16b_v.cpp (copyright-holders: Aaron Giles;
// license: BSD-3-Clause) and resnet.cpp (copyright-holders: Couriersud; BSD-3-Clause). Their notice is in
// THIRD_PARTY_NOTICES.md.
#pragma once

#include <cstdint>
#include <vector>

namespace s16 {

class Video {
public:
    static constexpr int kWidth = 320, kHeight = 224;

    // The graphics ROMs: the tiles' three bit planes one after another; the sprites' words, big-endian
    Video(const std::vector<uint8_t> &tiles, const std::vector<uint8_t> &sprites);

    // The board's RAM, as the 68000 sees it (big-endian words)
    struct Ram {
        const uint8_t *tile = nullptr;    // 64 KB: sixteen pages of 64x32 tiles
        const uint8_t *text = nullptr;    // 4 KB: the text layer, then the scroll and page registers
        uint8_t *sprite = nullptr;        // 2 KB: 128 entries of 16 bytes (the chip writes back to +A and +E)
        const uint8_t *palette = nullptr; // 4 KB: 2,048 colours
    };

    // The scroll and page registers as the board latched them (at line 261 of the frame before), from text RAM
    void Latch(const uint8_t *text);

    // Draws a frame into `rgb` (kWidth * kHeight, 0x00RRGGBB)
    void Draw(const Ram &ram, uint32_t *rgb);

    bool displayEnable = true; // (the I/O's bit 5)
    bool flip = false;         // (not drawn flipped yet)
    bool system16a = false;
    bool lineByLine = false; // (System 18's: the sprites' scratch words as a screen drawn a line at a time leaves them)
    bool rowScroll = false, columnScroll = false; // (System 16A's: the 8255's PC1 and PC2, low)
    uint8_t spriteBank[16];    // the ROM board's: which ROM bank each of the sprites' 16 bank numbers takes
    // The tile banks: which bank of tileBankSize tiles each of the eight parts of the tiles' codes takes (System 16B's
    // two, of 0x1000 tiles; System 18's eight, of 0x400). The text layer's tiles are in bank 0's.
    uint8_t tileBank[8] = {0, 1, 2, 3, 4, 5, 6, 7};
    unsigned tileBankSize = 0x1000;
    // System 18's VDP: its lines as it drew them (0x100 and the colour, 0-63), the video control latch for each line
    // (0xFF: the VDP's picture off then), and its 64 colours (0x00RRGGBB). Null on the other boards.
    const uint16_t (*vdpLines)[kWidth] = nullptr;
    const uint8_t *vdpMixing = nullptr;
    const uint32_t *vdpColours = nullptr;
    // Save states (cpu/state.h): the latched registers and the banks; the rest is made again each frame
    template <typename Ar> void Serialize(Ar &ar) {
        ar.Pod(displayEnable);
        ar.Pod(flip);
        ar.Pod(spriteBank);
        // (System 16's two banks, or System 18's eight)
        if (tileBankSize == 0x1000) {
            ar.Pod(*reinterpret_cast<uint8_t(*)[2]>(tileBank));
        } else {
            ar.Pod(tileBank);
        }
        ar.Pod(m_latchedPages);
        ar.Pod(m_latchedY);
        ar.Pod(m_latchedX);
        if (system16a) {
            ar.Pod(rowScroll);
            ar.Pod(columnScroll);
        }
    }

private:
    void DrawLayer(const Ram &ram, int which, bool opaque, const uint8_t (&mark)[2]);
    void DrawText(const Ram &ram, const uint8_t (&mark)[2]);
    void DrawSprites(const Ram &ram);
    void Draw16A(const Ram &ram, uint32_t *rgb);
    void DrawLayer16A(const Ram &ram, int which, bool opaque, const uint8_t (&mark)[2]);
    void DrawText16A(const Ram &ram, const uint8_t (&mark)[2]);
    void DrawSprites16A(const Ram &ram);
    void Mix(const Ram &ram, uint32_t *rgb);
    void DrawVdp(unsigned layer);
    const uint8_t *TileRow(unsigned code, unsigned y) const {
        return &m_tilePixels[((code % m_tileCount) * 8 + y) * 8];
    }
    uint32_t Colour(const Ram &ram, unsigned pen) const;

    std::vector<uint8_t> m_tilePixels; // the tiles decoded: a byte a pixel, 64 a tile
    std::vector<uint16_t> m_spriteWords;
    unsigned m_tileCount;
    uint16_t m_latchedPages[4] = {}, m_latchedY[4] = {}, m_latchedX[4] = {};
    uint8_t m_normal[32], m_shadow[32], m_highlight[32];
    uint16_t m_pen[kHeight][kWidth];
    uint8_t m_priority[kHeight][kWidth];
    uint16_t m_spritePixel[kHeight][kWidth];
};

} // namespace s16
