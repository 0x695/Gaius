// SPDX-License-Identifier: GPL-3.0-or-later
// Gaius — apps/viewer/guidance.hpp
//
// What Gaius tells the player that the original leaves unsaid: why a command was refused, that the Imperial Highway
// or a town is linked (or no longer is), that an army cut a road or looted a town and where, and that the taxes and
// the conscription breed unrest. Each was missed by players of the recorded sessions (2026-12-13). Nothing here
// changes the simulation: it reads the city and the province, and the viewer shows the words. No SDL (test_guidance).
//
// The texts are English here and go through ui::tr by the caller (scripts/extract_strings.py, FUNCTIONS). One line of
// the map holds 38 characters of the game's font.

#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <queue>
#include <string>
#include <utility>
#include <vector>

#include "model/city_state.hpp"
#include "systems/actors.hpp"
#include "systems/administration.hpp"
#include "systems/construction.hpp"
#include "systems/economy.hpp"
#include "systems/month.hpp"
#include "systems/province.hpp"
#include "ui/strings.hpp"

namespace gaius::viewer {

// The province command ids the notes ask about (the executable's, as in main.cpp's kProvinceCommands).
inline constexpr int kProvinceClear = 35, kProvinceRoad = 36, kProvinceWall = 37, kProvinceTower = 41,
                     kProvinceHighway = 42, kProvinceFort = 29;

// The footprint of a command in cells; one cell for the drag-built ones.
inline std::pair<int, int> command_footprint(systems::construction::CommandId tool, int forum_grade) {
    namespace construction = systems::construction;
    if (tool == construction::CommandId::Forum) {
        const auto& m = construction::kBuildingMetrics[static_cast<size_t>(0xE0 - 0xC8 + std::clamp(forum_grade, 0, 7))];
        return {m.width / 16, m.height / 16};
    }
    const construction::PlacementSpec spec = construction::placement_spec(tool);
    return {std::max(1, spec.width), std::max(1, spec.height)};
}

inline bool city_water_tile(uint8_t t) {
    return t < 0x1D || (t >= 0x4A && t <= 0x5D) || (t >= 0x62 && t <= 0x71);
}
// Rubble and burning cells, which wreck_cells leaves.
inline bool city_rubble_tile(uint8_t t) { return t >= 0xA7 && t <= 0xB2; }

// Why a refused city command was refused, read off the cells it would have covered; nullptr when there is nothing
// worth saying (clearing open ground, laying pipe over pipe). Asked after the refusal, when nothing has changed.
inline const char* city_refusal(const model::CityMap& city, systems::construction::CommandId tool, int forum_grade, int x,
                                int y) {
    using C = systems::construction::CommandId;
    const auto inside = [](int cx, int cy) { return cx >= 0 && cy >= 0 && cx < model::kCityW && cy < model::kCityH; };
    if (!inside(x, y)) return nullptr;
    const uint8_t here = city.tile[y][x];
    if (tool == C::ClearArea) return nullptr;
    if (tool == C::Tower) return "A Tower goes on a straight wall";
    if (tool == C::Plaza) return "A Plaza goes on a road";
    if (tool == C::ReservoirPipe) {
        if (here >= 0x42 && here <= 0x49) return nullptr;
        if (city_water_tile(here)) return "No Reservoir beside another or a pipe";
    }
    // Housing painted over the plots already there says nothing.
    if (tool == C::Housing && here >= 0xC8 && here <= 0xD7) return nullptr;
    const auto [w, h] = command_footprint(tool, forum_grade);
    bool water = false, rubble = false, taken = false;
    for (int dy = 0; dy < h; ++dy) {
        for (int dx = 0; dx < w; ++dx) {
            if (!inside(x + dx, y + dy)) return "Too close to the edge of the map";
            const uint8_t t = city.tile[y + dy][x + dx];
            if (systems::construction::is_buildable_terrain(t)) continue;
            if (city_rubble_tile(t)) rubble = true;
            else if (city_water_tile(t)) water = true;
            else taken = true;
        }
    }
    if (rubble) return "Clear the rubble first";
    if (taken) return "Something is in the way";
    if (water) return "Water is in the way";
    return "It cannot be built there";
}

// The cells of a building's footprint at (x, y) that stop it being placed there: ground outside the construction
// gate (water, rubble, something standing) and cells off the map. The preview marks them (overlays.hpp) -- Gaius's
// own aid; the original has no such mark. Empty when the footprint is clear, for the drag-built commands (which
// refuse cell by cell) and for Housing over the plots already there. Money and the building limits are no cell's fault.
inline std::vector<std::pair<int, int>> blocked_cells(const model::CityMap& city, systems::construction::CommandId tool,
                                                      int forum_grade, int x, int y) {
    namespace construction = systems::construction;
    using Kind = construction::PlacementKind;
    std::vector<std::pair<int, int>> cells;
    const Kind kind = construction::placement_spec(tool).kind;
    if (kind != Kind::SingleCell && kind != Kind::MultiCell && kind != Kind::VariantSelected) return cells;
    const auto inside = [](int cx, int cy) { return cx >= 0 && cy >= 0 && cx < model::kCityW && cy < model::kCityH; };
    if (tool == construction::CommandId::Housing && inside(x, y) && city.tile[y][x] >= 0xC8 && city.tile[y][x] <= 0xD7)
        return cells;
    const auto [w, h] = command_footprint(tool, forum_grade);
    for (int cy = y; cy < y + h; ++cy)
        for (int cx = x; cx < x + w; ++cx)
            if (!inside(cx, cy) || !construction::is_buildable_terrain(city.tile[cy][cx])) cells.emplace_back(cx, cy);
    return cells;
}

// A town on the province map, smallest to largest 1-4; 0 for anything else.
inline int town_grade(uint8_t tile) {
    switch (tile & 0x7F) {
        case 0x61: return 1;
        case 0x79: return 2;
        case 0x7A: return 3;
        case 0x4C: return 4;
        default: return 0;
    }
}

// What a province command costs on a cell: the table's price, doubled or quadrupled by the ground under it
// (economy::province_cost_shift); 0 for the Cohort orders. The build routine charges it and 0x21316 writes it at the
// pointer, the province map included (DS:0x6CAE = 1).
inline int province_price(const model::CityState& state, int command, int x, int y) {
    namespace province = systems::province;
    namespace economy = systems::economy;
    if (command < 0 || static_cast<size_t>(command) >= economy::kConstructionCost.size() || x < 0 || y < 0 ||
        x >= province::kMapW || y >= province::kMapW)
        return 0;
    const uint8_t t = state.empire.cells[static_cast<size_t>(y) * province::kMapW + x] & 0x7F;
    return economy::kConstructionCost[static_cast<size_t>(command)] << economy::province_cost_shift(command, t);
}

// The same for a province command. A road or the Highway is dragged from the junction, a town, a fort or to the city,
// so those cells refuse it as a matter of course and say nothing -- but for the Highway on a town, which is not where
// it has to go (a player led it there and waited years for the rating).
inline const char* province_refusal(const model::CityState& state, int command, int x, int y) {
    namespace province = systems::province;
    if (x < 0 || y < 0 || x >= province::kMapW || y >= province::kMapW) return nullptr;
    const uint8_t t = state.empire.cells[static_cast<size_t>(y) * province::kMapW + x] & 0x7F;
    const bool junction = model::global_word(state, 0x6C90) == x && model::global_word(state, 0x6C8E) == y;
    const bool city = t == province::kCityTile || t == 0x4B;
    const bool town = town_grade(t) != 0;
    if (command == kProvinceClear) {
        if (junction || city || town) return "That cannot be cleared";
        return nullptr;
    }
    if (command == kProvinceTower) return "A Tower goes on a wall";
    const bool way = command == kProvinceRoad || command == kProvinceHighway;
    if (way && (junction || city || t == 0x4D)) return nullptr;
    // A road crosses the Highway, and the Highway a road, only on a straight piece (place_province_road, place_highway);
    // a road beside it or at its corner does not join it either, which players of round 3 did not know.
    if (command == kProvinceRoad && t >= 0x6F && t <= 0x78) return "Cross the Highway on a straight piece";
    if (command == kProvinceHighway && t >= 0x38 && t <= 0x41) return "Cross a road on a straight piece";
    // Over the player's own pieces a drag says nothing: they are where they should be. Two of the towns (0x79, 0x7A)
    // lie among those tiles, and a Fort is a click, not a drag.
    if (command != kProvinceFort && !town && ((t >= 0x36 && t <= 0x49) || (t >= 0x62 && t <= 0x7C))) return nullptr;
    if (way && town) {
        if (command == kProvinceHighway) return "That is a town, not your city";
        return nullptr;
    }
    if (t < 0x1D || (t >= 0x51 && t <= 0x58)) return "Water is in the way";
    if (town || city || junction || t >= 0x36) return "Something is in the way";
    return "It cannot be built there";
}

// The cheapest way from (x, y) across the province by the ground it crosses (a command's cost, doubled or
// quadrupled on rough ground: economy::province_cost_shift), to the first cell `goal` accepts; `free` cells cost
// nothing (pieces already laid). -1 when there is no way through.
template <typename Free, typename Goal>
int province_way_cost(const model::CityState& state, int x0, int y0, int command, Free free, Goal goal) {
    namespace province = systems::province;
    namespace economy = systems::economy;
    constexpr int W = province::kMapW;
    const auto& cells = state.empire.cells;
    if (cells.size() < static_cast<size_t>(W) * W || x0 < 0 || y0 < 0 || x0 >= W || y0 >= W) return -1;
    const auto enter = [&](int cell) {  // the cost of a cell, -1 where nothing can be laid
        const uint8_t t = cells[static_cast<size_t>(cell)] & 0x7F;
        if (goal(t) || free(t)) return 0;
        const bool open = (t >= 0x1D && t <= 0x35) || (t >= 0x59 && t <= 0x60);
        if (!open && !(t >= 0x36 && t <= 0x37) && !(t >= 0x42 && t <= 0x45) && !(t >= 0x6D && t <= 0x6E)) return -1;
        return economy::kConstructionCost[static_cast<size_t>(command)] << economy::province_cost_shift(command, t);
    };
    using Node = std::pair<int, int>;  // cost, cell
    std::priority_queue<Node, std::vector<Node>, std::greater<Node>> open;
    std::vector<int> best(static_cast<size_t>(W) * W, 1 << 30);
    const int start = y0 * W + x0;
    best[static_cast<size_t>(start)] = 0;
    open.push({0, start});
    while (!open.empty()) {
        const auto [cost, cell] = open.top();
        open.pop();
        if (cost > best[static_cast<size_t>(cell)]) continue;
        if (cell != start && goal(cells[static_cast<size_t>(cell)] & 0x7F)) return cost;
        const int x = cell % W, y = cell / W;
        for (const auto& [dx, dy] : {Node{0, -1}, Node{1, 0}, Node{0, 1}, Node{-1, 0}}) {
            if (x + dx < 0 || y + dy < 0 || x + dx >= W || y + dy >= W) continue;
            const int next = (y + dy) * W + x + dx, step = enter(next);
            if (step < 0 || cost + step >= best[static_cast<size_t>(next)]) continue;
            best[static_cast<size_t>(next)] = cost + step;
            open.push({cost + step, next});
        }
    }
    return -1;
}

inline bool province_city_tile(uint8_t t) { return t == systems::province::kCityTile || t == 0x4B; }
inline bool province_highway_tile(uint8_t t) { return (t >= 0x6D && t <= 0x78) || t == 0x7B || t == 0x7C; }

// What the cheapest Imperial Highway from its junction to the city still costs (50 Dn a cell, 100 and 200 on rough
// ground); pieces already laid are free. -1 when there is no junction or no way through.
inline int highway_cost_left(const model::CityState& state) {
    return province_way_cost(state, model::global_word(state, 0x6C90), model::global_word(state, 0x6C8E),
                             kProvinceHighway, province_highway_tile, province_city_tile);
}

// What the cheapest road from a town to the city, or to the Highway (which a road joins by crossing it), costs at
// 30 Dn a cell on open ground; roads already laid are free. -1 when there is no way.
inline int town_road_cost(const model::CityState& state, int x, int y) {
    return province_way_cost(
        state, x, y, kProvinceRoad, [](uint8_t t) { return t >= 0x36 && t <= 0x41; },
        [](uint8_t t) { return province_city_tile(t) || province_highway_tile(t); });
}

// The cells to frame on the province map while a road or the Highway is in hand: the Highway's junction, the city, and
// for a road every town not linked yet.
inline std::vector<std::pair<int, int>> province_marks(const model::CityState& state, bool highway, bool towns, bool city) {
    namespace province = systems::province;
    std::vector<std::pair<int, int>> marks;
    if (state.empire.cells.size() < static_cast<size_t>(province::kMapW) * province::kMapW) return marks;
    if (highway) {
        const int x = model::global_word(state, 0x6C90), y = model::global_word(state, 0x6C8E);
        if (x >= 0 && x < province::kMapW && y >= 0 && y < province::kMapW) marks.push_back({x, y});
    }
    for (int y = 0; y < province::kMapW; ++y)
        for (int x = 0; x < province::kMapW; ++x) {
            const uint8_t t = state.empire.cells[static_cast<size_t>(y) * province::kMapW + x] & 0x7F;
            if ((city && t == province::kCityTile) ||
                (towns && town_grade(t) != 0 && !province::connected(state.empire, x, y, province::kTownRoads)))
                marks.push_back({x, y});
        }
    return marks;
}

// ---- The Highway's junction on the screen. It can sit at the map's edge, under the province minimap (the 42 x 42
// top left) or the lines over the bar (`bottom` pixels of the view's `view_h`).
constexpr int kProvinceMinimapPx = 42;

inline bool under_province_minimap(int sx, int sy) { return sx < kProvinceMinimapPx && sy < kProvinceMinimapPx; }

struct ProvinceView {
    int x = 0, y = 0;  // the view's top left, in map pixels
};

// Where the view goes when the Highway is taken in hand: unchanged if the junction's cell (jx, jy) shows clear, else
// centred on it, as far as the map (`map_px` square) allows.
inline ProvinceView junction_view(ProvinceView view, int jx, int jy, int cell, int view_w, int view_h, int bottom,
                                  int map_px) {
    const int sx = jx * cell - view.x, sy = jy * cell - view.y;
    const bool clear = sx >= 0 && sy >= 0 && sx + cell <= view_w && sy + cell <= view_h - bottom &&
                       !under_province_minimap(sx, sy);
    if (clear) return view;
    view.x = std::clamp(jx * cell + cell / 2 - view_w / 2, 0, std::max(0, map_px - view_w));
    view.y = std::clamp(jy * cell + cell / 2 - (view_h - bottom) / 2, 0, std::max(0, map_px - view_h));
    return view;
}

// ---- What happened on the province map since the last look.
enum class ProvinceEvent {
    None,
    HighwayLinked,  // the Highway reaches the city
    TownLinked,     // one more town is linked
    HighwayCut,     // an army broke the Highway's link
    TownCut,        // an army broke a town's link
    RoadCut,        // an army wrecked a piece of road that linked nothing
    TownLooted,     // an army pillaged a town
    HighwayBroken,  // the link is gone without an army (wear, or the player's own clearing)
    TownBroken,
    RoadWorn,
    RoadCutAgain,   // more road gone to an army already heard of: no new line, only a newer place to click to
};
inline const char* province_event_text(ProvinceEvent e) {
    switch (e) {
        case ProvinceEvent::HighwayLinked: return "The Imperial Highway is linked";
        case ProvinceEvent::TownLinked: return "A town is linked to your city";
        case ProvinceEvent::HighwayCut: return "Barbarians cut the Highway (click)";
        case ProvinceEvent::TownCut: return "Barbarians cut a town off (click)";
        case ProvinceEvent::RoadCut: return "Barbarians cut a road (click)";
        case ProvinceEvent::TownLooted: return "Barbarians loot a town (click)";
        case ProvinceEvent::HighwayBroken: return "The Highway is broken (click)";
        case ProvinceEvent::TownBroken: return "A town's road is broken (click)";
        case ProvinceEvent::RoadWorn: return "A province road wore away (click)";
        case ProvinceEvent::RoadCutAgain:
        case ProvinceEvent::None: break;
    }
    return "";
}

struct ProvinceWatch {
    std::vector<uint8_t> cells;  // the map at the last look, without the occupancy bit; empty: not looked yet
    bool highway = false;
    int towns = 0;
    int x = 0, y = 0;  // where the last event happened
    // The armies (actor slots) whose damage has been said: one line an army, not one for each piece of road it tramples
    // (a player saw it for years, 2026-12-22). Forgotten once the slot holds no army.
    std::vector<bool> told;

