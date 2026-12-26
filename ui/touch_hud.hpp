// SPDX-License-Identifier: GPL-3.0-or-later
// Gaius — ui/touch_hud.hpp
//
// What a touch screen needs that the original's mouse and keys did: Back (the right button), Pause, the game speed,
// Help, the menu and Undo as buttons a thumb can hit, a long press, and a few allowances for fat fingers. All of it
// Gaius's own; the original has none. SDL-free (window pixels in, geometry and pixels out), so it is tested headless.
//
// The buttons sit beside the 320 x 200 picture, in the bars a phone's wide screen leaves (2400 x 1080 has 336 pixels
// each side), so they cover no part of the map. Where only one side has room the picture is pushed over to make a
// column; where neither has (a 16:10 screen) a short column lies over the picture's right edge, above the bar.

#pragma once

#include <cstdint>
#include <vector>

#include "ui/toolbar.hpp"

namespace gaius::ui {

enum class HudButton { Menu, Help, Speed, Pause, Undo, Back };

// What the screen on show offers, filled by the viewer each frame.
struct HudState {
    bool map = false;      // the city or the province: Menu, Pause and Speed
    bool back = false;     // Back does something here
    bool armed = false;    // a building command is in hand: Back reads "put away", and Help is offered
    bool undo = false;     // a drag that can be taken back
    bool running = true;   // the clock: Pause shows bars, else a triangle
    int speed = 50;        // DS:0x5292, 0-100
};

struct HudItem {
    HudButton id = HudButton::Back;
    Rect r;  // window pixels
};

struct HudLayout {
    std::vector<HudItem> items;
    int size = 0;                      // a button's side, a multiple of 32
    int margin_left = 0, margin_right = 0;  // window pixels the picture must keep clear of (platform::Window)
    bool overlay = false;              // no room beside the picture: the buttons lie over its right edge
};

// A button's side: about 9 mm on a phone (the short side of the screen over 7.5), in whole steps of the 32-pixel
// picture it is drawn as.
int hud_button_px(int window_w, int window_h);

HudLayout hud_layout(int window_w, int window_h, const HudState& state);
// The index of the item at a window point, or -1. The whole gap around a button counts, half to each neighbour.
int hud_hit(const HudLayout& lay, int x, int y);

// The button's picture, 32 x 32 RGB24. `stone`, when given, is 32 x 32 RGB24 of the game's own panel stone.
std::vector<uint8_t> hud_picture(HudButton id, const HudState& state, const std::vector<uint8_t>* stone, bool pressed);
inline constexpr int kHudPicturePx = 32;

// The next speed the Speed button steps to: 10, 40, 70, 100 and round again.
int next_touch_speed(int speed);

// A finger held still. Feed it the first finger's down, movement and up; `poll` says once when it has been held
// `kLongPressMs` without moving more than `slop` pixels, and no second finger.
inline constexpr uint32_t kLongPressMs = 500;
struct LongPress {
    int fingers = 0;
    bool armed = false, fired = false;
    float x = 0, y = 0;
    uint32_t since = 0;
    void down(float fx, float fy, uint32_t now);
    void move(float fx, float fy, float slop);
    void up();
    bool poll(uint32_t now);
};

// Whether a tap at (x, y) confirms a previewed building drawn at `footprint`: on it, or within `margin` pixels.
bool confirm_hit(const Rect& footprint, int x, int y, int margin);
// A pinch ends on a whole zoom, so the picture's pixels stay square; below 1 only 0.5 is offered.
double snap_zoom(double zoom);

}  // namespace gaius::ui
