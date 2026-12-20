// SPDX-License-Identifier: GPL-3.0-only
// s16recomp: a game in a window (SDL3), with keyboard or gamepad and sound.
//   s16recomp [<set>] [--rom <folder or archive>] [--fullscreen] [--mute] [--dsw1 XX] [--dsw2 XX] [--scale N]
// The set's files: --rom's folder, .zip or .7z (MAME's merged set's too), else rom/<set>/ beside the program. A build
// with one game's translated code has that game's game.cfg and roms.txt built in; any other set's are read from games/.
// (--settings FILE and --list-features are the launcher's: nothing in the one is this program's yet, and it has no
// features to list.)
// Keys: arrows; Z, X, C, V (or left Ctrl, left Alt, Space, left Shift) the buttons; 5 a coin, 1 start; F2 the test
// switch; Esc to quit. Player 2: R F D G, A S Q W, 6 and 2. A gamepad each: the stick or pad, West/South/East/North
// the buttons, Back a coin, Start start.
#ifdef S16_GAME
#include "game_files.h" // (tools/gamecfg.py --embed: the game's game.cfg and roms.txt)
#endif
#include "../board/machine.h"
#include "../runtime/native.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>

#ifdef __amigaos4__
// (the stack AmigaOS starts the program with: translated routines call one another on it, up to 64 deep)
extern "C" const char __attribute__((used)) kStackCookie[] = "$STACK:1048576";
#endif

namespace {

// The board's frame: 400 pixels of 25.1748 MHz / 4 a line, 262 lines
constexpr double kFrameSeconds = 400.0 * 262.0 / (25174800.0 / 4.0);

struct Controls {
    bool up = false, down = false, left = false, right = false, b1 = false, b2 = false, b3 = false, b4 = false;
    bool coin = false, start = false, test = false;
};

// The keys, as MAME has them: player 1 the arrows, Z X C V (or left Ctrl, left Alt, Space, left Shift), 5 a coin, 1
// start; player 2 R F D G for up, down, left and right, A S Q W, 6 a coin, 2 start; F2 the test switch
void ReadKeyboard(Controls c[2]) {
    const bool *k = SDL_GetKeyboardState(nullptr);
    c[0].up |= k[SDL_SCANCODE_UP];
    c[0].down |= k[SDL_SCANCODE_DOWN];
    c[0].left |= k[SDL_SCANCODE_LEFT];
    c[0].right |= k[SDL_SCANCODE_RIGHT];
    c[0].b1 |= k[SDL_SCANCODE_Z] || k[SDL_SCANCODE_LCTRL];
    c[0].b2 |= k[SDL_SCANCODE_X] || k[SDL_SCANCODE_LALT];
    c[0].b3 |= k[SDL_SCANCODE_C] || k[SDL_SCANCODE_SPACE];
    c[0].b4 |= k[SDL_SCANCODE_V] || k[SDL_SCANCODE_LSHIFT];
    c[0].coin |= k[SDL_SCANCODE_5];
    c[0].start |= k[SDL_SCANCODE_1];
    c[0].test |= k[SDL_SCANCODE_F2];
    c[1].up |= k[SDL_SCANCODE_R];
    c[1].down |= k[SDL_SCANCODE_F];
    c[1].left |= k[SDL_SCANCODE_D];
    c[1].right |= k[SDL_SCANCODE_G];
    c[1].b1 |= k[SDL_SCANCODE_A];
    c[1].b2 |= k[SDL_SCANCODE_S];
    c[1].b3 |= k[SDL_SCANCODE_Q];
    c[1].b4 |= k[SDL_SCANCODE_W];
    c[1].coin |= k[SDL_SCANCODE_6];
    c[1].start |= k[SDL_SCANCODE_2];
}

// A gamepad: the stick or pad, West, South, East and North the four buttons, Back a coin, Start start
void ReadGamepad(SDL_Gamepad *pad, Controls &c) {
    if (!pad) {
        return;
    }
    constexpr Sint16 kDead = 12000;
    const Sint16 x = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX), y = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
    c.up |= SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_UP) || y < -kDead;
    c.down |= SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_DOWN) || y > kDead;
    c.left |= SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_LEFT) || x < -kDead;
    c.right |= SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || x > kDead;
    c.b1 |= SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_WEST);
    c.b2 |= SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_SOUTH);
    c.b3 |= SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_EAST);
    c.b4 |= SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_NORTH);
    c.coin |= SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_BACK);
    c.start |= SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_START);
}

// The board's inputs, active low (MAME's system16b_generic): SERVICE 01 coin 1, 02 coin 2, 04 test, 10 start 1,
// 20 start 2; each player's 01 button 3, 02 button 1, 04 button 2, 08 button 4 (the games that have one), 10 down,
// 20 up, 40 right, 80 left
uint8_t PlayerByte(const Controls &c) {
    uint8_t p = 0xFF;
    if (c.b3) p &= ~0x01;
    if (c.b1) p &= ~0x02;
    if (c.b2) p &= ~0x04;
    if (c.b4) p &= ~0x08;
    if (c.down && !c.up) p &= ~0x10;
    if (c.up && !c.down) p &= ~0x20;
    if (c.right && !c.left) p &= ~0x40;
    if (c.left && !c.right) p &= ~0x80;
    return p;
}