    // Another city or province: the next look only takes it down.
    void reset() {
        cells.clear();
        told.clear();
    }

    // Called after every simulation step and once a drawn frame (`by_player`: what changed there, the player did).
    // Only a changed map costs more than a comparison.
    ProvinceEvent look(const model::CityState& state, bool by_player) {
        namespace province = systems::province;
        constexpr int W = province::kMapW;
        const auto& now = state.empire.cells;
        if (now.size() < static_cast<size_t>(W) * W) return ProvinceEvent::None;
        const bool first = cells.size() != now.size();
        if (first) cells.assign(now.size(), 0);
        told.resize(state.objects.size(), false);
        for (size_t i = 0; i < state.objects.size(); ++i)
            if (!is_army(state.objects[i])) told[i] = false;
        bool changed = first, wrecked = false, army_wrecked = false, looted = false;
        int wrecker = -1;
        for (size_t i = 0; i < now.size(); ++i) {
            const uint8_t was = cells[i], is = now[i] & 0x7F;
            if (was == is) continue;
            cells[i] = is;
            changed = true;
            if (first) continue;
            const int cx = static_cast<int>(i) % W, cy = static_cast<int>(i) / W;
            const bool way = (was >= 0x36 && was <= 0x41) || was == 0x44 || was == 0x45 || (was >= 0x6D && was <= 0x77) ||
                             was == 0x7B || was == 0x7C;
            if (way && is == 0x1D) {
                wrecked = true;
                if (const int a = by_player ? -1 : army_beside(state, cx, cy); a >= 0) {
                    army_wrecked = true;
                    wrecker = a;
                }
                x = cx, y = cy;
            } else if (!by_player && !wrecked && town_grade(was) > town_grade(is) && town_grade(is) != 0 &&
                       army_beside(state, cx, cy) >= 0) {
                looted = true;  // develop_towns shrinks an unlinked town too: only beside an army is it a pillage
                x = cx, y = cy;
            }
        }
        if (!changed) return ProvinceEvent::None;
        const bool had_highway = highway;
        const int had_towns = towns;
        const int hx = model::global_word(state, 0x6C90), hy = model::global_word(state, 0x6C8E);
        highway = hx >= 0 && hx < W && hy >= 0 && hy < W && province::connected(state.empire, hx, hy, province::kHighwayRoads);
        towns = 0;
        for (int cy = 0; cy < W; ++cy)
            for (int cx = 0; cx < W; ++cx)
                if (town_grade(cells[static_cast<size_t>(cy) * W + cx]) != 0 &&
                    province::connected(state.empire, cx, cy, province::kTownRoads))
                    ++towns;
        if (first) return ProvinceEvent::None;
        const bool said = wrecker >= 0 && told[static_cast<size_t>(wrecker)];
        if (wrecker >= 0) told[static_cast<size_t>(wrecker)] = true;
        if (had_highway && !highway) return army_wrecked ? ProvinceEvent::HighwayCut : ProvinceEvent::HighwayBroken;
        if (towns < had_towns) return army_wrecked ? ProvinceEvent::TownCut : ProvinceEvent::TownBroken;
        if (highway && !had_highway) return ProvinceEvent::HighwayLinked;
        if (towns > had_towns) return ProvinceEvent::TownLinked;
        if (wrecked && army_wrecked) return said ? ProvinceEvent::RoadCutAgain : ProvinceEvent::RoadCut;
        if (looted) return ProvinceEvent::TownLooted;
        if (wrecked && !by_player) return ProvinceEvent::RoadWorn;
        return ProvinceEvent::None;
    }

