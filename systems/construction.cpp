// SPDX-License-Identifier: GPL-3.0-or-later
#include "systems/construction.hpp"

#include <algorithm>
#include <initializer_list>

#include "systems/month.hpp"
#include "systems/service.hpp"
#include "systems/sounds.hpp"

namespace gaius::systems::construction {

PlacementSpec placement_spec(CommandId id) {
    using K = PlacementKind;
    switch (id) {
        // --- Single-cell seeds (handler writes one `mov es:[bx], imm`) ---
        case CommandId::ReservoirPipe: return {K::DragAutoTiled, 0, 1, 1};  // pipes by drag, a reservoir on water
        case CommandId::Tower:         return {K::DragAutoTiled, 0, 1, 1};  // a wall piece becomes its tower: place_tower
        case CommandId::Well:          return {K::SingleCell, 0xB8, 1, 1};
        case CommandId::Fountain:      return {K::SingleCell, 0xBA, 1, 1};
        case CommandId::Housing:       return {K::SingleCell, 0xC8, 1, 1};
        case CommandId::Temple:        return {K::SingleCell, 0xD8, 1, 1};
        case CommandId::BathHouses:    return {K::SingleCell, 0xE8, 1, 1};
        case CommandId::Prefecture:    return {K::SingleCell, 0xEE, 1, 1};

        // --- Multi-cell (shared routine at 0x1232E; W/H from [0x6D08]/[0x6D06], seed from [0x6D04]) ---
        case CommandId::Oracle:        return {K::MultiCell, 0xEB, 2, 1};
        case CommandId::School:        return {K::MultiCell, 0xEC, 2, 2};
        case CommandId::Hospital:      return {K::MultiCell, 0xED, 2, 2};
        case CommandId::Barracks:      return {K::MultiCell, 0xEF, 3, 3};
        case CommandId::Theater:       return {K::MultiCell, 0xF0, 2, 1};
        case CommandId::Coliseum:      return {K::MultiCell, 0xF1, 3, 2};
        case CommandId::Hippodrome:    return {K::MultiCell, 0xF2, 4, 2};
        case CommandId::HeavyIndustry: return {K::MultiCell, 0xF3, 4, 4};
        case CommandId::Market:        return {K::MultiCell, 0xF4, 2, 2};

        // --- Footprint known, seed chosen per variant at runtime ---
        case CommandId::Forum:         return {K::VariantSelected, 0, 4, 4};  // 8 grades (Aventine..Romanum)
        case CommandId::Workshop:      return {K::VariantSelected, 0, 3, 3};  // 8 goods types

        // --- Drag-based auto-tiling; tile depends on neighbours ---
        case CommandId::Road:
        case CommandId::Wall:
        case CommandId::Plaza:
        case CommandId::ClearArea:     return {K::DragAutoTiled, 0, 1, 1};

        default: return {K::NonPlacing, 0, 0, 0};
    }
}

namespace {

bool footprint_ok(const model::CityMap& city, int x, int y, int w, int h) {
    if (x < 0 || y < 0) return false;
    if (x + w > model::kCityW || y + h > model::kCityH) return false;
    for (int cy = y; cy < y + h; ++cy) {
        for (int cx = x; cx < x + w; ++cx) {
            if (!is_buildable_terrain(city.tile[cy][cx])) return false;
        }
    }
    return true;
}

}  // namespace

bool can_place(const model::CityMap& city, CommandId id, int x, int y) {
    PlacementSpec spec = placement_spec(id);
    if (spec.kind != PlacementKind::SingleCell && spec.kind != PlacementKind::MultiCell) return false;
    return footprint_ok(city, x, y, spec.width, spec.height);
}

bool place(model::CityMap& city, CommandId id, int x, int y) {
    if (!can_place(city, id, x, y)) return false;
    PlacementSpec spec = placement_spec(id);
    for (int cy = y; cy < y + spec.height; ++cy) {
        for (int cx = x; cx < x + spec.width; ++cx) {
            city.tile[cy][cx] = spec.seed_tile;
            // 7BB4 records which part of the building each cell is: 4*dy + dx
            // (0 = anchor). Transcribed from the engine's shared footprint writer
            // (flat 0x1232E, `mov es:[bx+0x7bb4], cl` with cl = dy*4 + dx) and
            // confirmed on every multi-cell building in four real saves. The
            // housing pass only dispatches anchors, so this is load-bearing.
            city.operational_state[cy][cx] = static_cast<uint8_t>(4 * (cy - y) + (cx - x));
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// Drag-built commands -- see the header and findings section 18.

const std::array<RoadPattern, 161> kRoadPatterns = {{
    // 3496:0A9A: neighbours N NE E SE S SW W NW; tile; modes N E S W
    {{0, 2, 0, 2, 0, 2, 0, 2}, 0x37, {0, 0, 0, 0}},
    {{1, 0, 0, 2, 0, 2, 0, 0}, 0x36, {1, 0, 0, 0}},
    {{0, 0, 1, 0, 0, 2, 0, 2}, 0x37, {0, 1, 0, 0}},
    {{0, 2, 0, 0, 1, 0, 0, 2}, 0x36, {0, 0, 1, 0}},
    {{0, 2, 0, 2, 0, 0, 1, 0}, 0x37, {0, 0, 0, 1}},
    {{1, 1, 0, 2, 0, 2, 0, 0}, 0x36, {2, 0, 0, 0}},
    {{0, 0, 1, 1, 0, 2, 0, 2}, 0x37, {0, 2, 0, 0}},
    {{0, 2, 0, 0, 1, 1, 0, 2}, 0x36, {0, 0, 2, 0}},
    {{0, 2, 0, 2, 0, 0, 1, 1}, 0x37, {0, 0, 0, 2}},
    {{1, 0, 0, 2, 0, 2, 0, 1}, 0x36, {3, 0, 0, 0}},
    {{0, 1, 1, 0, 0, 2, 0, 2}, 0x37, {0, 3, 0, 0}},
    {{0, 2, 0, 1, 1, 0, 0, 2}, 0x36, {0, 0, 3, 0}},
    {{0, 2, 0, 2, 0, 1, 1, 0}, 0x37, {0, 0, 0, 3}},
    {{1, 1, 0, 2, 0, 2, 0, 1}, 0x36, {4, 0, 0, 0}},
    {{0, 1, 1, 1, 0, 2, 0, 2}, 0x37, {0, 4, 0, 0}},
    {{0, 2, 0, 1, 1, 1, 0, 2}, 0x36, {0, 0, 4, 0}},
    {{0, 2, 0, 2, 0, 1, 1, 1}, 0x37, {0, 0, 0, 4}},
    {{1, 0, 1, 0, 0, 2, 0, 0}, 0x3B, {1, 1, 0, 0}},
    {{1, 1, 1, 0, 0, 2, 0, 0}, 0x3B, {2, 3, 0, 0}},
    {{1, 0, 1, 1, 0, 2, 0, 0}, 0x3B, {1, 2, 0, 0}},
    {{1, 0, 1, 0, 0, 2, 0, 1}, 0x3B, {3, 1, 0, 0}},
    {{1, 1, 1, 1, 0, 2, 0, 0}, 0x3B, {2, 4, 0, 0}},
    {{1, 0, 1, 1, 0, 2, 0, 1}, 0x3B, {3, 2, 0, 0}},
    {{1, 1, 1, 0, 0, 2, 0, 1}, 0x3B, {4, 3, 0, 0}},
    {{1, 1, 1, 1, 0, 2, 0, 1}, 0x3B, {4, 4, 0, 0}},
    {{0, 0, 1, 0, 1, 0, 0, 2}, 0x38, {0, 1, 1, 0}},
    {{0, 1, 1, 0, 1, 0, 0, 2}, 0x38, {0, 3, 1, 0}},
    {{0, 0, 1, 1, 1, 0, 0, 2}, 0x38, {0, 2, 3, 0}},
    {{0, 0, 1, 0, 1, 1, 0, 2}, 0x38, {0, 1, 2, 0}},
    {{0, 1, 1, 1, 1, 0, 0, 2}, 0x38, {0, 4, 3, 0}},
    {{0, 0, 1, 1, 1, 1, 0, 2}, 0x38, {0, 2, 4, 0}},
    {{0, 1, 1, 0, 1, 1, 0, 2}, 0x38, {0, 3, 2, 0}},
    {{0, 1, 1, 1, 1, 1, 0, 2}, 0x38, {0, 4, 4, 0}},
    {{0, 2, 0, 0, 1, 0, 1, 0}, 0x39, {0, 0, 1, 1}},
    {{0, 2, 0, 0, 1, 1, 1, 0}, 0x39, {0, 0, 2, 3}},
    {{0, 2, 0, 1, 1, 0, 1, 0}, 0x39, {0, 0, 3, 1}},
    {{0, 2, 0, 0, 1, 0, 1, 1}, 0x39, {0, 0, 1, 2}},
    {{0, 2, 0, 1, 1, 1, 1, 0}, 0x39, {0, 0, 4, 3}},
    {{0, 2, 0, 1, 1, 0, 1, 1}, 0x39, {0, 0, 3, 2}},
    {{0, 2, 0, 0, 1, 1, 1, 1}, 0x39, {0, 0, 2, 4}},
    {{0, 2, 0, 1, 1, 1, 1, 1}, 0x39, {0, 0, 4, 4}},
    {{1, 0, 0, 2, 0, 0, 1, 0}, 0x3A, {1, 0, 0, 1}},
    {{1, 1, 0, 2, 0, 0, 1, 0}, 0x3A, {2, 0, 0, 1}},
    {{1, 0, 0, 2, 0, 1, 1, 0}, 0x3A, {1, 0, 0, 3}},
    {{1, 0, 0, 2, 0, 0, 1, 1}, 0x3A, {3, 0, 0, 2}},
    {{1, 1, 0, 2, 0, 1, 1, 0}, 0x3A, {2, 0, 0, 3}},
    {{1, 0, 0, 2, 0, 1, 1, 1}, 0x3A, {3, 0, 0, 4}},
    {{1, 1, 0, 2, 0, 0, 1, 1}, 0x3A, {4, 0, 0, 2}},
    {{1, 1, 0, 2, 0, 1, 1, 1}, 0x3A, {4, 0, 0, 4}},
    {{1, 0, 0, 0, 1, 0, 0, 0}, 0x36, {1, 0, 1, 0}},
    {{1, 1, 0, 0, 1, 0, 0, 0}, 0x36, {2, 0, 1, 0}},
    {{1, 0, 0, 1, 1, 0, 0, 0}, 0x36, {1, 0, 3, 0}},
    {{1, 0, 0, 0, 1, 1, 0, 0}, 0x36, {1, 0, 2, 0}},
    {{1, 0, 0, 0, 1, 0, 0, 1}, 0x36, {3, 0, 1, 0}},
    {{1, 1, 0, 1, 1, 0, 0, 0}, 0x36, {2, 0, 3, 0}},
    {{1, 0, 0, 1, 1, 1, 0, 0}, 0x36, {1, 0, 4, 0}},
    {{1, 0, 0, 0, 1, 1, 0, 1}, 0x36, {3, 0, 2, 0}},
    {{1, 1, 0, 0, 1, 0, 0, 1}, 0x36, {4, 0, 1, 0}},
    {{1, 1, 0, 1, 1, 1, 0, 0}, 0x36, {2, 0, 4, 0}},
    {{1, 0, 0, 1, 1, 1, 0, 1}, 0x36, {3, 0, 4, 0}},
    {{1, 1, 0, 0, 1, 1, 0, 1}, 0x36, {4, 0, 2, 0}},
    {{1, 1, 0, 1, 1, 0, 0, 1}, 0x36, {4, 0, 3, 0}},
    {{1, 1, 0, 0, 1, 1, 0, 0}, 0x36, {2, 0, 2, 0}},
    {{1, 0, 0, 1, 1, 0, 0, 1}, 0x36, {3, 0, 3, 0}},
    {{1, 1, 0, 1, 1, 1, 0, 1}, 0x36, {4, 0, 4, 0}},
    {{0, 0, 1, 0, 0, 0, 1, 0}, 0x37, {0, 1, 0, 1}},
    {{0, 1, 1, 0, 0, 0, 1, 0}, 0x37, {0, 3, 0, 1}},
    {{0, 0, 1, 1, 0, 0, 1, 0}, 0x37, {0, 2, 0, 1}},
    {{0, 0, 1, 0, 0, 1, 1, 0}, 0x37, {0, 1, 0, 3}},
    {{0, 0, 1, 0, 0, 0, 1, 1}, 0x37, {0, 1, 0, 2}},
    {{0, 1, 1, 1, 0, 0, 1, 0}, 0x37, {0, 4, 0, 1}},
    {{0, 0, 1, 1, 0, 1, 1, 0}, 0x37, {0, 2, 0, 3}},
    {{0, 0, 1, 0, 0, 1, 1, 1}, 0x37, {0, 1, 0, 4}},
    {{0, 1, 1, 0, 0, 0, 1, 1}, 0x37, {0, 3, 0, 2}},
    {{0, 1, 1, 1, 0, 1, 1, 0}, 0x37, {0, 4, 0, 3}},
    {{0, 0, 1, 1, 0, 1, 1, 1}, 0x37, {0, 2, 0, 4}},
    {{0, 1, 1, 0, 0, 1, 1, 1}, 0x37, {0, 3, 0, 4}},
    {{0, 1, 1, 1, 0, 0, 1, 1}, 0x37, {0, 4, 0, 2}},
    {{0, 1, 1, 0, 0, 1, 1, 0}, 0x37, {0, 3, 0, 3}},
    {{0, 0, 1, 1, 0, 0, 1, 1}, 0x37, {0, 2, 0, 2}},
    {{0, 1, 1, 1, 0, 1, 1, 1}, 0x37, {0, 4, 0, 4}},
    {{1, 0, 1, 0, 1, 0, 0, 0}, 0x3F, {1, 1, 1, 0}},
    {{1, 1, 1, 0, 1, 0, 0, 0}, 0x3F, {2, 3, 1, 0}},
    {{1, 0, 1, 1, 1, 0, 0, 0}, 0x3F, {1, 2, 3, 0}},
    {{1, 0, 1, 0, 1, 1, 0, 0}, 0x3F, {1, 1, 2, 0}},
    {{1, 0, 1, 0, 1, 0, 0, 1}, 0x3F, {3, 1, 1, 0}},
    {{1, 1, 1, 1, 1, 0, 0, 0}, 0x3F, {2, 4, 3, 0}},
    {{1, 0, 1, 1, 1, 1, 0, 0}, 0x3F, {1, 2, 4, 0}},
    {{1, 0, 1, 0, 1, 1, 0, 1}, 0x3F, {3, 1, 2, 0}},
    {{1, 1, 1, 0, 1, 0, 0, 1}, 0x3F, {4, 3, 1, 0}},
    {{1, 1, 1, 1, 1, 1, 0, 0}, 0x3F, {2, 4, 4, 0}},
    {{1, 0, 1, 1, 1, 1, 0, 1}, 0x3F, {3, 2, 4, 0}},
    {{1, 1, 1, 0, 1, 1, 0, 1}, 0x3F, {4, 3, 2, 0}},
    {{1, 1, 1, 1, 1, 0, 0, 1}, 0x3F, {4, 4, 3, 0}},
    {{1, 1, 1, 0, 1, 1, 0, 0}, 0x3F, {2, 3, 2, 0}},
    {{1, 0, 1, 1, 1, 0, 0, 1}, 0x3F, {3, 2, 3, 0}},
    {{1, 1, 1, 1, 1, 1, 0, 1}, 0x3F, {4, 4, 4, 0}},
    {{0, 0, 1, 0, 1, 0, 1, 0}, 0x3C, {0, 1, 1, 1}},
    {{0, 1, 1, 0, 1, 0, 1, 0}, 0x3C, {0, 3, 1, 1}},
    {{0, 0, 1, 1, 1, 0, 1, 0}, 0x3C, {0, 2, 3, 1}},
    {{0, 0, 1, 0, 1, 1, 1, 0}, 0x3C, {0, 1, 2, 3}},
    {{0, 0, 1, 0, 1, 0, 1, 1}, 0x3C, {0, 1, 1, 2}},
    {{0, 1, 1, 1, 1, 0, 1, 0}, 0x3C, {0, 4, 3, 1}},
    {{0, 0, 1, 1, 1, 1, 1, 0}, 0x3C, {0, 2, 4, 3}},
    {{0, 0, 1, 0, 1, 1, 1, 1}, 0x3C, {0, 1, 2, 4}},
    {{0, 1, 1, 0, 1, 0, 1, 1}, 0x3C, {0, 3, 1, 2}},
    {{0, 1, 1, 1, 1, 1, 1, 0}, 0x3C, {0, 4, 4, 3}},
    {{0, 0, 1, 1, 1, 1, 1, 1}, 0x3C, {0, 2, 4, 4}},
    {{0, 1, 1, 0, 1, 1, 1, 1}, 0x3C, {0, 3, 2, 4}},
    {{0, 1, 1, 1, 1, 0, 1, 1}, 0x3C, {0, 4, 3, 2}},
    {{0, 1, 1, 0, 1, 1, 1, 0}, 0x3C, {0, 3, 2, 3}},
    {{0, 0, 1, 1, 1, 0, 1, 1}, 0x3C, {0, 2, 3, 2}},
    {{0, 1, 1, 1, 1, 1, 1, 1}, 0x3C, {0, 4, 4, 4}},
    {{1, 0, 0, 0, 1, 0, 1, 0}, 0x3E, {1, 0, 1, 1}},
    {{1, 1, 0, 0, 1, 0, 1, 0}, 0x3E, {2, 0, 1, 1}},
    {{1, 0, 0, 1, 1, 0, 1, 0}, 0x3E, {1, 0, 3, 1}},
    {{1, 0, 0, 0, 1, 1, 1, 0}, 0x3E, {1, 0, 2, 3}},
    {{1, 0, 0, 0, 1, 0, 1, 1}, 0x3E, {3, 0, 1, 2}},
    {{1, 1, 0, 1, 1, 0, 1, 0}, 0x3E, {2, 0, 3, 1}},
    {{1, 0, 0, 1, 1, 1, 1, 0}, 0x3E, {1, 0, 4, 3}},
    {{1, 0, 0, 0, 1, 1, 1, 1}, 0x3E, {3, 0, 2, 4}},
    {{1, 1, 0, 0, 1, 0, 1, 1}, 0x3E, {4, 0, 1, 2}},
    {{1, 1, 0, 1, 1, 1, 1, 0}, 0x3E, {2, 0, 4, 3}},
    {{1, 0, 0, 1, 1, 1, 1, 1}, 0x3E, {3, 0, 4, 4}},
    {{1, 1, 0, 0, 1, 1, 1, 1}, 0x3E, {4, 0, 2, 4}},
    {{1, 1, 0, 1, 1, 0, 1, 1}, 0x3E, {4, 0, 3, 2}},
    {{1, 1, 0, 0, 1, 1, 1, 0}, 0x3E, {2, 0, 2, 3}},
    {{1, 0, 0, 1, 1, 0, 1, 1}, 0x3E, {3, 0, 3, 2}},
    {{1, 1, 0, 1, 1, 1, 1, 1}, 0x3E, {4, 0, 4, 4}},
    {{1, 0, 1, 0, 0, 0, 1, 0}, 0x3D, {1, 1, 0, 1}},
    {{1, 1, 1, 0, 0, 0, 1, 0}, 0x3D, {2, 3, 0, 1}},
    {{1, 0, 1, 1, 0, 0, 1, 0}, 0x3D, {1, 2, 0, 1}},
    {{1, 0, 1, 0, 0, 1, 1, 0}, 0x3D, {1, 1, 0, 3}},
    {{1, 0, 1, 0, 0, 0, 1, 1}, 0x3D, {3, 1, 0, 2}},
    {{1, 1, 1, 1, 0, 0, 1, 0}, 0x3D, {2, 4, 0, 1}},
    {{1, 0, 1, 1, 0, 1, 1, 0}, 0x3D, {1, 2, 0, 3}},
    {{1, 0, 1, 0, 0, 1, 1, 1}, 0x3D, {3, 1, 0, 4}},
    {{1, 1, 1, 0, 0, 0, 1, 1}, 0x3D, {4, 3, 0, 2}},
    {{1, 1, 1, 1, 0, 1, 1, 0}, 0x3D, {2, 4, 0, 3}},
    {{1, 0, 1, 1, 0, 1, 1, 1}, 0x3D, {3, 2, 0, 4}},
    {{1, 1, 1, 0, 0, 1, 1, 1}, 0x3D, {4, 3, 0, 4}},
    {{1, 1, 1, 1, 0, 0, 1, 1}, 0x3D, {4, 4, 0, 2}},
    {{1, 1, 1, 0, 0, 1, 1, 0}, 0x3D, {2, 3, 0, 3}},
    {{1, 0, 1, 1, 0, 0, 1, 1}, 0x3D, {3, 2, 0, 2}},
    {{1, 1, 1, 1, 0, 1, 1, 1}, 0x3D, {4, 4, 0, 4}},
    {{1, 0, 1, 0, 1, 0, 1, 0}, 0x40, {1, 1, 1, 1}},
    {{1, 1, 1, 0, 1, 0, 1, 0}, 0x40, {2, 3, 1, 1}},
    {{1, 0, 1, 1, 1, 0, 1, 0}, 0x40, {1, 2, 3, 1}},
    {{1, 0, 1, 0, 1, 1, 1, 0}, 0x40, {1, 1, 2, 3}},
    {{1, 0, 1, 0, 1, 0, 1, 1}, 0x40, {3, 1, 1, 2}},
    {{1, 1, 1, 1, 1, 0, 1, 0}, 0x40, {2, 4, 3, 1}},
    {{1, 0, 1, 1, 1, 1, 1, 0}, 0x40, {1, 2, 4, 3}},
    {{1, 0, 1, 0, 1, 1, 1, 1}, 0x40, {3, 1, 2, 4}},
    {{1, 1, 1, 0, 1, 0, 1, 1}, 0x40, {4, 3, 1, 2}},
    {{1, 1, 1, 1, 1, 1, 1, 0}, 0x40, {2, 4, 4, 3}},
    {{1, 0, 1, 1, 1, 1, 1, 1}, 0x40, {3, 2, 4, 4}},
    {{1, 1, 1, 0, 1, 1, 1, 1}, 0x40, {4, 3, 2, 4}},
    {{1, 1, 1, 1, 1, 0, 1, 1}, 0x40, {4, 4, 3, 2}},
    {{1, 1, 1, 0, 1, 1, 1, 0}, 0x40, {2, 3, 2, 3}},
    {{1, 0, 1, 1, 1, 0, 1, 1}, 0x40, {3, 2, 3, 2}},
    {{1, 1, 1, 1, 1, 1, 1, 1}, 0x40, {4, 4, 4, 4}},
}};

// 3496:074A, extracted from the executable.
const std::array<RoadPattern, 53> kPipePatterns = {{
    {{2, 1, 1, 1, 2, 2, 2, 2}, 0x00, {0, 0, 0, 0}},
    {{2, 2, 2, 1, 1, 1, 2, 2}, 0x00, {0, 0, 0, 0}},
    {{2, 2, 2, 2, 2, 1, 1, 1}, 0x00, {0, 0, 0, 0}},
    {{1, 1, 2, 2, 2, 2, 2, 1}, 0x00, {0, 0, 0, 0}},
    {{1, 0, 0, 0, 0, 1, 1, 0}, 0x48, {1, 0, 0, 3}},
    {{1, 1, 0, 0, 0, 0, 1, 0}, 0x48, {2, 0, 0, 1}},
    {{0, 0, 0, 0, 1, 0, 1, 1}, 0x47, {0, 0, 1, 2}},
    {{0, 0, 0, 1, 1, 0, 1, 0}, 0x47, {0, 0, 3, 1}},
    {{0, 1, 1, 0, 1, 0, 0, 0}, 0x46, {0, 3, 1, 0}},
    {{0, 0, 1, 0, 1, 1, 0, 0}, 0x46, {0, 1, 2, 0}},
    {{1, 0, 1, 1, 0, 0, 0, 0}, 0x49, {1, 2, 0, 0}},
    {{1, 0, 1, 0, 0, 0, 0, 1}, 0x49, {3, 1, 0, 0}},
    {{0, 1, 1, 0, 0, 0, 1, 0}, 0x45, {0, 3, 0, 1}},
    {{0, 0, 1, 1, 0, 0, 1, 0}, 0x45, {0, 2, 0, 1}},
    {{0, 0, 1, 0, 0, 0, 1, 1}, 0x45, {0, 1, 0, 2}},
    {{0, 0, 1, 0, 0, 1, 1, 0}, 0x45, {0, 1, 0, 3}},
    {{1, 0, 0, 0, 1, 0, 0, 1}, 0x44, {3, 0, 1, 0}},
    {{1, 1, 0, 0, 1, 0, 0, 0}, 0x44, {2, 0, 1, 0}},
    {{1, 0, 0, 0, 1, 1, 0, 0}, 0x44, {1, 0, 2, 0}},
    {{1, 0, 0, 1, 1, 0, 0, 0}, 0x44, {1, 0, 3, 0}},
    {{0, 0, 1, 1, 0, 1, 1, 0}, 0x45, {0, 2, 0, 3}},
    {{0, 1, 1, 0, 0, 0, 1, 1}, 0x45, {0, 3, 0, 2}},
    {{1, 0, 0, 0, 1, 1, 0, 1}, 0x44, {3, 0, 2, 0}},
    {{1, 1, 0, 1, 1, 0, 0, 0}, 0x44, {2, 0, 3, 0}},
    {{1, 0, 1, 1, 0, 2, 0, 1}, 0x49, {3, 2, 0, 0}},
    {{0, 1, 1, 0, 1, 1, 0, 2}, 0x46, {0, 3, 2, 0}},
    {{0, 2, 0, 1, 1, 0, 1, 1}, 0x47, {0, 0, 3, 2}},
    {{1, 1, 0, 2, 0, 1, 1, 0}, 0x48, {2, 0, 0, 3}},
    {{0, 2, 0, 2, 0, 2, 0, 2}, 0x45, {0, 0, 0, 0}},
    {{1, 0, 0, 0, 1, 0, 0, 0}, 0x44, {1, 0, 1, 0}},
    {{0, 0, 1, 0, 0, 0, 1, 0}, 0x45, {0, 1, 0, 1}},
    {{1, 0, 0, 2, 0, 2, 0, 0}, 0x44, {1, 0, 0, 0}},
    {{0, 0, 1, 0, 0, 2, 0, 2}, 0x45, {0, 1, 0, 0}},
    {{0, 2, 0, 0, 1, 0, 0, 2}, 0x44, {0, 0, 1, 0}},
    {{0, 2, 0, 2, 0, 0, 1, 0}, 0x45, {0, 0, 0, 1}},
    {{1, 1, 0, 2, 0, 2, 0, 2}, 0x44, {2, 0, 0, 0}},
    {{1, 2, 0, 2, 0, 2, 0, 1}, 0x44, {3, 0, 0, 0}},
    {{0, 2, 1, 1, 0, 2, 0, 2}, 0x45, {0, 2, 0, 0}},
    {{0, 1, 1, 2, 0, 2, 0, 2}, 0x45, {0, 3, 0, 0}},
    {{0, 2, 0, 2, 1, 1, 0, 2}, 0x44, {0, 0, 2, 0}},
    {{0, 2, 0, 1, 1, 2, 0, 2}, 0x44, {0, 0, 3, 0}},
    {{0, 2, 0, 2, 0, 2, 1, 1}, 0x45, {0, 0, 0, 2}},
    {{0, 2, 0, 2, 0, 1, 1, 2}, 0x45, {0, 0, 0, 3}},
    {{1, 2, 1, 2, 0, 2, 0, 2}, 0x49, {1, 1, 0, 0}},
    {{0, 2, 1, 2, 1, 2, 0, 2}, 0x46, {0, 1, 1, 0}},
    {{0, 2, 0, 2, 1, 2, 1, 2}, 0x47, {0, 0, 1, 1}},
    {{1, 2, 0, 2, 0, 2, 1, 2}, 0x48, {1, 0, 0, 1}},
    {{1, 1, 0, 0, 1, 1, 0, 0}, 0x44, {2, 0, 2, 0}},
    {{1, 0, 0, 1, 1, 0, 0, 1}, 0x44, {3, 0, 3, 0}},
    {{0, 0, 1, 1, 0, 0, 1, 1}, 0x45, {0, 2, 0, 2}},
    {{0, 1, 1, 0, 0, 1, 1, 0}, 0x45, {0, 3, 0, 3}},
    {{1, 2, 0, 2, 1, 2, 0, 2}, 0x44, {1, 0, 1, 0}},
    {{0, 2, 1, 2, 0, 2, 1, 2}, 0x45, {0, 1, 0, 1}},
}};

namespace {

// (drow, dcol), clockwise from north: the snapshot's order (0334:4161).
constexpr std::array<std::array<int, 2>, 8> kNeighbourOffsets = {{
    {-1, 0}, {-1, 1}, {0, 1}, {1, 1}, {1, 0}, {1, -1}, {0, -1}, {-1, -1},
}};

bool in_grid(int x, int y) { return x >= 0 && x < model::kCityW && y >= 0 && y < model::kCityH; }

bool one_of(uint8_t t, std::initializer_list<uint8_t> set) {
    for (uint8_t v : set)
        if (t == v) return true;
    return false;
}

// 0334:4161 with argument 0.
void snapshot_neighbours(const model::CityMap& city, DragState& drag, int x, int y) {
    for (size_t i = 0; i < kNeighbourOffsets.size(); ++i) {
        const int ny = y + kNeighbourOffsets[i][0], nx = x + kNeighbourOffsets[i][1];
        if (!in_grid(nx, ny)) {
            drag.neighbours[i] = 0;
        } else if (city.tile[ny][nx] != 0) {
            drag.neighbours[i] = city.tile[ny][nx];
        }
    }
}

using Flags = std::array<uint8_t, 8>;

// 0x17C20: flags every neighbour in [lo, hi]; returns how many matched.
int mark(const DragState& drag, Flags& flags, int lo, int hi) {
    int n = 0;
    for (size_t i = 0; i < flags.size(); ++i) {
        if (drag.neighbours[i] >= lo && drag.neighbours[i] <= hi) {
            flags[i] = 1;
            ++n;
        }
    }
    return n;
}

// 0x17C6C: as mark, but only the four orthogonal neighbours (north, east, south, west).
int mark_orthogonal(const DragState& drag, Flags& flags, int lo, int hi) {
    int n = 0;
    for (size_t i = 0; i < flags.size(); i += 2) {
        if (drag.neighbours[i] >= lo && drag.neighbours[i] <= hi) {
            flags[i] = 1;
            ++n;
        }
    }
    return n;
}

// 0x17CB9 (roads, walls) and 0x17DB5 (pipes): the first pattern that fits; 0 (modes untouched) if none does.
template <size_t N>
uint8_t match_pattern(DragState& drag, const Flags& flags, const std::array<RoadPattern, N>& table) {
    for (const RoadPattern& p : table) {
        bool fits = true;
        for (size_t j = 0; j < flags.size() && fits; ++j) fits = p.neighbours[j] == 2 || p.neighbours[j] == flags[j];
        if (!fits) continue;
        for (size_t k = 0; k < 4; ++k) drag.modes[k] = p.modes[k];
        return p.tile;
    }
    return 0;
}

uint8_t match_pattern(DragState& drag, const Flags& flags) { return match_pattern(drag, flags, kRoadPatterns); }

// How one orthogonal neighbour is re-tiled for modes 1-4. Mode 1 writes
// `straight` unless the neighbour is `straight_unless` (walls only); modes
// 2-4 write `keep` if the neighbour is already one of `keep_if`, else `other`.
struct Retile {
    std::initializer_list<uint8_t> keep_if;
    uint8_t keep;
    uint8_t other;
};
struct NeighbourRule {
    int drow, dcol;
    std::initializer_list<uint8_t> skip;  // neighbour tiles never re-tiled
    uint8_t straight;
    int straight_unless;  // -1 for none
    Retile mode2, mode3, mode4;
};

// 0x17EC5, 0x1834D, 0x1879C, 0x18C27.
const NeighbourRule kRoadRules[4] = {
    {-1, 0, {0x42, 0x94, 0x95, 0x86, 0x5E}, 0x36, -1, {{0x3B, 0x3F}, 0x3F, 0x38}, {{0x3A, 0x3E}, 0x3E, 0x39}, {{0x3D, 0x40, 0x41}, 0x40, 0x3C}},
    {0, 1, {0x43, 0x94, 0x95, 0x82}, 0x37, -1, {{0x38, 0x3C}, 0x3C, 0x39}, {{0x3B, 0x3D}, 0x3D, 0x3A}, {{0x3F, 0x40, 0x41}, 0x40, 0x3E}},
    {1, 0, {0x42, 0x94, 0x95, 0x86, 0x5E}, 0x36, -1, {{0x39, 0x3E}, 0x3E, 0x3A}, {{0x38, 0x3F}, 0x3F, 0x3B}, {{0x3C, 0x40, 0x41}, 0x40, 0x3D}},
    {0, -1, {0x43, 0x94, 0x95, 0x82}, 0x37, -1, {{0x3A, 0x3D}, 0x3D, 0x3B}, {{0x39, 0x3C}, 0x3C, 0x38}, {{0x3E, 0x40, 0x41}, 0x40, 0x3F}},
};

// 0x1C12E, 0x1C622, 0x1CB19, 0x1D010.
const NeighbourRule kWallRules[4] = {
    {-1, 0, {0xA1, 0x95, 0x9A, 0x9B}, 0x93, 0x9F, {{0x99, 0xB6, 0x9D}, 0xB6, 0x96}, {{0x98, 0xB5, 0x9C}, 0xB5, 0x97}, {{0xB4, 0xB7, 0x41}, 0xB7, 0xB3}},
    {0, 1, {0xA0, 0x94, 0x9B, 0x9C}, 0x92, 0x9E, {{0x96, 0xB3, 0x9A}, 0xB3, 0x97}, {{0x99, 0xB4, 0x9D}, 0xB4, 0x98}, {{0xB6, 0xB7, 0x41}, 0xB7, 0xB5}},
    {1, 0, {0xA1, 0x95, 0x9C, 0x9D}, 0x93, 0x9F, {{0x97, 0xB5, 0x9B}, 0xB5, 0x98}, {{0x96, 0xB6, 0x9A}, 0xB6, 0x99}, {{0xB3, 0xB7, 0x41}, 0xB7, 0xB4}},
    {0, -1, {0xA0, 0x94, 0x9A, 0x9D}, 0x92, 0x9E, {{0x98, 0xB4, 0x9C}, 0xB4, 0x99}, {{0x97, 0xB3, 0x9B}, 0xB3, 0x96}, {{0xB5, 0xB7, 0x41}, 0xB7, 0xB6}},
};

void retile_neighbours(model::CityMap& city, const DragState& drag, int x, int y, const NeighbourRule rules[4]) {
    for (int k = 0; k < 4; ++k) {
        const NeighbourRule& r = rules[k];
        const int nx = x + r.dcol, ny = y + r.drow;
        if (!in_grid(nx, ny)) continue;
        uint8_t& t = city.tile[ny][nx];
        if (one_of(t, r.skip)) continue;
        const Retile* retile = nullptr;
        switch (drag.modes[static_cast<size_t>(k)]) {
            case 1:
                if (t != r.straight_unless) t = r.straight;
                continue;
            case 2: retile = &r.mode2; break;
            case 3: retile = &r.mode3; break;
            case 4: retile = &r.mode4; break;
            default: continue;
        }
        t = one_of(t, retile->keep_if) ? retile->keep : retile->other;
    }
}

// A crossing converts the cell only if no neighbour already holds `result`.
bool cross(model::CityMap& city, const DragState& drag, Flags& flags, int x, int y, uint8_t result) {
    if (mark(drag, flags, result, result) != 0) return false;
    city.tile[y][x] = result;
    return true;
}

uint8_t wall_form(uint8_t road_tile) {
    switch (road_tile) {
        case 0x36: return 0x93;
        case 0x37: return 0x92;
        case 0x38: return 0x96;
        case 0x39: return 0x97;
        case 0x3A: return 0x98;
        case 0x3B: return 0x99;
        case 0x3C: return 0xB3;
        case 0x3D: return 0xB4;
        case 0x3E: return 0xB5;
        case 0x3F: return 0xB6;
        case 0x40: return 0xB7;
        default: return road_tile;
    }
}

// The tile at (x, y), or 0 off the grid (the engine reads whatever lies beyond the map; no piece is ever there).
uint8_t tile_at(const model::CityMap& city, int x, int y) { return in_grid(x, y) ? city.tile[y][x] : 0; }

// 0x1EA26: the pattern's modes against the pieces already beside the cell -- a corner that has no opening towards
// the new piece refuses it.
bool pipe_neighbours_connect(const model::CityMap& city, const DragState& drag, int x, int y) {
    if (drag.modes[0] > 0 && one_of(tile_at(city, x, y - 1), {0x48, 0x49})) return false;
    if (drag.modes[1] > 0 && one_of(tile_at(city, x + 1, y), {0x46, 0x49})) return false;
    if (drag.modes[2] > 0 && one_of(tile_at(city, x, y + 1), {0x46, 0x47})) return false;
    if (drag.modes[3] > 0 && one_of(tile_at(city, x - 1, y), {0x47, 0x48})) return false;
    return true;
}

// 0x1EC13, 0x1EE5B, 0x1F06A, 0x1F2B5: each orthogonal neighbour, by its mode (1 straight, 2 and 3 the corners; 4
// does nothing for pipes). Pieces that are already pipe through (the crossings), a reservoir, and anything above 0xB8
// are left alone.
void retile_pipe_neighbours(model::CityMap& city, const DragState& drag, int x, int y) {
    struct Side {
        int dx, dy;
        std::initializer_list<uint8_t> skip;
        uint8_t straight, corner2, corner3;
    };
    static const Side sides[4] = {
        {0, -1, {0x43, 0xA0, 0x8E, 0x72, 0xA4}, 0x44, 0x46, 0x47},
        {1, 0, {0x42, 0xA1, 0x8A, 0xA4}, 0x45, 0x47, 0x48},
        {0, 1, {0x43, 0xA0, 0x8E, 0x72, 0xA4}, 0x44, 0x48, 0x49},
        {-1, 0, {0x42, 0xA1, 0x8A, 0xA4}, 0x45, 0x49, 0x46},
    };
    for (size_t k = 0; k < 4; ++k) {
        const Side& s = sides[k];
        const int nx = x + s.dx, ny = y + s.dy;
        if (!in_grid(nx, ny)) continue;
        uint8_t& t = city.tile[ny][nx];
        if (one_of(t, s.skip) || t > 0xB8) continue;
        switch (drag.modes[k]) {
            case 1: t = s.straight; break;
            case 2: t = s.corner2; break;
            case 3: t = s.corner3; break;
            default: break;
        }
    }
}

}  // namespace

bool place_pipe(model::CityMap& city, DragState& drag, int x, int y) {
    if (!in_grid(x, y)) return false;
    uint8_t& t = city.tile[y][x];
    snapshot_neighbours(city, drag, x, y);
    Flags flags{};
    if (t == 0) return false;

    // A reservoir on water: refused beside another reservoir (orthogonally).
    const auto reservoir = [&]() {
        if (mark_orthogonal(drag, flags, 0xA4, 0xA4) != 0) return false;
        const uint8_t under = t;
        t = 0xA4;
        city.operational_state[y][x] = under;  // 7BB4 keeps the tile the reservoir stands on
        return true;
    };
    // Water a pipe can cross: a pipe beside it makes a pipe across (unless a neighbour already holds that piece),
    // otherwise it is a place for a reservoir.
    const auto water = [&](uint8_t crossing) {
        if (mark_orthogonal(drag, flags, 0x44, 0x45) == 0) return reservoir();
        if (mark(drag, flags, crossing, crossing) != 0) return false;
        t = crossing;
        return true;
    };
    // A pipe under a road or through a wall gate, unless a neighbour already holds the piece.
    const auto through = [&](uint8_t piece) {
        if (mark(drag, flags, piece, piece) != 0) return false;
        t = piece;
        return true;
    };

    if (t < 0x1D) {
        if (mark_orthogonal(drag, flags, 0x44, 0x45) != 0) return false;
        return reservoir();
    }
    if (t <= 0x35 || (t >= 0x44 && t <= 0x49)) {
        mark(drag, flags, 0x42, 0x49);
        mark(drag, flags, 0x8A, 0x91);
        mark(drag, flags, 0x72, 0x75);
        mark(drag, flags, 0xA0, 0xA1);
        mark(drag, flags, 0xA4, 0xA6);
        mark(drag, flags, 0xB9, 0xBD);
        const uint8_t tile = match_pattern(drag, flags, kPipePatterns);
        if (tile == 0) return false;
        const bool over_pipe = t >= 0x44 && t <= 0x49;  // laid over a pipe the engine flags it failed: no charge
        // 0x1E8B9: a corner may not face the opposite corner on the diagonal, nor a piece that cannot connect.
        if ((tile == 0x46 && tile_at(city, x + 1, y + 1) == 0x48) || (tile == 0x47 && tile_at(city, x - 1, y + 1) == 0x49) ||
            (tile == 0x48 && tile_at(city, x - 1, y - 1) == 0x46) || (tile == 0x49 && tile_at(city, x + 1, y - 1) == 0x47) ||
            !pipe_neighbours_connect(city, drag, x, y))
            return false;
        t = tile;
        retile_pipe_neighbours(city, drag, x, y);
        return !over_pipe;
    }
    switch (t) {
        case 0x36: return through(0x42);
        case 0x37: return through(0x43);
        case 0x93: return through(0xA1);
        case 0x92: return through(0xA0);
        case 0x62:
        case 0x66:
        case 0x6A:
        case 0x6E:
            if (mark_orthogonal(drag, flags, 0x44, 0x45) != 0) return false;
            return reservoir();
        case 0x4A:
        case 0x4E:
        case 0x52: return water(0x8A);
        case 0x56: return water(0x72);
        case 0x5A: return water(0x8E);
        default: return false;
    }
}

bool place_road(model::CityMap& city, DragState& drag, int x, int y) {
    if (!in_grid(x, y)) return false;
    uint8_t& t = city.tile[y][x];
    if (t < 0x1D) return false;
    snapshot_neighbours(city, drag, x, y);
    Flags flags{};
    auto mark_connectable = [&] {
        mark(drag, flags, 0x36, 0x43);
        mark(drag, flags, 0x82, 0x89);
        mark(drag, flags, 0x5E, 0x61);
        mark(drag, flags, 0x94, 0x95);
    };
    if (t <= 0x41) {
        mark_connectable();
        const uint8_t tile = match_pattern(drag, flags);
        if (tile == 0) return false;
        t = tile;
        city.operational_state[y][x] = 0;
        retile_neighbours(city, drag, x, y, kRoadRules);
        return true;
    }
    switch (t) {
        case 0x4A:
        case 0x4E:
        case 0x52:
            if (mark(drag, flags, 0x82, 0x89) != 0) return false;
            t = 0x82;
            return true;
        case 0x56: return cross(city, drag, flags, x, y, 0x5E);
        case 0x5A: return cross(city, drag, flags, x, y, 0x86);
        case 0x45: return cross(city, drag, flags, x, y, 0x42);
        case 0x44: return cross(city, drag, flags, x, y, 0x43);
        case 0x92:
        case 0x93:
            mark_connectable();
            match_pattern(drag, flags);  // for its modes; the gate tile is fixed
            t = t == 0x93 ? 0x95 : 0x94;
            retile_neighbours(city, drag, x, y, kRoadRules);
            return true;
        default: return false;
    }
}

bool place_wall(model::CityMap& city, DragState& drag, int x, int y) {
    if (!in_grid(x, y)) return false;
    uint8_t& t = city.tile[y][x];
    if (t < 0x1D) return false;
    snapshot_neighbours(city, drag, x, y);
    Flags flags{};
    auto mark_connectable = [&] {
        mark(drag, flags, 0x92, 0xA3);
        mark(drag, flags, 0xB3, 0xB7);
    };
    const bool wall_ground = t <= 0x35 || (t >= 0x92 && t <= 0x93) || (t >= 0x96 && t <= 0x9F) ||
                             (t >= 0xA2 && t <= 0xA3) || (t >= 0xB3 && t <= 0xB7);
    if (wall_ground) {
        mark_connectable();
        const uint8_t tile = wall_form(match_pattern(drag, flags));
        if (tile == 0) return false;
        t = tile;
        city.operational_state[y][x] = 0;
        retile_neighbours(city, drag, x, y, kWallRules);
        return true;
    }
    switch (t) {
        case 0x36:
        case 0x37:
            mark_connectable();
            match_pattern(drag, flags);
            t = t == 0x37 ? 0x95 : 0x94;
            retile_neighbours(city, drag, x, y, kWallRules);
            return true;
        case 0x45: return cross(city, drag, flags, x, y, 0xA1);
        case 0x44: return cross(city, drag, flags, x, y, 0xA0);
        default: return false;
    }
}

bool place_plaza(model::CityMap& city, int x, int y) {
    if (!in_grid(x, y)) return false;
    const uint8_t t = city.tile[y][x];
    uint8_t& flags = city.operational_state[y][x];
    if (t < 0x36 || t > 0x43 || (flags & 0x10)) return false;
    flags |= 0x10;
    return true;
}

uint8_t tower_form(uint8_t wall_tile) {
    switch (wall_tile) {
        case 0x92: return 0x9E;
        case 0x93: return 0x9F;
        case 0x96: return 0x9A;
        case 0x97: return 0x9B;
        case 0x98: return 0x9C;
        case 0x99: return 0x9D;
        default: return 0;
    }
}

bool place_tower(model::CityMap& city, int x, int y) {
    if (!in_grid(x, y)) return false;
    uint8_t& t = city.tile[y][x];
    const uint8_t tower = tower_form(t);
    if (tower == 0) return false;
    t = tower;
    return true;
}

namespace {

// The head of 0x124F8 / 0x126BA: one cell in `direction`, clamped at 0.
void step_toward(int direction, int* x, int* y) {
    const int d = direction;
    if (d == 0 || d == 1 || d == 7) --*y;
    if (d == 4 || d == 3 || d == 5) ++*y;
    if (d == 6 || d == 5 || d == 7) --*x;
    if (d == 2 || d == 1 || d == 3) ++*x;
    if (*x < 0) *x = 0;
    if (*y < 0) *y = 0;
}

// The body of 0x124F8 (base 0xA7, rubble) and 0x126BA (base 0xA8, fire):
// walk to the anchor, then turn the footprint into base + 3 * (random & 3),
// one generator draw per cell.
void wreck_cells(model::CityMap& city, month::Random& random, int x, int y, int base) {
    while (x > 0 && (city.operational_state[y][x] & 0x03)) --x;
    while (y > 0 && (city.operational_state[y][x] & 0x0C)) --y;
    const int index = city.tile[y][x] - 0xC8;
    if (index < 0 || index >= static_cast<int>(kBuildingMetrics.size())) return;
    const int w = kBuildingMetrics[static_cast<size_t>(index)].width >> 4;
    const int h = kBuildingMetrics[static_cast<size_t>(index)].height >> 4;
    for (int dy = 0; dy < h; ++dy) {
        for (int dx = 0; dx < w; ++dx) {
            random.advance();
            if (!in_grid(x + dx, y + dy)) continue;
            city.tile[y + dy][x + dx] = static_cast<uint8_t>(base + 3 * (random.walk & 3));
            city.operational_state[y + dy][x + dx] = 0;
        }
    }
}

}  // namespace

bool clear_area(model::CityMap& city, month::Random& random, int x, int y) {
    if (!in_grid(x, y)) return false;
    uint8_t& t = city.tile[y][x];
    uint8_t& flags = city.operational_state[y][x];
    // 0x12B79: a burning cell (0xA8-0xA9, 0xAB-0xAC, 0xAE-0xAF, 0xB1-0xB2)
    // plays PUTOUT.VOC first.
    if ((t >= 0xA8 && t <= 0xA9) || (t >= 0xAB && t <= 0xAC) || (t >= 0xAE && t <= 0xAF) || (t >= 0xB1 && t <= 0xB2))
        sounds::request(sounds::kPutOut);
    if (t == 0x82 || t == 0x8A) {
        t = 0x4A;
    } else if (t == 0x5E || t == 0x72) {
        t = 0x56;
    } else if (t == 0x86 || t == 0x8E) {
        t = 0x5A;
    } else if (t >= 0x27 && t <= 0x49) {
        t = 0x1D;
        flags = 0;
    } else if (t == 0xA4) {
        t = flags;
        flags = 0;
    } else if (t >= 0x92 && t <= 0xC9) {
        t = 0x1D;
    } else if (t >= 0xCA) {
        sounds::request(sounds::kDemolish);  // 0x124F8
        wreck_cells(city, random, x, y, 0xA7);
    } else {
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Forum, Workshop, and record removal -- see the header.

namespace {

constexpr uint16_t kForumCount = 0x6CA0;
constexpr uint16_t kWorkshopCount = 0x6C9E;
constexpr uint16_t kBarracksCount = 0x6C9C;

std::vector<uint8_t>& sized(std::vector<uint8_t>& table, size_t size) {
    if (table.size() < size) table.resize(size, 0);
    return table;
}

int word_at(const std::vector<uint8_t>& t, size_t o) { return static_cast<int16_t>(t[o] | (t[o + 1] << 8)); }

void set_word_at(std::vector<uint8_t>& t, size_t o, int v) {
    t[o] = static_cast<uint8_t>(v & 0xFF);
    t[o + 1] = static_cast<uint8_t>((v >> 8) & 0xFF);
}

// 0x1232E for a square footprint with a given seed.
bool write_square(model::CityMap& city, uint8_t seed, int size, int x, int y) {
    if (!footprint_ok(city, x, y, size, size)) return false;
    for (int dy = 0; dy < size; ++dy) {
        for (int dx = 0; dx < size; ++dx) {
            city.tile[y + dy][x + dx] = seed;
            city.operational_state[y + dy][x + dx] = static_cast<uint8_t>(4 * dy + dx);
        }
    }
    return true;
}

// 0x1287C
void remove_forum(model::CityState& state, int x, int y) {
    model::set_global_word(state, kForumCount, model::global_word(state, kForumCount) - 1);
    auto& t = sized(state.table_480, 480);
    for (size_t r = 0; r < 480; r += 16) {
        if (word_at(t, r + 8) == 0 || word_at(t, r) != x || word_at(t, r + 2) != y) continue;
        std::fill(t.begin() + static_cast<std::ptrdiff_t>(r), t.begin() + static_cast<std::ptrdiff_t>(r + 16), uint8_t{0});
        service::apply_flags_clear_mode(state.city, x, y, 10, 0x02);
        service::apply_flags_clear_mode(state.city, x, y, 10, 0x10);
        return;
    }
}

// 0x12963
void remove_workshop(model::CityState& state, int x, int y) {
    model::set_global_word(state, kWorkshopCount, model::global_word(state, kWorkshopCount) - 1);
    auto& t = sized(state.table_720, 720);
    for (size_t r = 0; r < 720; r += 24) {
        if (word_at(t, r + 8) == 0 || word_at(t, r) != x || word_at(t, r + 2) != y) continue;
        const int goods = word_at(t, r + 4);
        auto& per_goods = sized(state.table_8, 8);
        if (goods >= 0 && goods < 8) --per_goods[static_cast<size_t>(goods)];
        std::fill(t.begin() + static_cast<std::ptrdiff_t>(r), t.begin() + static_cast<std::ptrdiff_t>(r + 24), uint8_t{0});
        return;
    }
}

// 0x12A94
void remove_barracks(model::CityState& state, int x, int y) {
    model::set_global_word(state, kBarracksCount, model::global_word(state, kBarracksCount) - 1);
    auto& t = sized(state.table_120, 120);
    for (size_t r = 0; r < 120; r += 12) {
        if (word_at(t, r + 6) == 0 || word_at(t, r) != x || word_at(t, r + 2) != y) continue;
        std::fill(t.begin() + static_cast<std::ptrdiff_t>(r), t.begin() + static_cast<std::ptrdiff_t>(r + 12), uint8_t{0});
        return;
    }
}

}  // namespace

bool place_forum(model::CityState& state, int grade, int x, int y) {
    if (grade < 0 || grade > 7) return false;
    const int count = model::global_word(state, kForumCount);
    if (count >= 30) return false;
    const int size = grade <= 2 ? 2 : grade <= 6 ? 3 : 4;
    if (!write_square(state.city, static_cast<uint8_t>(0xE0 + grade), size, x, y)) return false;
    auto& t = sized(state.table_480, 480);
    for (size_t r = 0; r < 480; r += 16) {
        if (word_at(t, r + 8) != 0) continue;
        model::set_global_word(state, kForumCount, count + 1);
        set_word_at(t, r + 8, 1);
        set_word_at(t, r + 6, 0);
        set_word_at(t, r, x);
        set_word_at(t, r + 2, y);
        set_word_at(t, r + 4, grade);
        break;
    }
    return true;
}

bool place_workshop(model::CityState& state, int goods, int x, int y) {
    if (goods < 0 || goods > 7) return false;
    const int count = model::global_word(state, kWorkshopCount);
    if (count >= 30) return false;
    if (!write_square(state.city, static_cast<uint8_t>(0xF5 + (goods >> 2)), 3, x, y)) return false;
    auto& t = sized(state.table_720, 720);
    for (size_t r = 0; r < 720; r += 24) {
        if (word_at(t, r + 8) != 0) continue;
        model::set_global_word(state, kWorkshopCount, count + 1);
        set_word_at(t, r + 8, 1);
        set_word_at(t, r + 6, 0);
        set_word_at(t, r + 0x10, 0);
        set_word_at(t, r, x);
        set_word_at(t, r + 2, y);
        set_word_at(t, r + 4, goods);
        ++sized(state.table_8, 8)[static_cast<size_t>(goods)];
        break;
    }
    return true;
}

// 0x15185. The tenth barracks is the last: the caller posts the refusal's
// message, as it does for the forum's and the workshop's.
bool place_barracks(model::CityState& state, int x, int y) {
    const int count = model::global_word(state, kBarracksCount);
    if (count >= 10) return false;
    if (!write_square(state.city, 0xEF, 3, x, y)) return false;
    auto& t = sized(state.table_120, 120);
    for (size_t r = 0; r < 120; r += 12) {
        if (word_at(t, r + 6) != 0) continue;
        model::set_global_word(state, kBarracksCount, count + 1);
        set_word_at(t, r + 6, 1);
        set_word_at(t, r + 4, 0);
        set_word_at(t, r, x);
        set_word_at(t, r + 2, y);
        break;
    }
    return true;
}

int repair_barracks_records(model::CityState& state) {
    auto& t = sized(state.table_120, 120);
    const model::CityMap& city = state.city;
    auto anchored = [&](int x, int y) {
        return x >= 0 && y >= 0 && x < model::kCityW && y < model::kCityH && city.tile[y][x] == 0xEF &&
               city.operational_state[y][x] == 0;
    };
    int changed = 0, records = 0;
    for (size_t r = 0; r < 120; r += 12) {
        if (word_at(t, r + 6) == 0) continue;
        if (anchored(word_at(t, r), word_at(t, r + 2))) {
            ++records;
        } else {
            std::fill(t.begin() + static_cast<std::ptrdiff_t>(r), t.begin() + static_cast<std::ptrdiff_t>(r + 12), uint8_t{0});
            ++changed;
        }
    }
    for (int y = 0; y < model::kCityH && records < 10; ++y) {
        for (int x = 0; x < model::kCityW && records < 10; ++x) {
            if (!anchored(x, y)) continue;
            bool known = false;
            size_t free_slot = 120;
            for (size_t r = 0; r < 120; r += 12) {
                if (word_at(t, r + 6) == 0) {
                    if (free_slot == 120) free_slot = r;
                } else if (word_at(t, r) == x && word_at(t, r + 2) == y) {
                    known = true;
                }
            }
            if (known || free_slot == 120) continue;
            set_word_at(t, free_slot + 6, 1);
            set_word_at(t, free_slot + 4, 0);
            set_word_at(t, free_slot, x);
            set_word_at(t, free_slot + 2, y);
            ++records;
            ++changed;
        }
    }
    if (model::global_word(state, kBarracksCount) != records) {
        model::set_global_word(state, kBarracksCount, records);
        if (changed == 0) changed = 1;
    }
    return changed;
}

namespace {

// 0x124F8's per-kind cleanup: find the anchor, then remove its record.
void remove_record(model::CityState& state, int x, int y) {
    const model::CityMap& city = state.city;
    int ax = x, ay = y;
    while (ax > 0 && (city.operational_state[ay][ax] & 0x03)) --ax;
    while (ay > 0 && (city.operational_state[ay][ax] & 0x0C)) --ay;
    const uint8_t t = city.tile[ay][ax];
    if (t >= 0xE0 && t <= 0xE7) {
        remove_forum(state, ax, ay);
    } else if (t == 0xF5 || t == 0xF6) {
        remove_workshop(state, ax, ay);
    } else if (t == 0xEF) {
        remove_barracks(state, ax, ay);
    }
}

}  // namespace

bool clear_area(model::CityState& state, month::Random& random, int x, int y) {
    if (!in_grid(x, y)) return false;
    if (state.city.tile[y][x] >= 0xCA) remove_record(state, x, y);
    return clear_area(state.city, random, x, y);
}

// 0x124F8 and 0x126BA end with their sound (effects 2 and 3), whatever they
// wrecked; the in_grid checks below are Gaius's.
void demolish(model::CityState& state, month::Random& random, int x, int y, int direction) {
    sounds::request(sounds::kDemolish);
    step_toward(direction, &x, &y);
    if (!in_grid(x, y)) return;
    remove_record(state, x, y);
    wreck_cells(state.city, random, x, y, 0xA7);
}

void demolish(model::CityMap& city, month::Random& random, int x, int y, int direction) {
    sounds::request(sounds::kDemolish);
    step_toward(direction, &x, &y);
    if (in_grid(x, y)) wreck_cells(city, random, x, y, 0xA7);
}

void burn(model::CityState& state, month::Random& random, int x, int y, int direction) {
    sounds::request(sounds::kFire);
    step_toward(direction, &x, &y);
    if (!in_grid(x, y)) return;
    remove_record(state, x, y);
    wreck_cells(state.city, random, x, y, 0xA8);
}

void burn(model::CityMap& city, month::Random& random, int x, int y, int direction) {
    sounds::request(sounds::kFire);
    step_toward(direction, &x, &y);
    if (in_grid(x, y)) wreck_cells(city, random, x, y, 0xA8);
}

}  // namespace gaius::systems::construction
