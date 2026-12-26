// SPDX-License-Identifier: GPL-3.0-or-later
// Gaius — apps/viewer/touch_names.hpp
//
// What a finger held on the map says is under it: a finger cannot hover, and covers what it points at. Gaius's own
// (the original names nothing on the map); the tile ids are the ones systems/ reads.

#pragma once

#include <cstdint>

#include "apps/viewer/guidance.hpp"

namespace gaius::viewer {

inline const char* city_tile_name(uint8_t t) {
    if (city_water_tile(t)) return "Water";
    if (city_rubble_tile(t)) return "Rubble";
    if (t >= 0x1D && t <= 0x35) return "Open land";
    if (t >= 0x36 && t <= 0x41) return "Road";
    if (t >= 0x42 && t <= 0x49) return "Reservoir or pipe";
    if (t >= 0x92 && t <= 0x9F) return "Wall";
    if (t >= 0xB3 && t <= 0xB7) return "Plaza";
    if (t == 0xB8 || t == 0xB9) return "Well";
    if (t >= 0xBA && t <= 0xBD) return "Fountain";
    if (t >= 0xC8 && t <= 0xD7) return "Housing";
    if (t >= 0xD8 && t <= 0xDF) return "Temple";
    if (t >= 0xE0 && t <= 0xE7) return "Forum";
    if (t >= 0xE8 && t <= 0xEA) return "Bath Houses";
    if (t == 0xEB) return "Oracle";
    if (t == 0xEC) return "School";
    if (t == 0xED) return "Hospital";
    if (t == 0xEE) return "Prefecture";
    if (t == 0xEF) return "Barracks";
    if (t == 0xF0) return "Theater";
    if (t == 0xF1) return "Coliseum";
    if (t == 0xF2) return "Hippodrome";
    if (t == 0xF3) return "Heavy Industry";
    if (t == 0xF4) return "Market";
    if (t == 0xF5 || t == 0xF6) return "Workshop";
    return "A building";
}

inline const char* province_tile_name(uint8_t tile) {
    const uint8_t t = tile & 0x7F;
    if (province_city_tile(t)) return "Your city";
    if (town_grade(t) != 0) return "A town";
    if (province_highway_tile(t)) return "Imperial Highway";
    if (t < 0x1D || (t >= 0x4E && t <= 0x58)) return "Water";  // 0x4E-0x50 are the open sea
    if (t >= 0x36 && t <= 0x49) return "Road";
    if ((t >= 0x1D && t <= 0x35) || (t >= 0x59 && t <= 0x60)) return "Open land";
    return "A wall or a fort";
}

}  // namespace gaius::viewer
