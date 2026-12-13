// SPDX-License-Identifier: GPL-3.0-or-later
// Gaius — ui/start_screen.hpp
//
// The original's start screen (0x27DDF, called from the main loop's new game
// at 0x0F74F): "Initial funding" with the level's name and its Denarii,
// "Skill level", "Choose name", "Load a game" and "OK", drawn once by
// 0x09054 and each frame by the loop. Transcribed from the US-build CSR.EXE;
// findings section 52 (the lead renumbers on merge).

#pragma once

#include <string>
#include <vector>

#include "formats/common/types.hpp"
#include "ui/buttons.hpp"
#include "ui/interface.hpp"

namespace gaius::ui {

// The buttons of DS:0x1472, in table order (seven records), then Gaius's two
// extras when they are drawn.
enum StartButton {
    kStartFundingDown = 0,     // (12, 4) down arrow -> 0x27F54: the next level, less money
    kStartFundingUp = 1,       // (13, 4) up arrow -> 0x27F60: the level before, more money
    kStartDifficultyDown = 2,  // (12, 6) down arrow -> 0x27F78
    kStartDifficultyUp = 3,    // (13, 6) up arrow -> 0x27F6C
    kStartChooseName = 4,      // (12, 8) mode 3 -> 0x27F84, the name dialog
    kStartLoad = 5,            // (12, 9) mode 3 -> 0x27FA9, the file dialog
    kStartOk = 6,              // (12, 10) mode 0 -> 0x2804E
    kStartTutorial = 7,        // Gaius's own: the tutorial on or off
    kStartSettings = 8,        // Gaius's own: the Settings screen
};
inline constexpr int kStartButtonTimer = 25;  // DS:0x6D62 = 0x19 while the screen runs (10 elsewhere)
// 0x2804E sets DS:0x6D46 = 10 and the loop runs until it has counted down to
// 1: OK shows pressed for nine more frames before the game begins.
inline constexpr int kStartOkFrames = 9;

// Gaius's additions, drawn in the black band above the original's panel
// (rows 0-31, which the original leaves empty). Null labels: none drawn.
struct StartExtras {
    const char* tutorial = nullptr;  // e.g. "Tutorial On"
    const char* settings = nullptr;  // e.g. "Settings"
    bool tutorial_on = false;
};

std::vector<Button> start_buttons(bool extras);

// 0x27F54-0x27F83: an arrow moves the funding level (0-9) or the difficulty
// (0-2) one step within its range. Other buttons change nothing here.
void start_arrow(int button, int& funding_level, int& difficulty);

// The screen at rest: 0x09054's panel and labels, the loop's stones, the
// funds, the level's and the difficulty's names, and the buttons. `extras`
// adds Gaius's two buttons above the panel.
formats::IndexedImage compose_start_screen(const InterfaceArt& art, int funding_level, int difficulty,
                                           const StartExtras* extras = nullptr);

}  // namespace gaius::ui