void Apply(const Controls c[2], s16::Machine &m) {
    uint8_t service = 0xFF;
    if (c[0].coin) service &= ~0x01;
    if (c[1].coin) service &= ~0x02;
    if (c[0].test) service &= ~0x04;
    if (c[0].start) service &= ~0x10;
    if (c[1].start) service &= ~0x20;
    m.service = service;
    m.player1 = PlayerByte(c[0]);
    m.player2 = PlayerByte(c[1]);
}

} // namespace

int main(int argc, char **argv) {
#ifdef S16_GAME
    std::string set = S16_GAME; // (the game whose translated code this build has)
#else
    std::string set = "shinobi5";
#endif
    int scale = 3;
    int dsw1 = -1, dsw2 = -1;
    std::string romPath;    // (--rom: the set's folder or archive; else rom/<set>/ beside the program)
    bool fullscreen = false, mute = false;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--dsw1") && i + 1 < argc) {
            dsw1 = static_cast<int>(strtoul(argv[++i], nullptr, 16));
        } else if (!strcmp(argv[i], "--dsw2") && i + 1 < argc) {
            dsw2 = static_cast<int>(strtoul(argv[++i], nullptr, 16));
        } else if (!strcmp(argv[i], "--scale") && i + 1 < argc) {
            scale = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--rom") && i + 1 < argc) {
            romPath = argv[++i];
        } else if (!strcmp(argv[i], "--settings") && i + 1 < argc) {
            ++i; // (the launcher's settings file: nothing in it is this program's yet)
        } else if (!strcmp(argv[i], "--fullscreen")) {
            fullscreen = true;
        } else if (!strcmp(argv[i], "--mute")) {
            mute = true;
        } else if (!strcmp(argv[i], "--list-features")) {
            return 0; // (the launcher asks which features the game has: none yet)
        } else if (argv[i][0] != '-') {
            set = argv[i];
        }
    }

    // (games/ and rom/ are beside the program, wherever it is: SDL's base path, PROGDIR: on AmigaOS; else, as when it
    // is run from the source tree's build folder, the current folder's)
    const char *basePath = SDL_GetBasePath();
    std::string base = basePath ? basePath : "";
    if (!std::ifstream(base + "games/" + set + "/game.cfg") && !SDL_GetPathInfo((base + "rom").c_str(), nullptr)) {
        base.clear();
    }
    s16::Roms roms;
    const std::string romFrom = romPath.empty() ? base + "rom/" + set : romPath;
#ifdef S16_GAME
    // (its own game's game.cfg and roms.txt are built in: no games/ folder is needed for it)
    const bool loaded = set == S16_GAME ? s16::LoadRomsFrom(kGameCfg, kRomsTxt, romFrom, set, roms)
                                        : s16::LoadRoms(base + "games", romFrom, set, roms);
#else
    const bool loaded = s16::LoadRoms(base + "games", romFrom, set, roms);
#endif
    if (!loaded) {
        return 1;
    }
    s16::Machine::RomBoard board;
    if (!s16::Machine::ParseRomBoard(roms.Config("rom_board"), board)) {
        fprintf(stderr, "games/%s/game.cfg: rom_board %s is not one this board knows\n", set.c_str(), roms.Config("rom_board").c_str());
        return 1;
    }
    // (on the heap: it is large, and AmigaOS gives a program a small stack)
    const auto owned = std::make_unique<s16::Machine>(roms, board);
    s16::Machine &machine = *owned;
    // (the DIP switches: game.cfg's, MAME's defaults; the command line's over them)
    machine.dsw1 = static_cast<uint8_t>(std::stoul(roms.Config("dsw1", "FF"), nullptr, 16));
    machine.dsw2 = static_cast<uint8_t>(std::stoul(roms.Config("dsw2", "FF"), nullptr, 16));
    if (dsw1 >= 0) {
        machine.dsw1 = static_cast<uint8_t>(dsw1);
    }
    if (dsw2 >= 0) {
        machine.dsw2 = static_cast<uint8_t>(dsw2);
    }
    // (translated code when this build has the game's, and game.cfg says where the program is: else the interpreter)
    const std::string programMap = roms.Config("program_map");
#ifdef S16_GAME
    const bool ours = set == S16_GAME; // (a build with one game's translated code runs no other set's with it)
#else
    const bool ours = false;
