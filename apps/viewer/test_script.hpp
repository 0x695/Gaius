// SPDX-License-Identifier: GPL-3.0-or-later
// Gaius -- apps/viewer/test_script.hpp
//
// `gaius_viewer --test-script FILE`: input played into the running game, for play-testing without a person at the
// keyboard. Each line is a frame number and a step; at that frame the step becomes SDL events pushed onto SDL's own
// queue, so they go through translate_event and the viewer's handlers exactly as a player's would. Pictures are the
// game's 320 x 200 frame. Coordinates are logical (the 320 x 200 picture). `#` starts a comment.
//
//   120 click X Y      left button down and up (with the pointer moved there first)
//   120 rclick X Y     right button down and up
//   120 down X Y       left button down          120 up X Y     left button up
//   120 move X Y       the pointer moves there (with the left button held while a `down` is open)
//   120 key NAME       a key down and up, NAME as SDL_GetKeyFromName reads it (F1, Return, Escape, H, Space ...)
//   120 text STRING    typed text (SDL_TEXTINPUT, one event a character; the rest of the line, spaces included)
//   120 shot PATH      the picture at the end of that frame, as a PNG
//   120 fdown ID X Y    a finger down at a WINDOW pixel (ID 0, 1 ...); fmove ID X Y, fup ID X Y
//   120 tap X Y         a finger down and up there
//   120 sleep MS        the game waits that long (a long press)
//   120 winshot PATH    the whole window at the end of that frame, touch buttons and side bars included
//   120 quit           the game ends (the away save is written as on closing the window)

#pragma once

#include <SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "apps/viewer/control_channel.hpp"

