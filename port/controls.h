// SPDX-License-Identifier: GPL-3.0-only
// s16recomp: the players' keys and buttons, as the launcher's Controllers page and the game both read them
// (recomp-common launcher/src/bindings.h): each player's up, down, left, right, four buttons, coin and start, then the
// save-state keys, Open the menu and Quit to launcher, which nothing has until a player gives them one.
#pragma once

#include "../recomp-common/launcher/src/bindings.h"

namespace s16 {

namespace actions {
enum { kUp, kDown, kLeft, kRight, kButton1, kButton2, kButton3, kButton4, kCoin, kStart, kPlayActions = 10 };
}

constexpr recomp::PadInput PadButton(SDL_GamepadButton b) {
    return {static_cast<int>(b), -1};
}

// As MAME's keys have them: player 1's arrows, Z X C V for the buttons (MAME's Ctrl, Alt, Space, Shift are free for a
// player's own), 5 a coin, 1 start; player 2's R F D G, A S Q W, 6, 2. A gamepad's: the d-pad (and the left stick),
// West, South, East, North, Back a coin, Start start.
inline const recomp::BindTable &S16BindTable() {
    static const recomp::BindAction actions[] = {
        {"up", "Up", {SDL_SCANCODE_UP, SDL_SCANCODE_R}, {PadButton(SDL_GAMEPAD_BUTTON_DPAD_UP), PadButton(SDL_GAMEPAD_BUTTON_DPAD_UP)}},
        {"down", "Down", {SDL_SCANCODE_DOWN, SDL_SCANCODE_F}, {PadButton(SDL_GAMEPAD_BUTTON_DPAD_DOWN), PadButton(SDL_GAMEPAD_BUTTON_DPAD_DOWN)}},
        {"left", "Left", {SDL_SCANCODE_LEFT, SDL_SCANCODE_D}, {PadButton(SDL_GAMEPAD_BUTTON_DPAD_LEFT), PadButton(SDL_GAMEPAD_BUTTON_DPAD_LEFT)}},
        {"right", "Right", {SDL_SCANCODE_RIGHT, SDL_SCANCODE_G}, {PadButton(SDL_GAMEPAD_BUTTON_DPAD_RIGHT), PadButton(SDL_GAMEPAD_BUTTON_DPAD_RIGHT)}},
        {"button1", "Button 1", {SDL_SCANCODE_Z, SDL_SCANCODE_A}, {PadButton(SDL_GAMEPAD_BUTTON_WEST), PadButton(SDL_GAMEPAD_BUTTON_WEST)}},
        {"button2", "Button 2", {SDL_SCANCODE_X, SDL_SCANCODE_S}, {PadButton(SDL_GAMEPAD_BUTTON_SOUTH), PadButton(SDL_GAMEPAD_BUTTON_SOUTH)}},
        {"button3", "Button 3", {SDL_SCANCODE_C, SDL_SCANCODE_Q}, {PadButton(SDL_GAMEPAD_BUTTON_EAST), PadButton(SDL_GAMEPAD_BUTTON_EAST)}},
        {"button4", "Button 4", {SDL_SCANCODE_V, SDL_SCANCODE_W}, {PadButton(SDL_GAMEPAD_BUTTON_NORTH), PadButton(SDL_GAMEPAD_BUTTON_NORTH)}},
        {"coin", "Coin", {SDL_SCANCODE_5, SDL_SCANCODE_6}, {PadButton(SDL_GAMEPAD_BUTTON_BACK), PadButton(SDL_GAMEPAD_BUTTON_BACK)}},
        {"start", "Start", {SDL_SCANCODE_1, SDL_SCANCODE_2}, {PadButton(SDL_GAMEPAD_BUTTON_START), PadButton(SDL_GAMEPAD_BUTTON_START)}},
        recomp::kStateActions[0],
        recomp::kStateActions[1],
        recomp::kStateActions[2],
        recomp::kStateActions[3],
        recomp::kMenuAction,
        recomp::kQuitAction,
    };
    static const recomp::BindTable table = {actions, static_cast<int>(sizeof actions / sizeof actions[0]), 2};
    return table;
}

} // namespace s16