#endif
    if (!programMap.empty() && machine.SetProgramMap(programMap) && cps2recomp::HasNativeCode() && ours) {
        machine.mode = cps2recomp::M68K::Mode::Native;
    }
    machine.Reset();

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    const std::string title = roms.Config("name", set);
    // (game.cfg's rotate: a monitor that stood on its side, 90 or 270 degrees clockwise; the window is turned to match)
    const int rotate = atoi(roms.Config("rotate", "0").c_str());
    const bool turned = rotate == 90 || rotate == 270;
    const int shownW = turned ? s16::Video::kHeight : s16::Video::kWidth, shownH = turned ? s16::Video::kWidth : s16::Video::kHeight;
    if (!SDL_CreateWindowAndRenderer(title.c_str(), shownW * scale, shownH * scale,
                                     SDL_WINDOW_RESIZABLE | (fullscreen ? SDL_WINDOW_FULLSCREEN : 0), &window, &renderer)) {
        fprintf(stderr, "SDL_CreateWindowAndRenderer: %s\n", SDL_GetError());
        return 1;
    }
    SDL_SetRenderLogicalPresentation(renderer, shownW, shownH, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    SDL_Texture *texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, shownW, shownH);
    std::vector<uint32_t> turnedPicture(turned ? shownW * shownH : 0);
    SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);

    const SDL_AudioSpec spec{SDL_AUDIO_S16, 1, static_cast<int>(s16::Sound::kSampleRate)};
    SDL_AudioStream *audio = mute ? nullptr : SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (audio) {
        SDL_ResumeAudioStreamDevice(audio);
    } else if (mute) {
        // (the launcher's Muted: no sound device at all)
    } else {
        fprintf(stderr, "no sound: %s\n", SDL_GetError());
    }

    SDL_Gamepad *pads[2] = {nullptr, nullptr}; // (the first gamepad player 1's, the second player 2's)
    Uint64 next = SDL_GetTicksNS();
    const Uint64 frameNs = static_cast<Uint64>(kFrameSeconds * 1e9);
    bool running = true;
    Uint64 busyNs = 0; // (the time the board's frames took, for the report at the end)
    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT || (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_ESCAPE)) {
                running = false;
            } else if (e.type == SDL_EVENT_GAMEPAD_ADDED) {
                for (SDL_Gamepad *&pad : pads) {
                    if (!pad) {
                        pad = SDL_OpenGamepad(e.gdevice.which);
                        break;
                    }
                }
            } else if (e.type == SDL_EVENT_GAMEPAD_REMOVED) {
                for (SDL_Gamepad *&pad : pads) {
                    if (pad && SDL_GetGamepadID(pad) == e.gdevice.which) {
                        SDL_CloseGamepad(pad);
                        pad = nullptr;
                    }
                }
            }
        }
        Controls controls[2];
        ReadKeyboard(controls);
        ReadGamepad(pads[0], controls[0]);
        ReadGamepad(pads[1], controls[1]);
        Apply(controls, machine);

        const Uint64 started = SDL_GetTicksNS();
        machine.RunFrame();
        busyNs += SDL_GetTicksNS() - started;
        if (turned) {
            // (the picture turned clockwise by `rotate`: its pixel x, y goes to y, W-1-x for 270 and H-1-y, x for 90)
            const int w = s16::Video::kWidth, h = s16::Video::kHeight;
            for (int y = 0; y < h; y++) {
                for (int x = 0; x < w; x++) {
                    const int tx = rotate == 270 ? y : h - 1 - y, ty = rotate == 270 ? w - 1 - x : x;
                    turnedPicture[ty * shownW + tx] = machine.picture[y * w + x];
                }
            }
            SDL_UpdateTexture(texture, nullptr, turnedPicture.data(), shownW * 4);
        } else {
            SDL_UpdateTexture(texture, nullptr, machine.picture.data(), s16::Video::kWidth * 4);
        }
        SDL_RenderClear(renderer);
        SDL_RenderTexture(renderer, texture, nullptr, nullptr);
        SDL_RenderPresent(renderer);

        if (audio) {
            std::vector<int16_t> &samples = machine.sound.audio;
            // (if the device has fallen far behind, drop what it has not played rather than lag further)
            if (SDL_GetAudioStreamQueued(audio) > static_cast<int>(s16::Sound::kSampleRate / 5 * 2)) {
                SDL_ClearAudioStream(audio);
            }
            SDL_PutAudioStreamData(audio, samples.data(), static_cast<int>(samples.size() * 2));
        }
        machine.sound.audio.clear();

        next += frameNs;
        const Uint64 now = SDL_GetTicksNS();
        if (next > now) {
            SDL_DelayPrecise(next - now);
        } else if (now - next > frameNs * 4) {
            next = now; // (far behind: start counting again rather than run fast to catch up)
        }
    }
    for (SDL_Gamepad *pad : pads) {
        if (pad) {
            SDL_CloseGamepad(pad);
        }
    }
    if (audio) {
        SDL_DestroyAudioStream(audio);
    }
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    if (machine.frame) {
        printf("%s: %llu frames, %.2f ms a frame on average (the board's frame is %.2f ms)%s\n", set.c_str(),
               static_cast<unsigned long long>(machine.frame), busyNs / 1e6 / static_cast<double>(machine.frame),
               kFrameSeconds * 1000.0, machine.mode == cps2recomp::M68K::Mode::Native ? ", translated" : ", interpreted");
    }
    SDL_Quit();
    return 0;
}
