// SPDX-License-Identifier: GPL-3.0-only
// s16recomp render: draws one frame from RAM captured elsewhere (tools/mame_dump.lua), to check the picture on its
// own, with no CPU in the loop.
//   render <set> <dump folder> <frame> [<latch frame>] > frame.ppm
// The scroll and page registers come from the text RAM of <latch frame>, by default <frame>: the board latches them
// at line 261, and MAME's frame-done capture is taken after that latch, so a capture's own registers are the ones
// its picture used (all four of Shinobi's frames 60, 300, 600 and 1200 match MAME's to the pixel that way).
#include "../board/roms.h"
#include "../board/video.h"

#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

static std::vector<uint8_t> Dump(const std::string &folder, const char *name, int frame) {
    char path[512];
    snprintf(path, sizeof path, "%s/%s_%06d.bin", folder.c_str(), name, frame);
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        fprintf(stderr, "no %s\n", path);
        exit(1);
    }
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

int main(int argc, char **argv) {
    if (argc < 4) {
        fprintf(stderr, "render <set> <dump folder> <frame> [<latch frame>]\n");
        return 2;
    }
    const std::string set = argv[1], folder = argv[2];
    const int frame = atoi(argv[3]), latchFrame = argc > 4 ? atoi(argv[4]) : frame;
    s16::Roms roms;
    if (!s16::LoadRoms("games", "rom/" + set, set, roms)) {
        return 1;
    }
    s16::Video video(roms.tiles, roms.sprites);
    // the 171-5358 ROM board's sprite banks (MAME's alternate_banklist)
    static const uint8_t banks5358[16] = {0, 255, 255, 255, 255, 255, 255, 3, 255, 255, 255, 2, 255, 1, 0, 255};
    std::copy(std::begin(banks5358), std::end(banks5358), video.spriteBank);

    const auto tile = Dump(folder, "tileram", frame), text = Dump(folder, "textram", frame),
               sprite = Dump(folder, "sprites", frame), palette = Dump(folder, "paletteram", frame),
               latch = Dump(folder, "textram", latchFrame);
    video.Latch(latch.data());
    s16::Video::Ram ram{tile.data(), text.data(), sprite.data(), palette.data()};
    std::vector<uint32_t> rgb(s16::Video::kWidth * s16::Video::kHeight);
    video.Draw(ram, rgb.data());

    printf("P6\n%d %d\n255\n", s16::Video::kWidth, s16::Video::kHeight);
    for (uint32_t c : rgb) {
        const unsigned char px[3] = {static_cast<unsigned char>(c >> 16), static_cast<unsigned char>(c >> 8),
                                     static_cast<unsigned char>(c)};
        fwrite(px, 1, 3, stdout);
    }
    return 0;
}
