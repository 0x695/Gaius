// SPDX-License-Identifier: GPL-3.0-or-later
// Gaius — render/province_render.hpp
//
// The province view: the 40 x 40 province map and its armies and Cohorts,
// drawn from the game's own sheets into an indexed image (no SDL).
//
// With DS:0x6CAE set (the province view) the engine loads FIXT3.PL8 and
// SPRITE2.PL8 where the city view keeps FIXTS.PL8 and MOREMEN.PL8 (renderer
// findings section 1), scrolls by whole 16 px cells (DS:0x6CB2, DS:0x6CB0,
// 0x065D9, clamped to 0-20 and 0-29 by 0x066FE) and draws the actors of types
// 11 and up through the same routine as the city's walkers (0x6834 ->
// 0x6931 -> 0x6946): the frame +0x00 with its bottom edge at y + 8.
//
// The tile -> frame rule is DEFINITIVE (0x20BB5, the province draw, read on
// 2026-12-13, and DOSBox captures of the running original matched pixel for
// pixel; dispatch findings section 55): the frame is the tile & 0x7F, except
// that the armies' spawn markers are drawn as what lies under them -- the sea
// ones (0x51-0x58) as water, frame 0, the land ones (0x59-0x60) as grass,
// frame 0x1D. Bit 0x80 (a province actor stands there) is masked off. The
// view is 20 x 11 cells from (0, 0) at the scroll (DS:0x6CB2, DS:0x6CB0), in
// whole cells; the palette is the city's SHADE.256 (the captures agree).

#pragma once

#include <array>
#include <string>

#include "formats/common/types.hpp"
#include "formats/empire2/empire2.hpp"
#include "model/city_state.hpp"

namespace gaius::render {

struct ProvinceSprites {
    formats::PL8Sheet terrain;  // FIXT3.PL8
    formats::PL8Sheet units;    // SPRITE2.PL8
    formats::Palette palette;   // SHADE.256
};

ProvinceSprites load_province_sprites(const std::string& asset_dir);

inline constexpr int kProvincePx = 16;

// The FIXT3.PL8 frame of a province map byte (0x20BF0).
inline int province_frame(uint8_t cell) {
    const int t = cell & 0x7F;
    if (t >= 0x51 && t <= 0x58) return 0;     // a sea spawn marker: water
    if (t >= 0x59 && t <= 0x60) return 0x1D;  // a land spawn marker: grass
    return t;
}

// Draws the whole map (640 x 640) with the province actors over it, in order
// of y as the draw list sorts them.
void render_province(const formats::empire2::EmpireMap& map, const ProvinceSprites& sprites,
                     const std::array<model::Actor, model::kActorCount>& actors, formats::IndexedImage& out);

}  // namespace gaius::render