    static bool is_army(const model::Actor& a) {
        return a.active() != 0 && a.type() >= systems::province::kArmyType && a.type() <= systems::province::kSeaArmyType;
    }
    // The slot of an army in the cell or next to it; -1 for none.
    static int army_beside(const model::CityState& state, int cx, int cy) {
        for (size_t i = 0; i < state.objects.size(); ++i) {
            const model::Actor& a = state.objects[i];
            if (!is_army(a)) continue;
            if (std::abs((a.screen_x() >> 4) - cx) <= 1 && std::abs((a.screen_y() >> 4) - cy) <= 1)
                return static_cast<int>(i);
        }
        return -1;
    }
};

// ---- What the month took away, said at its end: the original shows a fire or a collapse only one time in five and a
// folded tent never, and players of both rounds saw their houses go without knowing why.
struct LossTally {
    int count[4] = {};  // by SimState::Loss
    int x[4] = {}, y[4] = {};  // the last place of each
    bool forum = false;        // a Forum was among them (tiles 0xE0-0xE7), and where
    int forum_x = 0, forum_y = 0;
    // `tile` is what stood there before it went.
    void add(systems::month::SimState::Loss loss, int cx, int cy, uint8_t tile = 0) {
        const int i = static_cast<int>(loss);
        ++count[i];
        x[i] = cx;
        y[i] = cy;
        if (tile >= 0xE0 && tile <= 0xE7) {
            forum = true;
            forum_x = cx;
            forum_y = cy;
        }
    }
    // Where a click on the month's line goes.
    std::pair<int, int> place() const {
        if (forum) return {forum_x, forum_y};
        return {x[main_cause()], y[main_cause()]};
    }
    int total() const { return count[0] + count[1] + count[2] + count[3]; }
    // The cause most of them had (ties to the first in the order abandoned, unrest, neglect, fire).
    int main_cause() const {
        int best = 0;
        for (int i = 1; i < 4; ++i)
            if (count[i] > count[best]) best = i;
        return best;
    }
    void clear() { *this = LossTally{}; }
};
// The month's line: "3 tents folded - poor land (click)". English, for ui::tr after the number (loss_text's words
// are the translated part, the number is put in front).
inline const char* loss_text(int cause, bool one) {
    if (one) {
        if (cause == 0) return "tent folded - poor land (click)";
        if (cause == 1) return "house fell to unrest (click)";
        if (cause == 2) return "building fell - upkeep (click)";
        return "building burned (click)";
    }
    if (cause == 0) return "tents folded - poor land (click)";
    if (cause == 1) return "houses fell to unrest (click)";
    if (cause == 2) return "buildings fell - upkeep (click)";
    return "buildings burned (click)";
}

// ---- Buildings wrecked by the walkers that wreck: barbarians who got into the city, and rioters. The original says
// "Barbarians are entering the city" once, as they arrive, and nothing as they walk through it; in a play-test
// (2026-12-22) one of them took 57 house cells and a Forum over two years, unnoticed.
inline const char* wreck_text(bool riot, bool barracks) {
    if (riot) return "Rioters wreck the city (click)";
    if (barracks) return "Barbarians wreck the city (click)";
    return "Barbarians! Build a Barracks (click)";
}
struct WreckWatch {
    std::vector<uint8_t> tiles;  // the city at the last look; empty: not looked yet
    bool told = false;           // once a raid: cleared when no wrecker is left in the city
    int x = 0, y = 0;            // where the first building fell

