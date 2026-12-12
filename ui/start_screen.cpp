// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/start_screen.hpp"

#include <algorithm>
#include <array>

#include "systems/campaign.hpp"

namespace gaius::ui {

namespace {

Button button(int cx, int cy, int frame, int pressed, ButtonMode mode) {
    Button b;
    b.cx = cx;
    b.cy = cy;
    b.frame = frame;
    b.pressed = pressed;
    b.mode = mode;
    return b;
}

// The names as the executable holds them: one 160-character string of ten
// 16-character records (reached through DS:0x7112, indexed by level x 16) and
// one of three 8-character records (DS:0x7106, difficulty x 8), drawn with
// their padding by 100F:142C.
constexpr std::array<const char*, 10> kFundingRecords = {
    "    Trivial     ", "   Beginner     ", "     Easy       ", "    Simple      ", "    Medium      ",
    "    Testing     ", "  Challenging   ", "     Hard       ", "    Exacting    ", " Impossible !!  "};
constexpr std::array<const char*, 3> kDifficultyRecords = {"Easy    ", "Medium  ", "Hard    "};

}  // namespace

std::vector<Button> start_buttons(bool extras) {
    const auto M = ButtonMode::Momentary;
    // DS:0x1472: cell, frame, pressed frame, handler, state, mode.
    std::vector<Button> b = {button(12, 4, 0x13, 0x1C, M),  button(13, 4, 0x12, 0x1B, M),
                             button(12, 6, 0x13, 0x1C, M),  button(13, 6, 0x12, 0x1B, M),
                             button(12, 8, 0x1D, 0x1E, ButtonMode::Release),
                             button(12, 9, 0x1D, 0x1E, ButtonMode::Release), button(12, 10, 0x1D, 0x1E, M)};
    if (extras) {
        // Gaius's own, in the empty band above the panel.
        b.push_back(button(1, 1, 0x1D, 0x1E, ButtonMode::Release));
        b.push_back(button(11, 1, 0x1D, 0x1E, ButtonMode::Release));
    }
    return b;
}

void start_arrow(int button, int& funding_level, int& difficulty) {
    if (button == kStartFundingDown && funding_level < 9) ++funding_level;  // 0x27F54
    if (button == kStartFundingUp && funding_level > 0) --funding_level;    // 0x27F60
    if (button == kStartDifficultyUp && difficulty < 2) ++difficulty;       // 0x27F6C
    if (button == kStartDifficultyDown && difficulty > 0) --difficulty;     // 0x27F78
}

formats::IndexedImage compose_start_screen(const InterfaceArt& art, int funding_level, int difficulty,
                                           const StartExtras* extras) {
    const int level = std::clamp(funding_level, 0, 9);
    const int skill = std::clamp(difficulty, 0, 2);
    formats::IndexedImage img = blank_canvas();
    // 0x09054: the screen cleared (100F:00EF), a 20 x 10 panel at (0, 0x20),
    // and the labels (DS:0x6FBE, 0x6FC2, 0x6FBA, 0x6FB6, 0x6FB2) at x 0x20.
    draw_panel(img, art, 0, 0x20, 20, 10);
    draw_text(img, art, Font::Font1, 0x20, 0x36, "Initial funding");
    draw_text(img, art, Font::Font1, 0x20, 0x64, "  Skill level");
    draw_text(img, art, Font::Font1, 0x20, 0x84, "  Choose name");
    draw_text(img, art, Font::Font1, 0x20, 0x94, "  Load a game");
    draw_text(img, art, Font::Font1, 0x20, 0xA4, "       OK");
    // The loop (0x27DF6-0x27F01): plain stone under the values (0x0D623),
    // the funds DS:0x6C0C = 3496:1718[level] in 5 digits, mode 1 (100F:17E2),
    // and the two names (100F:142C).
    draw_stone(img, art, 0xF0, 0x40, 3, 1);
    draw_stone(img, art, 0xF0, 0x60, 3, 1);
    draw_stone(img, art, 0x20, 0x40, 8, 2);
    draw_number(img, art, Font::Font1, 0xF0, 0x44, systems::campaign::kStartingFunding[static_cast<size_t>(level)], 5,
                1);
    draw_text(img, art, Font::Font1, 0x20, 0x48, kFundingRecords[static_cast<size_t>(level)]);
    draw_text(img, art, Font::Font1, 0xF0, 0x64, kDifficultyRecords[static_cast<size_t>(skill)]);
    std::vector<Button> buttons = start_buttons(extras != nullptr);
    if (extras) {
        if (extras->tutorial) draw_text(img, art, Font::Font1, 0x24, 0x14, extras->tutorial);
        if (extras->settings) draw_text(img, art, Font::Font1, 0xC4, 0x14, extras->settings);
        if (!extras->tutorial) buttons[kStartTutorial].cx = -10;  // off the canvas
        if (!extras->settings) buttons[kStartSettings].cx = -10;
    }
    ButtonTracker tracker;
    tracker.timer = kStartButtonTimer;
    draw_buttons(img, art.blocks, buttons, tracker, Pointer{});
    return img;
}

}  // namespace gaius::ui