namespace gaius::viewer {

struct ScriptStep {
    enum Kind { Click, RClick, Down, Up, Move, Key, Text, Shot, Quit, FDown, FMove, FUp, Tap, Sleep, WinShot } kind = Click;
    int frame = 0;
    int x = 0, y = 0;
    int finger = 0;  // the finger steps
    std::string text;  // the key's name, the text, or the picture's path
};

// Steps in frame order (a stable sort keeps a frame's steps in the order written). A line it cannot read is reported
// and left out.
inline std::vector<ScriptStep> parse_test_script(std::istream& in) {
    std::vector<ScriptStep> out;
    std::string line;
    int number = 0;
    while (std::getline(in, line)) {
        ++number;
        if (const size_t hash = line.find('#'); hash != std::string::npos) line.resize(hash);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::istringstream ls(line);
        ScriptStep st;
        std::string word;
        if (!(ls >> st.frame >> word)) continue;
        bool ok = true;
        if (word == "click" || word == "rclick" || word == "down" || word == "up" || word == "move") {
            st.kind = word == "click"    ? ScriptStep::Click
                      : word == "rclick" ? ScriptStep::RClick
                      : word == "down"   ? ScriptStep::Down
                      : word == "up"     ? ScriptStep::Up
                                         : ScriptStep::Move;
            ok = static_cast<bool>(ls >> st.x >> st.y);
        } else if (word == "key" || word == "shot") {
            st.kind = word == "key" ? ScriptStep::Key : ScriptStep::Shot;
            ok = static_cast<bool>(ls >> st.text);
        } else if (word == "text") {
            st.kind = ScriptStep::Text;
            std::getline(ls, st.text);
            if (!st.text.empty() && st.text.front() == ' ') st.text.erase(0, 1);
        } else if (word == "fdown" || word == "fmove" || word == "fup") {
            st.kind = word == "fdown" ? ScriptStep::FDown : word == "fmove" ? ScriptStep::FMove : ScriptStep::FUp;
            ok = static_cast<bool>(ls >> st.finger >> st.x >> st.y);
        } else if (word == "tap") {
            st.kind = ScriptStep::Tap;
            ok = static_cast<bool>(ls >> st.x >> st.y);
        } else if (word == "sleep") {
            st.kind = ScriptStep::Sleep;
            ok = static_cast<bool>(ls >> st.x);
        } else if (word == "winshot") {
            st.kind = ScriptStep::WinShot;
            ok = static_cast<bool>(ls >> st.text);
        } else if (word == "quit") {
            st.kind = ScriptStep::Quit;
        } else {
            ok = false;
        }
        if (!ok) {
            std::printf("--test-script: line %d not understood\n", number);
            continue;
        }
        out.push_back(st);
    }
    std::stable_sort(out.begin(), out.end(), [](const ScriptStep& a, const ScriptStep& b) { return a.frame < b.frame; });
    return out;
}

inline std::vector<ScriptStep> read_test_script(const std::string& path) {
    std::ifstream in(path);
    if (!in) {
        std::printf("--test-script: cannot read %s\n", path.c_str());
        return {};
    }
    return parse_test_script(in);
}

inline bool finger_step(const ScriptStep& st) {
    return st.kind == ScriptStep::FDown || st.kind == ScriptStep::FMove || st.kind == ScriptStep::FUp ||
           st.kind == ScriptStep::Tap;
}

// The SDL events of one step, at window point (wx, wy) of window `window_id`. A held left button (a `down` not yet
// `up`) is remembered so that `move` drags, as a held mouse button does.
inline std::vector<SDL_Event> script_events(const ScriptStep& st, int wx, int wy, Uint32 window_id, int window_w = 0,
                                            int window_h = 0) {
    static bool left_held = false;
    std::vector<SDL_Event> out;
    const auto motion = [&] {
        SDL_Event e{};
        e.type = SDL_MOUSEMOTION;
        e.motion.windowID = window_id;
        e.motion.x = wx;
        e.motion.y = wy;
        e.motion.state = left_held ? SDL_BUTTON_LMASK : 0;
        out.push_back(e);
    };
    const auto button = [&](Uint32 type, Uint8 which) {
        SDL_Event e{};
        e.type = type;
        e.button.windowID = window_id;
        e.button.button = which;
        e.button.state = type == SDL_MOUSEBUTTONDOWN ? SDL_PRESSED : SDL_RELEASED;
        e.button.clicks = 1;
        e.button.x = wx;
        e.button.y = wy;
        out.push_back(e);
    };
    switch (st.kind) {
        case ScriptStep::Click:
            motion();
            button(SDL_MOUSEBUTTONDOWN, SDL_BUTTON_LEFT);
            button(SDL_MOUSEBUTTONUP, SDL_BUTTON_LEFT);
            break;
        case ScriptStep::RClick:
            motion();
            button(SDL_MOUSEBUTTONDOWN, SDL_BUTTON_RIGHT);
            button(SDL_MOUSEBUTTONUP, SDL_BUTTON_RIGHT);
            break;
        case ScriptStep::Down:
            motion();
            button(SDL_MOUSEBUTTONDOWN, SDL_BUTTON_LEFT);
            left_held = true;
            break;
        case ScriptStep::Up:
            motion();
            button(SDL_MOUSEBUTTONUP, SDL_BUTTON_LEFT);
            left_held = false;
            break;
        case ScriptStep::Move:
            motion();
            break;
        case ScriptStep::Key: {
            const SDL_Keycode sym = SDL_GetKeyFromName(st.text.c_str());
            if (sym == SDLK_UNKNOWN) {
                std::printf("--test-script: no key called %s\n", st.text.c_str());
                break;
            }
            for (Uint32 type : {static_cast<Uint32>(SDL_KEYDOWN), static_cast<Uint32>(SDL_KEYUP)}) {
                SDL_Event e{};
                e.type = type;
                e.key.windowID = window_id;
                e.key.state = type == SDL_KEYDOWN ? SDL_PRESSED : SDL_RELEASED;
                e.key.keysym.sym = sym;
                e.key.keysym.scancode = SDL_GetScancodeFromKey(sym);
                out.push_back(e);
            }
            break;
        }
        case ScriptStep::Text:
            for (char c : st.text) {
                SDL_Event e{};
                e.type = SDL_TEXTINPUT;
                e.text.windowID = window_id;
                e.text.text[0] = c;
                out.push_back(e);
            }
            break;
        case ScriptStep::FDown:
        case ScriptStep::FMove:
        case ScriptStep::FUp:
        case ScriptStep::Tap: {
            if (window_w <= 0 || window_h <= 0) break;
            const auto push = [&](Uint32 type) {
                SDL_Event e{};
                e.type = type;
                e.tfinger.windowID = window_id;
                e.tfinger.fingerId = st.finger;
                e.tfinger.x = (st.x + 0.5f) / window_w;
                e.tfinger.y = (st.y + 0.5f) / window_h;
                out.push_back(e);
            };
            if (st.kind == ScriptStep::FDown || st.kind == ScriptStep::Tap) push(SDL_FINGERDOWN);
            if (st.kind == ScriptStep::FMove) push(SDL_FINGERMOTION);
            if (st.kind == ScriptStep::FUp || st.kind == ScriptStep::Tap) push(SDL_FINGERUP);
            break;
        }
        case ScriptStep::Shot:
        case ScriptStep::Quit:
        case ScriptStep::Sleep:
        case ScriptStep::WinShot:
            break;
    }
    return out;
}

}  // namespace gaius::viewer
