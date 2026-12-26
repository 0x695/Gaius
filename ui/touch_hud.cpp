// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/touch_hud.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

#include "ui/font.hpp"

namespace gaius::ui {

int hud_button_px(int window_w, int window_h) {
    const int shorter = std::min(window_w, window_h);
    const int steps = std::max(2, static_cast<int>(std::lround(shorter / (7.5 * kHudPicturePx))));
    return steps * kHudPicturePx;
}

namespace {

// The column has six fixed places, so a button never moves as others come and go.
int place_of(HudButton id) {
    switch (id) {
        case HudButton::Menu: return 0;
        case HudButton::Help: return 1;
        case HudButton::Speed: return 2;
        case HudButton::Pause: return 3;
        case HudButton::Undo: return 4;
        case HudButton::Back: return 5;
    }
    return 0;
}

}  // namespace

HudLayout hud_layout(int window_w, int window_h, const HudState& state) {
    HudLayout lay;
    if (window_w <= 0 || window_h <= 0) return lay;
    int size = hud_button_px(window_w, window_h);
    // Six places must fit the screen's height.
    while (size > kHudPicturePx && 6 * (size + size / 16) > window_h) size -= kHudPicturePx;
    lay.size = size;
    const int gap = size / 16, column = size + 2 * gap;
    // The picture fitted to the whole window, as platform::Window does it.
    const double scale = std::min(window_w / 320.0, window_h / 200.0);
    const int pic_w = static_cast<int>(320 * scale), pic_h = static_cast<int>(200 * scale);
    const int spare = window_w - pic_w;
    enum class Mode { Both, Right, Over } mode = spare >= 2 * column ? Mode::Both : spare >= column ? Mode::Right : Mode::Over;
    int left_x = 0, right_x = 0;
    if (mode == Mode::Both) {
        left_x = (spare / 2 - size) / 2;
        right_x = window_w - spare / 2 + (spare / 2 - size) / 2;
    } else if (mode == Mode::Right) {
        // Room on one side only: the picture moves left until the column fits.
        lay.margin_right = column;
        const int pic_x = (window_w - column - pic_w) / 2;
        right_x = pic_x + pic_w + (window_w - pic_x - pic_w - size) / 2;
        left_x = right_x;
    } else {
        lay.overlay = true;
        right_x = (window_w - pic_w) / 2 + pic_w - size - gap;
        left_x = right_x;
    }
    // Over the picture the column starts below the plaque's corner and ends above the bar (24 of 200 rows).
    const int top = mode == Mode::Over ? (window_h - pic_h) / 2 + static_cast<int>(34 * scale) : 0;
    const int bottom = mode == Mode::Over ? (window_h - pic_h) / 2 + static_cast<int>(174 * scale) : window_h;
    if (mode == Mode::Over) {
        while (size > kHudPicturePx && 6 * (size + size / 16) > bottom - top) size -= kHudPicturePx;
        lay.size = size;
        right_x = (window_w - pic_w) / 2 + pic_w - size - gap;
        left_x = right_x;
    }
    const int pitch = std::max(size + size / 16, std::min(size + size / 4, (bottom - top) / 6));
    const int y0 = top + std::max(0, (bottom - top - 6 * pitch) / 2) + (pitch - size) / 2;
    const auto add = [&](HudButton id) {
        const bool left = mode == Mode::Both && (id == HudButton::Back || id == HudButton::Undo);
        lay.items.push_back({id, Rect{left ? left_x : right_x, y0 + place_of(id) * pitch, size, size}});
    };
    if (state.map) {
        add(HudButton::Menu);
        if (state.armed) add(HudButton::Help);
        add(HudButton::Speed);
        add(HudButton::Pause);
        if (state.undo) add(HudButton::Undo);
    }
    if (state.back) add(HudButton::Back);
    return lay;
}

int hud_hit(const HudLayout& lay, int x, int y) {
    const int slack = lay.size / 16;
    for (size_t i = 0; i < lay.items.size(); ++i) {
        const Rect& r = lay.items[i].r;
        if (Rect{r.x - slack, r.y - slack, r.w + 2 * slack, r.h + 2 * slack}.contains(x, y)) return static_cast<int>(i);
    }
    return -1;
}

std::vector<uint8_t> hud_picture(HudButton id, const HudState& state, const std::vector<uint8_t>* stone, bool pressed) {
    constexpr int N = kHudPicturePx;
    std::vector<uint8_t> img(static_cast<size_t>(N) * N * 3);
    const bool have_stone = stone && stone->size() == img.size();
    if (have_stone) img = *stone;
    const auto put = [&](int x, int y, int r, int g, int b) {
        if (x < 0 || y < 0 || x >= N || y >= N) return;
        uint8_t* p = &img[(static_cast<size_t>(y) * N + x) * 3];
        p[0] = static_cast<uint8_t>(r);
        p[1] = static_cast<uint8_t>(g);
        p[2] = static_cast<uint8_t>(b);
    };
    if (!have_stone)
        for (int y = 0; y < N; ++y)
            for (int x = 0; x < N; ++x) put(x, y, 96, 90, 66);
    // A raised edge, sunk while pressed.
    for (int i = 0; i < N; ++i)
        for (int t = 0; t < 2; ++t) {
            const int light = pressed ? 40 : 224, dark = pressed ? 224 : 40;
            put(i, t, light, light * 9 / 10, light * 6 / 10);
            put(t, i, light, light * 9 / 10, light * 6 / 10);
            put(i, N - 1 - t, dark, dark * 9 / 10, dark * 6 / 10);
            put(N - 1 - t, i, dark, dark * 9 / 10, dark * 6 / 10);
        }
    // The mark, dark gold-edged so it reads on the stone.
    const auto mark = [&](auto inside) {
        for (int y = 3; y < N - 3; ++y)
            for (int x = 3; x < N - 3; ++x)
                if (inside(x, y)) {
                    for (int dy = -1; dy <= 1; ++dy)
                        for (int dx = -1; dx <= 1; ++dx)
                            if (!inside(x + dx, y + dy)) put(x + dx, y + dy, 30, 22, 12);
                }
        for (int y = 3; y < N - 3; ++y)
            for (int x = 3; x < N - 3; ++x)
                if (inside(x, y)) put(x, y, 255, 226, 130);
    };
    const auto box = [](int x, int y, int x0, int y0, int x1, int y1) { return x >= x0 && x <= x1 && y >= y0 && y <= y1; };
    switch (id) {
        case HudButton::Back:
            if (state.armed)  // put the tool away: a cross
                mark([&](int x, int y) {
                    return box(x, y, 8, 8, 23, 23) && (std::abs(x - y) <= 2 || std::abs(x + y - 31) <= 2);
                });
            else  // an arrow to the left
                mark([&](int x, int y) {
                    return (x >= 7 && x <= 15 && std::abs(y - 16) <= x - 7) || box(x, y, 15, 13, 25, 19);
                });
            break;
        case HudButton::Menu:
            mark([&](int x, int y) {
                return box(x, y, 7, 8, 24, 10) || box(x, y, 7, 15, 24, 17) || box(x, y, 7, 22, 24, 24);
            });
            break;
        case HudButton::Pause:
            if (state.running)
                mark([&](int x, int y) { return box(x, y, 9, 8, 13, 23) || box(x, y, 18, 8, 22, 23); });
            else
                mark([&](int x, int y) { return x >= 10 && x <= 24 && std::abs(y - 16) <= (24 - x) * 9 / 14; });
            break;
        case HudButton::Speed: {
            mark([&](int x, int y) {
                return (x >= 8 && x <= 15 && std::abs(y - 11) <= (15 - x) * 6 / 7) ||
                       (x >= 17 && x <= 24 && std::abs(y - 11) <= (24 - x) * 6 / 7);
            });
            const std::string n = std::to_string(state.speed);
            const int x = (N - text_width(n.c_str(), 1)) / 2;
            draw_text(img, N, N, x + 1, 22, n.c_str(), 1, formats::RGB{30, 22, 12});
            draw_text(img, N, N, x, 21, n.c_str(), 1, formats::RGB{255, 246, 200});
            break;
        }
        case HudButton::Help: {
            static constexpr const char* kQ[] = {"..####..", ".##..##.", ".....##.", "....##..", "...##...",
                                                 "...##...", "........", "...##..."};
            mark([&](int x, int y) {
                const int gx = (x - 8) / 2, gy = (y - 8) / 2;
                return x >= 8 && y >= 8 && gx < 8 && gy < 8 && kQ[gy][gx] == '#';
            });
            break;
        }
        case HudButton::Undo:
            // A hook back to the left.
            mark([&](int x, int y) {
                return (x >= 6 && x <= 12 && std::abs(y - 11) <= x - 6) || box(x, y, 12, 9, 22, 13) ||
                       box(x, y, 21, 11, 25, 22) || box(x, y, 13, 20, 22, 24);
            });
            break;
    }
    return img;
}

int next_touch_speed(int speed) {
    for (const int s : {10, 40, 70, 100})
        if (s > speed) return s;
    return 10;
}

void LongPress::down(float fx, float fy, uint32_t now) {
    if (++fingers == 1) {
        x = fx;
        y = fy;
        since = now;
        armed = true;
        fired = false;
    } else {
        armed = false;  // two fingers scroll
    }
}

void LongPress::move(float fx, float fy, float slop) {
    if (armed && std::hypot(fx - x, fy - y) > slop) armed = false;
}

void LongPress::up() {
    if (fingers > 0) --fingers;
    armed = false;
}

bool LongPress::poll(uint32_t now) {
    if (!armed || fired || now - since < kLongPressMs) return false;
    fired = true;
    armed = false;
    return true;
}

bool confirm_hit(const Rect& footprint, int x, int y, int margin) {
    return Rect{footprint.x - margin, footprint.y - margin, footprint.w + 2 * margin, footprint.h + 2 * margin}.contains(x, y);
}

double snap_zoom(double zoom) {
    if (zoom < 0.75) return 0.5;
    return std::max(1.0, std::floor(zoom + 0.5));
}

}  // namespace gaius::ui
