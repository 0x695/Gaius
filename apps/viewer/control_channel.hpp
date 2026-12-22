// SPDX-License-Identifier: GPL-3.0-or-later
// Gaius -- apps/viewer/control_channel.hpp
//
// `gaius_viewer --control DIR`: the same steps given while the game runs, for a program or an agent that plays it.
// Lines appended to DIR/cmd.txt are read as they arrive (no frame numbers); each input step takes a frame of its own.
// Beside the script's steps (click, rclick, down, up, move, key, text, shot, quit):
//
//   run N         N frames of the original's main loop (game time) as fast as they can go, then time stands still
//                 again; time also stops when the game stops it (a page, a battle, a promotion offer)
//   wait N        N drawn frames without game time (a page's animation, a toast)
//   hold KEY N    an arrow key held for N drawn frames: the map scrolls (pushed key events would be one frame's press)
// A `click` is a down and, two frames later, an up, as a hand's click is.
//   state PATH    a JSON readout of the game: screen, date, funds, people, ratings, rank, the message on show ...
//   save PATH     the city as a save file           load PATH     a save file into the game
//   ack ID        "ID" appended to DIR/ack.txt once every step before it is done (the driver waits for it)
//
// In control mode game time runs only through `run`, and leaving the window does not pause the game.
// scripts/play_driver.py is the other end (on Windows and, through scripts/play_web.mjs, in a browser).

#pragma once

#include <algorithm>
#include <cstddef>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

namespace gaius::viewer {

struct ControlChannel {
    std::string dir;
    std::streamoff offset = 0;
    std::string partial;
    std::vector<std::string> pending;  // lines not yet taken, in order
    size_t next = 0;
    long budget = 0;      // game frames still to run
    int wait_frames = 0;  // drawn frames to wait

    bool on() const { return !dir.empty(); }
    // New complete lines of DIR/cmd.txt.
    void poll() {
        std::ifstream in(dir + "/cmd.txt", std::ios::binary);
        if (!in) return;
        in.seekg(0, std::ios::end);
        const std::streamoff size = in.tellg();
        if (size <= offset) return;
        in.seekg(offset);
        std::string data(static_cast<size_t>(size - offset), '\0');
        in.read(data.data(), static_cast<std::streamsize>(data.size()));
        offset = size;
        partial += data;
        size_t start = 0;
        for (size_t nl; (nl = partial.find('\n', start)) != std::string::npos; start = nl + 1) {
            std::string line = partial.substr(start, nl - start);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (const size_t hash = line.find('#'); hash != std::string::npos) line.resize(hash);
            if (line.find_first_not_of(" \t") != std::string::npos) pending.push_back(line);
        }
        partial.erase(0, start);
    }
    bool idle() const { return budget == 0 && wait_frames == 0; }
    // Keys held by `hold` (SDL scancodes) and the frames left.
    std::vector<std::pair<int, int>> holds;
    void hold(int code, int frames) { holds.emplace_back(code, frames); }
    bool held(int code) const {
        for (const auto& h : holds)
            if (h.first == code && h.second > 0) return true;
        return false;
    }
    void tick_holds() {
        for (auto& h : holds)
            if (h.second > 0) --h.second;
        holds.erase(std::remove_if(holds.begin(), holds.end(), [](const std::pair<int, int>& h) { return h.second <= 0; }),
                    holds.end());
    }
    // Lines to take before the rest (a click's down, wait and up).
    void insert_next(const std::vector<std::string>& lines) {
        pending.insert(pending.begin() + static_cast<std::ptrdiff_t>(next), lines.begin(), lines.end());
    }
    bool has_next() const { return next < pending.size(); }
    std::string take() { return pending[next++]; }
    void ack(const std::string& id) const {
        std::ofstream out(dir + "/ack.txt", std::ios::app | std::ios::binary);
        out << id << "\n";
    }
};

}  // namespace gaius::viewer