    void reset() {
        tiles.clear();
        told = false;
    }
    // Called after every simulation step. The words to show, in English for ui::tr, or nullptr.
    const char* look(const model::CityState& state) {
        const model::CityMap& city = state.city;
        constexpr size_t N = static_cast<size_t>(model::kCityW) * model::kCityH;
        const bool first = tiles.size() != N;
        if (first) tiles.assign(N, 0);
        bool raid = false, riot = false, hit = false;
        for (const model::Actor& a : state.objects) {
            if (!city_wrecker(a)) continue;
            raid = true;
        }
        for (int cy = 0; cy < model::kCityH; ++cy) {
            for (int cx = 0; cx < model::kCityW; ++cx) {
                uint8_t& was = tiles[static_cast<size_t>(cy) * model::kCityW + cx];
                const uint8_t is = city.tile[cy][cx];
                if (was == is) continue;
                const bool fell = !first && was >= 0xC8 && city_rubble_tile(is);
                was = is;
                if (!fell || told || hit) continue;
                for (const model::Actor& a : state.objects) {
                    if (!city_wrecker(a) || std::abs((a.screen_x() >> 4) - cx) > 3 || std::abs((a.screen_y() >> 4) - cy) > 3)
                        continue;
                    hit = true;
                    riot = a.state() != systems::actors::kInvade;
                    x = cx;
                    y = cy;
                    break;
                }
            }
        }
        if (!raid) told = false;
        if (!hit) return nullptr;
        told = true;
        return wreck_text(riot, model::global_word(state, 0x6C9C) > 0);
    }
    static bool city_wrecker(const model::Actor& a) {
        return a.active() != 0 && a.type() < systems::province::kArmyType &&
               (a.state() == systems::actors::kInvade || a.state() == systems::actors::kRiot ||
                a.state() == systems::actors::kRiotPause);
    }
};

// The same without the reason, for a month in which other things went too.
inline const char* loss_short_text(int cause, bool one) {
    if (one) {
        if (cause == 0) return "tent folded";
        if (cause == 1) return "house fell";
        if (cause == 2) return "building fell";
        return "building burned";
    }
    if (cause == 0) return "tents folded";
    if (cause == 1) return "houses fell";
    if (cause == 2) return "buildings fell";
    return "buildings burned";
}
inline const char* loss_more_text() {
    return "more (click)";
}
// A lost Forum goes before the count: the houses round it lose its citizens and its land value.
inline const char* loss_forum_text() {
    return "A Forum was lost (click)";
}
// The month's whole line, in the catalog's language. The number is always that of the words after it.
inline std::string loss_line(const LossTally& tally) {
    if (tally.forum) return ui::tr(loss_forum_text());
    const int cause = tally.main_cause(), n = tally.count[cause], rest = tally.total() - n;
    if (rest == 0) return std::to_string(n) + " " + ui::tr(loss_text(cause, n == 1));
    return std::to_string(n) + " " + ui::tr(loss_short_text(cause, n == 1)) + ", " + std::to_string(rest) + " " +
           ui::tr(loss_more_text());
}
// Said once, after the first tents fold, when no tutorial page says it (systems/service.cpp: a tent folds on land
// worth less than nothing; a Forum, Bath Houses, a Market and a Plaza raise it, and so does work for the idle).
inline const char* poor_land_text() {
    return "Poor land - add work, Forum or Baths";
}

// A cell a drag passed over and could not use leaves a gap, unless a road, pipe or wall already stands on it.
// For the Plaza only a road without one is a gap: elsewhere it is not meant to go.
inline bool leaves_gap(systems::construction::CommandId tool, uint8_t tile) {
    using C = systems::construction::CommandId;
    if (tool == C::Plaza) return tile >= 0x36 && tile <= 0x3B;
    if (tool == C::Road) return !(tile >= 0x36 && tile <= 0x49);
    if (tool == C::ReservoirPipe) return !(tile >= 0x42 && tile <= 0x49);
    if (tool == C::Wall) return !(tile >= 0x92 && tile <= 0xA1);
    return false;
}

// ---- Ratings the city's size holds back (administration::population_cap): Prosperity can't pass 2 for each 100
// population units, Culture 2 for each 50. A player who built ten temples saw Culture stand still and never knew why.
struct RatingCap {
    bool prosperity = false, culture = false;
    int people = 0;  // the people the next rank's minimum needs, the larger of the two
};
inline int people_for_rating(int rating, int per_step) {
    // The cap is 2b for the first b with b x per_step x 50 above the units: a rating r needs (ceil(r / 2) - 1) steps.
    const int steps = std::max(0, (rating + 1) / 2 - 1);
    return 4 * steps * per_step * 50;
}
inline RatingCap rating_cap(const model::CityState& state) {
    namespace admin = systems::administration;
    RatingCap cap;
    const int rank = std::clamp(model::global_word(state, admin::kRank), 0, 20);
    const int want = admin::kPromotion[static_cast<size_t>(rank)].each;
    const int units = model::global_word(state, 0x6C10);
    const auto held = [&](uint16_t word, int per_step) {
        const int most = admin::population_cap(100, per_step, units);
        return most < want && model::global_word(state, word) >= most;
    };
    cap.prosperity = held(admin::kProsperity, 2);
    cap.culture = held(admin::kCulture, 1);
    if (cap.prosperity) cap.people = people_for_rating(want, 2);
    if (cap.culture) cap.people = std::max(cap.people, people_for_rating(want, 1));
    return cap;
}
// The line's words; the viewer puts the people after them ("Prosperity needs more people - 2000").
inline const char* rating_cap_text(const RatingCap& cap) {
    if (cap.prosperity && cap.culture) return "Ratings need more people -";
    if (cap.prosperity) return "Prosperity needs more people -";
    if (cap.culture) return "Culture needs more people -";
    return nullptr;
}

// The type chosen in the Select Forum Type / Select Industry Type menu, as it is shown by the pointer: the menu opens
// on the button, and every later click repeats the last choice. "Workshop - Wheat", "Forum - Aventine" (the
// original's names, which the menus show in English); empty for any other command.
inline std::string chosen_type_label(systems::construction::CommandId tool, int forum_grade, int workshop_goods) {
    namespace construction = systems::construction;
    const char* type = nullptr;
    if (tool == construction::CommandId::Forum)
        type = construction::kForumTypeNames[static_cast<size_t>(std::clamp(forum_grade, 0, 7))];
    else if (tool == construction::CommandId::Workshop)
        type = construction::kWorkshopGoodsNames[static_cast<size_t>(std::clamp(workshop_goods, 0, 7))];
    if (!type) return {};
    return std::string(construction::command_name(tool)) + " - " + type;
}

// How many workshops make `goods` (table_8, DS:0x5816, the count actors::workshop_level reads) when there is more than
// one, else 0: from two on, each of them produces a level less.
inline int workshops_made(const model::CityState& state, int goods) {
    if (goods < 0 || goods > 7 || static_cast<size_t>(goods) >= state.table_8.size()) return 0;
    return std::max(0, static_cast<int>(static_cast<int8_t>(state.table_8[static_cast<size_t>(goods)])));
}
inline int shared_goods_count(const model::CityState& state, int goods) {
    const int count = workshops_made(state, goods);
    return count > 1 ? count : 0;
}
// Said by the pointer before another is built: " (2 made)" after "Workshop - Wheat"; empty when there is none. A
// second of the same goods costs both a level. `word` is made_word(), translated.
inline const char* made_word() {
    return "made";
}
inline std::string made_suffix(int count, const std::string& word) {
    if (count < 1) return {};
    return " (" + std::to_string(count) + " " + word + ")";
}
// The line's translated words; shared_goods_line puts "Wheat x2 - " in front.
inline const char* shared_goods_words() { return "workshops earn less"; }
inline std::string shared_goods_line(int goods, int count, const std::string& words) {
    return std::string(systems::construction::kWorkshopGoodsNames[static_cast<size_t>(std::clamp(goods, 0, 7))]) + " x" +
           std::to_string(count) + " - " + words;
}

// Whether the people's tax and the conscription together make unrest grow everywhere: a base of 0 or more
// (month::unrest_growth_base; DS:0x6BF6). At 22 percent conscription and 5 percent tax a city of 55 houses was
// empty in six years; at 19 percent it stood.
inline bool unrest_risk(const model::CityState& state) {
    return systems::month::unrest_growth_base(model::global_word(state, 0x6C04), model::global_word(state, 0x6C06)) >= 0;
}

}  // namespace gaius::viewer
