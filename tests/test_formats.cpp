// SPDX-License-Identifier: GPL-3.0-or-later
// Gaius Phase 0 test harness — no external test framework, deliberately.
//
// Per GAIUS_MASTERPLAN.md's testing strategy, this is corpus-driven: the
// repo ships no game assets (IP posture — see masterplan section 3), so
// any test needing real Caesar files reads them from a directory named by
// the GAIUS_TEST_ASSETS environment variable and SKIPS (not fails) if
// that variable isn't set. Pure structural/synthetic tests always run.
//
// Run with:  GAIUS_TEST_ASSETS=/path/to/your/caesar/files ./gaius_tests

#include <algorithm>
#include <cctype>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "apps/viewer/save_slots.hpp"
#include "apps/viewer/save_view.hpp"
#include "audio/ail_xmidi.hpp"
#include "audio/game_audio.hpp"
#include "formats/common/game_files.hpp"
#include "formats/gtl/gtl.hpp"
#include "systems/messages.hpp"
#include "systems/sounds.hpp"
#include "formats/empire2/empire2.hpp"
#include "formats/exepack/exepack.hpp"
#include "formats/p32/p32.hpp"
#include "formats/pal256/pal256.hpp"
#include "formats/pl8/pl8.hpp"
#include "formats/save/save.hpp"
#include "formats/screen_data/screen_data.hpp"
#include "formats/vas/vas.hpp"
#include "formats/voc/voc.hpp"
#include "formats/xmi/xmi.hpp"
#include "formats/vpx/vpx.hpp"
#include "model/city_state.hpp"
#include "apps/viewer/screens.hpp"
#include "apps/viewer/settings_page.hpp"
#include "apps/viewer/tribune_assist.hpp"
#include "apps/viewer/tutorial.hpp"
#include "apps/viewer/cursor.hpp"
#include "apps/viewer/control_channel.hpp"
#include "apps/viewer/original_intro.hpp"
#include "gaius_version.hpp"
#include "apps/viewer/overlays.hpp"
#include "platform/game_import.hpp"
#include "platform/paths.hpp"
#include "ui/settings.hpp"
#include "ui/embedded_lang.hpp"
#include "ui/pad_glyphs.hpp"
#include "ui/strings.hpp"
#include "render/city_render.hpp"
#include "render/province_render.hpp"
#include "stb_image.h"
#include "systems/actors.hpp"
#include "systems/administration.hpp"
#include "systems/battle.hpp"
#include "systems/campaign.hpp"
#include "systems/plebs.hpp"
#include "systems/province.hpp"
#include "systems/construction.hpp"
#include "systems/economy.hpp"
#include "systems/forum.hpp"
#include "render/empire_map.hpp"
#include "systems/housing.hpp"
#include "systems/military.hpp"
#include "systems/month.hpp"
#include "systems/service.hpp"
#include "ui/battle_screen.hpp"
#include "ui/font.hpp"
#include "ui/buttons.hpp"
#include "ui/forum_screens.hpp"
#include "ui/options_screen.hpp"
#include "ui/start_screen.hpp"
#include "ui/interface.hpp"
#include "ui/maps_screen.hpp"
#include "ui/name_entry.hpp"
#include "ui/game_font.hpp"
#include "ui/metrics.hpp"
#include "ui/toolbar.hpp"
#include "ui/touch_hud.hpp"

namespace fs = std::filesystem;
using namespace gaius::formats;
using namespace gaius::model;
using namespace gaius::systems::service;
using namespace gaius::systems::housing;
using namespace gaius::systems::construction;

namespace {

int g_failures = 0;
int g_ran = 0;
int g_skipped = 0;

#define CHECK(cond)                                                                         \
    do {                                                                                    \
        ++g_ran;                                                                            \
        const bool check_ok_ = static_cast<bool>(cond); /* a variable: no C4127 */          \
        if (!check_ok_) {                                                                   \
            ++g_failures;                                                                   \
            std::fprintf(stderr, "  FAIL: %s (%s:%d)\n", #cond, __FILE__, __LINE__);        \
        }                                                                                    \
    } while (0)

void skip(const std::string& reason) {
    ++g_skipped;
    std::printf("  SKIP: %s\n", reason.c_str());
}

// Every real save fixture in GAIUS_TEST_ASSETS/gaius_test_saves/, in play
// order. Three sessions of one scenario (province 20, EMPIRE2.047): XX-UX
// (2026-09-12, years -11 to -1), XW-XQ (2026-09-14, years -8 to 14), and UX
// continued a month or less at a time as BAESARUX, AAESARUX, DAESARUX, EAESARUX,
// FAESARUX and GAESARUX (2026-09-14, year -1).
constexpr std::array<const char*, 17> kRealSaves = {
    "CAESARXX.SAV", "CAESARWX.SAV", "CAESARVX.SAV", "CAESARUX.SAV", "CAESARXW.SAV", "CAESARXV.SAV",
    "CAESARXU.SAV", "CAESARXT.SAV", "CAESARXS.SAV", "CAESARXR.SAV", "CAESARXQ.SAV", "BAESARUX.SAV",
    "AAESARUX.SAV", "DAESARUX.SAV", "EAESARUX.SAV", "FAESARUX.SAV", "GAESARUX.SAV"};

std::string test_assets_dir() {
    const char* env = std::getenv("GAIUS_TEST_ASSETS");
    return env ? std::string(env) : std::string();
}

std::vector<uint8_t> read_whole_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

// ---------------------------------------------------------------------
// Pure / synthetic tests — no external assets needed.
// ---------------------------------------------------------------------

// A fresh city plus its per-tick service state, heap-allocated: a CityMap
// is 50 KB, and the handler tests below build dozens of independent cases.
struct SimFixture {
    CityMap city;
    ServiceState svc;
};
std::unique_ptr<SimFixture> fresh() { return std::make_unique<SimFixture>(); }

void test_save_block_table_contiguous() {
    std::printf("test_save_block_table_contiguous\n");
    auto blocks = save::block_table();
    size_t expected_offset = 0;
    for (const auto& b : blocks) {
        CHECK(b.offset == expected_offset);
        expected_offset += b.size;
    }
    CHECK(expected_offset == save::kSaveSize);
}

// Save-file heatmap viewer (apps/viewer/save_view.hpp), Phase 1's other
// previously-deferred item. No real .SAV file has ever been supplied (see
// CLAUDE.md), so this exercises the sampling/color math against an
// in-memory synthetic SaveFile -- built directly (no file I/O needed;
// SaveFile::block() only ever indexes into `raw`) rather than a golden
// comparison against real save data.
void test_save_view_render_synthetic() {
    std::printf("test_save_view_render_synthetic (synthetic SaveFile, no real .SAV needed)\n");
    using gaius::viewer::SaveLayer;

    save::SaveFile sf;
    sf.raw.assign(save::kSaveSize, 0);

    auto block_offset = [](const std::string& name) -> size_t {
        for (const auto& b : save::block_table())
            if (b.name == name) return b.offset;
        throw std::runtime_error("no such block: " + name);
    };

    size_t tiles_off = block_offset("city_tiles_100x100");
    sf.raw[tiles_off + 0] = 0;                                    // cell (0,0)
    sf.raw[tiles_off + 99 * gaius::viewer::kCityW + 99] = 255;    // cell (99,99)

    size_t lv_off = block_offset("cell_value_54a4");
    sf.raw[lv_off + 0] = static_cast<uint8_t>(int8_t(-8));  // cell (0,0): confirmed floor
    sf.raw[lv_off + 1] = 50;                                 // cell (1,0): confirmed ceiling

    // cell_px=1, 100x100 view, camera at origin -> output pixel (x,y) maps
    // 1:1 onto grid cell (x,y), making the indexing math directly checkable.
    std::vector<uint8_t> out;
    gaius::viewer::render_city_layer(sf, SaveLayer::Tiles, /*cell_px=*/1, /*cam_x=*/0, /*cam_y=*/0, /*zoom=*/1.0,
                                      /*view_w=*/100, /*view_h=*/100, out);
    CHECK(out.size() == 100u * 100 * 3);
    auto px = [&](int x, int y) {
        size_t i = (static_cast<size_t>(y) * 100 + x) * 3;
        return RGB{out[i], out[i + 1], out[i + 2]};
    };
    RGB c00 = px(0, 0);
    RGB expect00 = gaius::viewer::color_for_layer(SaveLayer::Tiles, 0);
    CHECK(c00.r == expect00.r && c00.g == expect00.g && c00.b == expect00.b);
    RGB c9999 = px(99, 99);
    RGB expect9999 = gaius::viewer::color_for_layer(SaveLayer::Tiles, 255);
    CHECK(c9999.r == expect9999.r && c9999.g == expect9999.g && c9999.b == expect9999.b);
    // heat_color runs dark->blue->green->yellow->red; raw 0 and 255 should
    // land at opposite, clearly distinct ends, not collapse to the same color.
    CHECK(c00.r != c9999.r || c00.g != c9999.g || c00.b != c9999.b);

    gaius::viewer::render_city_layer(sf, SaveLayer::Unrest54A4, 1, 0, 0, 1.0, 100, 100, out);
    RGB low = px(0, 0);   // unrest -8 (confirmed floor)
    RGB high = px(1, 0);  // unrest +50 (confirmed ceiling)
    CHECK(low.r > high.r);   // negative unrest should read redder...
    CHECK(high.g > low.g);   // ...positive should read greener
    RGB zero = gaius::viewer::signed_color(0);
    CHECK(zero.r == zero.g && zero.g == zero.b);  // 0 is neutral gray by construction

    // Out-of-range camera positions must background-fill, not read
    // out-of-bounds or wrap -- same boundary contract as the EMPIRE2
    // renderer this was modeled on.
    gaius::viewer::render_city_layer(sf, SaveLayer::Tiles, 1, /*cam_x=*/-50, 0, 1.0, 10, 1, out);
    RGB oob = RGB{out[0], out[1], out[2]};
    CHECK(oob.r == 0 && oob.g == 0 && oob.b == 0);

    // next_layer() cycles through all five and back to the start.
    SaveLayer l = SaveLayer::Tiles;
    for (int i = 0; i < gaius::viewer::kSaveLayerCount; ++i) l = gaius::viewer::next_layer(l);
    CHECK(l == SaveLayer::Tiles);
}

// model::CityState (Phase 2, Layer 2). No real .SAV file exists yet (see
// CLAUDE.md), so this builds a synthetic-but-correctly-sized SaveFile
// in-memory and round-trips it through load()/serialize(). Per
// GAIUS_ROADMAP.md Phase 2, a round trip like this validates that the
// serializer's block table is complete and correctly ordered, independent
// of whether the *meaning* of any field is understood -- exactly what's
// being checked here.
void test_model_city_state_round_trip() {
    std::printf("test_model_city_state_round_trip (synthetic SaveFile, no real .SAV needed)\n");

    save::SaveFile sf;
    sf.raw.resize(save::kSaveSize);
    for (size_t i = 0; i < sf.raw.size(); ++i) sf.raw[i] = static_cast<uint8_t>((i * 197 + 13) % 256);

    auto block_offset = [](const std::string& name) -> size_t {
        for (const auto& b : save::block_table())
            if (b.name == name) return b.offset;
        throw std::runtime_error("no such block: " + name);
    };

    CityState state = load(sf);

    // Spot-check specific positions against the ORIGINAL bytes directly --
    // not just the round-tripped output below -- so a bug shared between
    // load() and serialize() (e.g. a row/col swap present in both) can't
    // hide behind a trivially-passing round trip.
    size_t tiles_off = block_offset("city_tiles_100x100");
    CHECK(state.city.tile[0][0] == sf.raw[tiles_off + 0]);
    CHECK(state.city.tile[0][1] == sf.raw[tiles_off + 1]);
    CHECK(state.city.tile[1][0] == sf.raw[tiles_off + 100]);  // catches a row/col transposition bug
    CHECK(state.city.tile[99][99] == sf.raw[tiles_off + 99 * 100 + 99]);

    size_t lv_off = block_offset("cell_value_54a4");
    CHECK(static_cast<uint8_t>(state.city.unrest[3][7]) == sf.raw[lv_off + 3 * 100 + 7]);

    size_t empire_off = block_offset("empire2_1602");
    CHECK(state.empire.prefix[0] == sf.raw[empire_off + 0]);
    CHECK(state.empire.prefix[1] == sf.raw[empire_off + 1]);
    CHECK(state.empire.at(2, 5) == sf.raw[empire_off + 2 + 2 * 40 + 5]);

    size_t obj_off = block_offset("objects_70x50");
    CHECK(state.objects[0].type() == sf.raw[obj_off + 0 * 50 + 0x07]);
    CHECK(state.objects[5].type() == sf.raw[obj_off + 5 * 50 + 0x07]);
    uint16_t expect_packed_xy =
        static_cast<uint16_t>(sf.raw[obj_off + 5 * 50 + 0x18] | (sf.raw[obj_off + 5 * 50 + 0x19] << 8));
    CHECK(state.objects[5].packed_xy() == expect_packed_xy);
    CHECK((state.objects[0].type() < 11 ? ActorCoordSpace::City : ActorCoordSpace::Province) ==
          state.objects[0].coord_space());

    // Full round trip: all 20 confirmed blocks, at the correct offset,
    // nothing missing/misordered/overlapping -- byte-identical to the input.
    save::SaveFile round_tripped = serialize(state);
    CHECK(round_tripped.raw.size() == sf.raw.size());
    CHECK(round_tripped.raw == sf.raw);
}

// systems::service (Phase 3, Layer 3). Every value here is transcribed
// directly from CAESAR_CITY_STATE_v6.md / CAESAR_REVERSE_ENGINEERING_
// COMPLETE.md section 71 -- these tests exist to catch a transcription
// slip against the RE corpus, not to validate a design choice.
void test_service_bit_table_fixtures() {
    std::printf("test_service_bit_table_fixtures (C9D4 bits, producers confirmed by disassembly)\n");
    auto find = [](uint8_t mask) -> const C9D4BitInfo* {
        for (const auto& b : kC9D4BitTable)
            if (b.mask == mask) return &b;
        return nullptr;
    };
    const C9D4BitInfo* administration = find(0x20);
    CHECK(administration != nullptr);
    CHECK(administration && std::string(administration->name) == "administration");
    // Was "religious" at StrongInference: forums and the Prefecture set it,
    // and on 2026-09-14 its consumer was found -- the yearly population tax
    // only counts houses with 0x20 (economy::population_tax, findings 25).
    CHECK(administration && administration->confidence == Confidence::High);

    const C9D4BitInfo* entertainment = find(0x80);
    CHECK(entertainment != nullptr);
    CHECK(entertainment && std::string(entertainment->name) == "entertainment");
    CHECK(entertainment && entertainment->confidence == Confidence::High);

    const C9D4BitInfo* persistent_conn = find(0x10);
    CHECK(persistent_conn && persistent_conn->confidence == Confidence::High);
    // 0x02's generator, routine 0x2DA0D, is disassembled: Definitive.
    const C9D4BitInfo* derived_net = find(0x02);
    CHECK(derived_net && derived_net->confidence == Confidence::Definitive);

    // 0x08 is set by tile 0xF4, the Market (its construction seed, 2x2
    // footprints in real saves, counted /4 by the engine) -- not the barracks
    // it was attributed to before. Upgraded to High on that evidence.
    const C9D4BitInfo* market_bit = find(0x08);
    CHECK(market_bit && market_bit->confidence == Confidence::High);

    CHECK(kC9D4BitTable.size() == 8);
}

void test_service_reset_tick() {
    std::printf("test_service_reset_tick (routine 0x2C8D3: C9D4 &= 0x12, A2C4 = 0, ceiling = 0x3F)\n");
    CityMap city;
    ServiceState svc;
    city.service_flags[10][20] = 0xFF;  // all bits set -- only 0x02/0x10 should survive
    city.land_value[10][20] = 200;
    svc.land_value_ceiling[10][20] = 5;  // stale from a previous tick

    reset_tick(city, svc);

    CHECK(city.service_flags[10][20] == 0x12);
    CHECK(city.land_value[10][20] == 0);
    CHECK(svc.land_value_ceiling[10][20] == 0x3F);
    // Spot-check the reset actually swept every cell, not just the one
    // touched above. [0][0] was never set to anything, so &= 0x12 leaves
    // it at 0 (AND only *preserves* bits that were already set -- it
    // can't set a bit from zero).
    CHECK(city.service_flags[0][0] == 0x00);
    CHECK(svc.land_value_ceiling[99][99] == 0x3F);
}

void test_service_apply_land_value() {
    std::printf("test_service_apply_land_value (routine 0x2C577: square radius, running-minimum ceiling)\n");
    {
        auto f = fresh();
        CityMap& city = f->city;
        ServiceState& svc = f->svc;
        apply_land_value(city, svc, 50, 50, 10, 2, 15);
        CHECK(city.land_value[50][50] == 10);           // origin
        CHECK(city.land_value[50][52] == 10);           // exactly radius 2 on an axis
        CHECK(city.land_value[52][52] == 10);           // radius 2 on BOTH axes -- square, not circular
        CHECK(city.land_value[50][53] == 0);            // just outside
        CHECK(city.land_value[53][53] == 0);
        CHECK(svc.land_value_ceiling[50][50] == 15);    // lowered from 0x3F to this call's ceiling
        CHECK(svc.land_value_ceiling[50][53] == 0x3F);  // untouched outside the radius

        apply_land_value(city, svc, 50, 50, 10, 0, 15);
        CHECK(city.land_value[50][50] == 15);  // capped

        apply_land_value(city, svc, 0, 0, 5, 1, 20);  // off-grid centre must clip, not crash
        CHECK(city.land_value[0][0] == 5);
        CHECK(city.land_value[1][1] == 5);
    }

    // The engine's defining behaviour: the ceiling is a per-cell running
    // minimum over every source this tick, so a low ceiling caps a high one
    // in range whichever is applied first.
    {
        auto f = fresh();
        apply_land_value(f->city, f->svc, 10, 10, 10, 0, 31);  // high ceiling first
        apply_land_value(f->city, f->svc, 10, 10, 1, 0, 4);    // then a low one
        CHECK(f->city.land_value[10][10] == 4);
    }
    {
        auto f = fresh();
        apply_land_value(f->city, f->svc, 10, 10, 1, 0, 4);    // low ceiling first
        apply_land_value(f->city, f->svc, 10, 10, 10, 0, 31);  // a higher one can't lift it back
        CHECK(f->city.land_value[10][10] == 4);
        CHECK(f->svc.land_value_ceiling[10][10] == 4);
        reset_tick(f->city, f->svc);  // the next tick starts over
        CHECK(f->svc.land_value_ceiling[10][10] == 0x3F);
    }
}

void test_service_apply_unrest() {
    std::printf("test_service_apply_unrest (routine 0x2C6AF: square radius, ceiling only, no floor)\n");
    auto f = fresh();
    CityMap& city = f->city;
    apply_unrest(city, 30, 30, 20, 1, 32);
    CHECK(city.unrest[30][30] == 20);
    CHECK(city.unrest[31][31] == 20);  // square radius
    CHECK(city.unrest[32][32] == 0);   // outside

    apply_unrest(city, 30, 30, 20, 0, 32);  // 40 -> capped at this call's ceiling
    CHECK(city.unrest[30][30] == 32);

    for (int i = 0; i < 3; ++i) apply_unrest(city, 40, 40, 20, 0, 64);
    CHECK(city.unrest[40][40] == 60);  // no +50 cap in the propagator

    // No floor: the barracks' -3 accumulates straight past -8. A real save
    // holds -43 right next to one.
    for (int i = 0; i < 15; ++i) apply_unrest(city, 60, 60, -3, 0, 32);
    CHECK(city.unrest[60][60] == -45);
}

void test_service_evolve_unrest() {
    std::printf("test_service_evolve_unrest (routine 0x2DA7E: per-cell step, clamp -8..+50)\n");
    auto f = fresh();
    CityMap& city = f->city;
    city.service_flags[5][5] = 0x20;  // bit 0x20 set: grows by the argument
    city.unrest[5][5] = 45;
    evolve_unrest(city, 5, 5, 3);
    CHECK(city.unrest[5][5] == 48);
    evolve_unrest(city, 5, 5, 3);
    CHECK(city.unrest[5][5] == 50);  // capped at +50

    city.unrest[6][6] = -7;  // no 0x20: decays by 2, floored at -8
    evolve_unrest(city, 6, 6, 3);
    CHECK(city.unrest[6][6] == -8);

    city.unrest[7][7] = -43;  // propagated below the floor: pulled back up
    evolve_unrest(city, 7, 7, 3);
    CHECK(city.unrest[7][7] == -8);
}

void test_service_derive_network_flags() {
    std::printf("test_service_derive_network_flags (routine 0x2DA0D: C9D4.10 -> C9D4.02)\n");
    auto f = fresh();
    CityMap& city = f->city;
    city.service_flags[1][1] = 0x10;         // pending: becomes 0x02, 0x10 cleared
    city.service_flags[2][2] = 0x02;         // stale 0x02 with no 0x10: cleared
    city.service_flags[3][3] = 0x10 | 0x80;  // unrelated bits survive
    derive_network_flags(city);
    CHECK(city.service_flags[1][1] == 0x02);
    CHECK(city.service_flags[2][2] == 0x00);
    CHECK(city.service_flags[3][3] == (0x02 | 0x80));
}

void test_service_apply_flags() {
    std::printf("test_service_apply_flags (square radius, OR-only, no clamping)\n");
    CityMap city;
    city.service_flags[40][40] = 0x01;  // pre-existing bit must survive an OR
    apply_flags(city, 40, 40, 1, 0x20);
    CHECK(city.service_flags[40][40] == 0x21);
    CHECK(city.service_flags[41][41] == 0x20);
    CHECK(city.service_flags[42][42] == 0x00);  // outside radius
}

void test_service_building_handlers() {
    std::printf("test_service_building_handlers (every handler parameter, transcribed from disassembly)\n");
    auto cov = [](const CityMap& c, int x, int y) { return static_cast<int>(c.land_value[y][x]); };

    // Forums (tiles 0xE0-0xE7): land value radius 2/3/4/5, flags radius
    // 6/8/10/12.
    for (int v = 1; v <= 4; ++v) {
        auto f = fresh();
        apply_forum(f->city, f->svc, 50, 50, static_cast<ForumTier>(v));
        int cr = v + 1, fr = 4 + 2 * v;
        CHECK(cov(f->city, 50 + cr, 50) == 1);
        CHECK(cov(f->city, 51 + cr, 50) == 0);
        CHECK((f->city.service_flags[50][50 + fr] & 0x20) != 0);
        CHECK((f->city.service_flags[50][51 + fr] & 0x20) == 0);
    }

    {  // Bath houses: nothing unless connected
        auto f = fresh();
        apply_bath_houses(f->city, f->svc, 50, 50);
        CHECK(f->city.land_value[50][50] == 0);
        CHECK(f->city.service_flags[50][50] == 0);
    }
    {  // ...then land value r2 and flags 0x04 r3
        auto f = fresh();
        f->city.operational_state[50][50] = 0x10;
        apply_bath_houses(f->city, f->svc, 50, 50);
        CHECK(cov(f->city, 52, 50) == 1);
        CHECK(cov(f->city, 53, 50) == 0);
        CHECK((f->city.service_flags[50][53] & 0x04) != 0);
        CHECK((f->city.service_flags[50][54] & 0x04) == 0);
    }
    {  // Oracle: land value +2 r8, unrest -2 r5, no flags
        auto f = fresh();
        apply_oracle(f->city, f->svc, 50, 50);
        CHECK(cov(f->city, 58, 50) == 2);
        CHECK(cov(f->city, 59, 50) == 0);
        CHECK(f->city.unrest[50][55] == -2);
        CHECK(f->city.unrest[50][56] == 0);
        CHECK(f->city.service_flags[50][50] == 0);
    }
    {  // School/Hospital: land value r3, flags 0x40 r4
        auto f = fresh();
        apply_school_or_hospital(f->city, f->svc, 50, 50);
        CHECK(cov(f->city, 53, 50) == 1);
        CHECK(cov(f->city, 54, 50) == 0);
        CHECK((f->city.service_flags[50][54] & 0x40) != 0);
        CHECK((f->city.service_flags[50][55] & 0x40) == 0);
    }
    {  // Prefecture: land value r2 at ceiling 8, flags 0x20 r4, unrest -2 r3
        auto f = fresh();
        apply_prefecture(f->city, f->svc, 50, 50);
        CHECK(cov(f->city, 52, 50) == 1);
        CHECK(cov(f->city, 53, 50) == 0);
        CHECK(f->svc.land_value_ceiling[50][52] == 8);
        CHECK((f->city.service_flags[50][54] & 0x20) != 0);
        CHECK((f->city.service_flags[50][55] & 0x20) == 0);
        CHECK(f->city.unrest[50][53] == -2);
        CHECK(f->city.unrest[50][54] == 0);
    }
    {  // Barracks: land value r3 at ceiling 5, unrest -3 r5, no flags at all
        auto f = fresh();
        apply_barracks(f->city, f->svc, 50, 50);
        CHECK(cov(f->city, 53, 50) == 1);
        CHECK(cov(f->city, 54, 50) == 0);
        CHECK(f->svc.land_value_ceiling[50][53] == 5);
        CHECK(f->city.unrest[50][55] == -3);
        CHECK(f->city.unrest[50][56] == 0);
        CHECK(f->city.service_flags[50][50] == 0);
    }
    {  // Theater: land value r3, flags 0x80 r4
        auto f = fresh();
        apply_theater(f->city, f->svc, 50, 50);
        CHECK(cov(f->city, 53, 50) == 1);
        CHECK(cov(f->city, 54, 50) == 0);
        CHECK((f->city.service_flags[50][54] & 0x80) != 0);
        CHECK((f->city.service_flags[50][55] & 0x80) == 0);
    }
    {  // Coliseum: land value r4, flags 0x80 r6
        auto f = fresh();
        apply_coliseum(f->city, f->svc, 50, 50);
        CHECK(cov(f->city, 54, 50) == 1);
        CHECK(cov(f->city, 55, 50) == 0);
        CHECK((f->city.service_flags[50][56] & 0x80) != 0);
        CHECK((f->city.service_flags[50][57] & 0x80) == 0);
    }
    {  // Hippodrome: land value r5, flags 0x80 r7
        auto f = fresh();
        apply_hippodrome(f->city, f->svc, 50, 50);
        CHECK(cov(f->city, 55, 50) == 1);
        CHECK(cov(f->city, 56, 50) == 0);
        CHECK((f->city.service_flags[50][57] & 0x80) != 0);
        CHECK((f->city.service_flags[50][58] & 0x80) == 0);
    }
    {  // Heavy industry: land value r4 at ceiling 2, no flags
        auto f = fresh();
        apply_heavy_industry(f->city, f->svc, 50, 50);
        CHECK(cov(f->city, 54, 50) == 1);
        CHECK(cov(f->city, 55, 50) == 0);
        CHECK(f->svc.land_value_ceiling[50][54] == 2);
        CHECK(f->city.service_flags[50][50] == 0);
    }
    {  // Market: land value r1 at ceiling 16, flags 0x08 r6
        auto f = fresh();
        apply_market(f->city, f->svc, 50, 50);
        CHECK(cov(f->city, 51, 50) == 1);
        CHECK(cov(f->city, 52, 50) == 0);
        CHECK(f->svc.land_value_ceiling[50][51] == 16);
        CHECK((f->city.service_flags[50][56] & 0x08) != 0);
        CHECK((f->city.service_flags[50][57] & 0x08) == 0);
    }
    {  // 0xF5/F6: land value r3 at ceiling 3
        auto f = fresh();
        apply_tile_f5_f6(f->city, f->svc, 50, 50);
        CHECK(cov(f->city, 53, 50) == 1);
        CHECK(cov(f->city, 54, 50) == 0);
        CHECK(f->svc.land_value_ceiling[50][53] == 3);
    }
    {  // 0x36-0x3B: nothing unless connected, then +1 r1
        auto f = fresh();
        apply_tile_36_3b(f->city, f->svc, 50, 50);
        CHECK(f->city.land_value[50][50] == 0);
        f->city.operational_state[50][50] = 0x10;
        apply_tile_36_3b(f->city, f->svc, 50, 50);
        CHECK(cov(f->city, 51, 50) == 1);
        CHECK(cov(f->city, 52, 50) == 0);
    }
    {  // 0x3C-0x3F: +1 r1 unconnected, +2 connected, and no unrest effect
        auto f = fresh();
        apply_tile_3c_3f(f->city, f->svc, 50, 50);
        CHECK(cov(f->city, 51, 50) == 1);
        CHECK(cov(f->city, 52, 50) == 0);
        CHECK(f->city.unrest[50][50] == 0);
        f->city.operational_state[50][50] = 0x10;
        apply_tile_3c_3f(f->city, f->svc, 50, 50);
        CHECK(f->city.land_value[50][50] == 3);
    }
    {  // 0x40: +2 unconnected, +3 connected
        auto f = fresh();
        apply_tile_40(f->city, f->svc, 50, 50);
        CHECK(f->city.land_value[50][50] == 2);
        f->city.operational_state[50][50] = 0x10;
        apply_tile_40(f->city, f->svc, 50, 50);
        CHECK(f->city.land_value[50][50] == 5);
    }
    {  // What the low ceilings are for: a heavy industry beside a temple caps
       // the temple's land value in their overlap at 2.
        auto f = fresh();
        for (int i = 0; i < 5; ++i) apply_forum(f->city, f->svc, 50, 50, ForumTier::Tier4);
        CHECK(f->city.land_value[50][50] == 5);  // alone, it accumulates
        apply_heavy_industry(f->city, f->svc, 52, 50);
        CHECK(f->city.land_value[50][50] == 2);  // capped inside industry's radius
        CHECK(f->city.land_value[50][45] == 5);  // untouched outside it
    }
    {  // 0x94/95: land value +1 r2 at ceiling 8, unrest -2 r2
        auto f = fresh();
        apply_tile_94_95(f->city, f->svc, 50, 50);
        CHECK(cov(f->city, 52, 50) == 1);
        CHECK(cov(f->city, 53, 50) == 0);
        CHECK(f->svc.land_value_ceiling[50][52] == 8);
        CHECK(f->city.unrest[50][52] == -2);
        CHECK(f->city.unrest[50][53] == 0);
    }
    {  // 0xA2/A3, 0xA7-B2: NEGATIVE land value, -2 r3 then -2 r1, ceiling 8. No
       // lower clamp, so the byte wraps -- real saves hold 254/255 near these.
        auto f = fresh();
        apply_tile_a2_b2(f->city, f->svc, 50, 50);
        CHECK(f->city.land_value[50][50] == 252);  // -4 within radius 1
        CHECK(f->city.land_value[50][52] == 254);  // -2 out to radius 3
        CHECK(f->city.land_value[50][53] == 254);
        CHECK(f->city.land_value[50][54] == 0);
        CHECK(f->svc.land_value_ceiling[50][53] == 8);
    }
    {  // 0xB9/BB/BC: land value +1 r2, only when C9D4.01 is set
        auto f = fresh();
        apply_tile_b9_bb_bc(f->city, f->svc, 50, 50);
        CHECK(f->city.land_value[50][50] == 0);
        f->city.service_flags[50][50] = 0x01;
        apply_tile_b9_bb_bc(f->city, f->svc, 50, 50);
        CHECK(cov(f->city, 52, 50) == 1);
        CHECK(cov(f->city, 53, 50) == 0);
    }
    {  // Temple stages 0xD8-DB: land value +1 r2, unrest -2 r2
        auto f = fresh();
        f->city.tile[50][50] = 0xD9;
        apply_temple_stage(f->city, f->svc, 50, 50);
        CHECK(cov(f->city, 52, 50) == 1);
        CHECK(cov(f->city, 53, 50) == 0);
        CHECK(f->city.unrest[50][52] == -2);
        CHECK(f->city.unrest[50][53] == 0);
    }
    {  // Temple stages 0xDC-DF: land value +1 r3, unrest -2 r3
        auto f = fresh();
        f->city.tile[50][50] = 0xDE;
        apply_temple_stage(f->city, f->svc, 50, 50);
        CHECK(cov(f->city, 53, 50) == 1);
        CHECK(cov(f->city, 54, 50) == 0);
        CHECK(f->city.unrest[50][53] == -2);
        CHECK(f->city.unrest[50][54] == 0);
    }
}

// dispatch_tile (Phase 5): the actual DS:153A tile-ID dispatcher, routing
// city.tile[y][x] to the handler above matching that exact ID.
void test_service_dispatch_tile() {
    std::printf("test_service_dispatch_tile (DS:153A dispatch, incl. the <=0x35 gate and housing tiers)\n");
    {  // A tile-0xE6 forum produces exactly apply_forum's tier-4 effect
        auto f = fresh();
        f->city.tile[50][50] = 0xE6;
        dispatch_tile(f->city, f->svc, 50, 50);
        CHECK((f->city.service_flags[50][62] & 0x20) != 0);  // radius 12
        CHECK(f->city.land_value[50][55] == 1);                // radius 5
    }
    {  // 0x36-0x3B keeps its connectivity gate through dispatch
        auto f = fresh();
        f->city.tile[10][10] = 0x38;
        dispatch_tile(f->city, f->svc, 10, 10);
        CHECK(f->city.land_value[10][10] == 0);
        f->city.operational_state[10][10] = 0x10;
        dispatch_tile(f->city, f->svc, 10, 10);
        CHECK(f->city.land_value[10][10] == 1);
    }
    {  // The engine's scan (0x2BBBB) never dispatches tiles <= 0x35, and it is
       // the only reader of DS:153A. So tile 0x00 -- whose table entry would
       // turn it into housing -- is inert, which is why 0x00 terrain sits
       // unchanged through a whole play session in real saves.
        auto f = fresh();
        f->city.tile[5][5] = 0x00;
        f->city.unrest[5][5] = 41;
        dispatch_tile(f->city, f->svc, 5, 5);
        CHECK(f->city.tile[5][5] == 0x00);
        f->city.tile[6][6] = 0x35;  // the boundary is skipped too
        f->city.operational_state[6][6] = 0x10;
        dispatch_tile(f->city, f->svc, 6, 6);
        CHECK(f->city.land_value[6][6] == 0);
    }
    {  // Housing tier 0xC8: base-1, radius 1, ceiling 4
        auto f = fresh();
        f->city.tile[20][20] = 0xC8;
        dispatch_tile(f->city, f->svc, 20, 20);
        CHECK(f->city.land_value[20][21] == 1);
        CHECK(f->city.land_value[20][22] == 0);
        CHECK(f->svc.land_value_ceiling[20][20] == 4);
    }
    {  // Housing tier 0xD7: base+2, radius 2, ceiling 31
        auto f = fresh();
        f->city.tile[20][20] = 0xD7;
        dispatch_tile(f->city, f->svc, 20, 20);
        CHECK(f->city.land_value[20][22] == 4);
        CHECK(f->city.land_value[20][23] == 0);
    }
    {  // The base really is a parameter (DS:0x6BF8)
        auto f = fresh();
        f->svc.housing_land_value_base = 5;
        f->city.tile[20][20] = 0xCA;  // base, radius 1, ceiling 8
        dispatch_tile(f->city, f->svc, 20, 20);
        CHECK(f->city.land_value[20][20] == 5);
    }
    {  // 0xF4 routes to the Market (flags 0x08)
        auto f = fresh();
        f->city.tile[30][30] = 0xF4;
        dispatch_tile(f->city, f->svc, 30, 30);
        CHECK((f->city.service_flags[30][36] & 0x08) != 0);
    }
    {  // 0xEF routes to the Barracks (no flags, unrest -3)
        auto f = fresh();
        f->city.tile[30][30] = 0xEF;
        dispatch_tile(f->city, f->svc, 30, 30);
        CHECK(f->city.service_flags[30][30] == 0);
        CHECK(f->city.unrest[30][35] == -3);
    }
    {  // 0xE9 and an id with no transcribed handler are no-ops
        auto f = fresh();
        f->city.tile[7][7] = 0xE9;
        dispatch_tile(f->city, f->svc, 7, 7);
        CHECK(f->city.service_flags[7][7] == 0);
        CHECK(f->city.land_value[7][7] == 0);
        f->city.tile[8][8] = 0x99;
        dispatch_tile(f->city, f->svc, 8, 8);
        CHECK(f->city.service_flags[8][8] == 0);
        CHECK(f->city.land_value[8][8] == 0);
    }
}

// systems::housing (Phase 4, Layer 3), transcribed from the disassembly:
// unrest_collapses (0x2DB49), the DS:1212 development handlers and the row
// pass (0x294CF), and the population table (3496:007E). Each handler case pins
// one transition exactly -- tiles, 7BB4 part indices and the column skip -- so a
// transcription slip fails loudly. Real-save checks: test_save_corpus_population.
void test_housing_unrest_collapses() {
    std::printf("test_housing_unrest_collapses (CAESAR_CITY_STATE_v5.md routine 0x2DB49)\n");
    CityMap city;
    city.unrest[10][10] = 41;
    city.land_value[10][10] = 5;
    city.operational_state[10][10] = 7;
    bool result = unrest_collapses(city, 10, 10, 40);
    CHECK(result == true);
    CHECK(city.tile[10][10] == 0xA7);
    CHECK(city.land_value[10][10] == 0);
    CHECK(city.operational_state[10][10] == 0);
    CHECK(city.unrest[10][10] == 0);

    // Strictly greater-than, per the doc ("if (lv > threshold)") -- exactly
    // at the threshold must NOT pass.
    CityMap city2;
    city2.unrest[5][5] = 40;
    bool result2 = unrest_collapses(city2, 5, 5, 40);
    CHECK(result2 == false);
    CHECK(city2.tile[5][5] == 0);  // untouched

    CityMap city3;
    city3.unrest[5][5] = -3;
    CHECK(unrest_collapses(city3, 5, 5, 40) == false);
    CHECK(city3.tile[5][5] == 0);
}

void test_housing_development() {
    std::printf("test_housing_development (DS:1212 handlers and row pass 0x294CF, exact writes)\n");
    const uint8_t all = 0x01 | 0x02 | 0x04 | 0x08 | 0x40 | 0x80;
    auto put = [](CityMap& c, int x, int y, uint8_t tile, int land_value, uint8_t flags) {
        c.tile[y][x] = tile;
        c.land_value[y][x] = static_cast<uint8_t>(land_value);
        c.service_flags[y][x] = flags;
    };
    auto T = [](const CityMap& c, int x, int y) { return static_cast<int>(c.tile[y][x]); };
    auto P = [](const CityMap& c, int x, int y) { return static_cast<int>(c.operational_state[y][x]); };
    auto at_pop = [](int units) {
        DevelopmentContext c;
        c.population_units = units;
        return c;
    };
    const DevelopmentContext none;

    {  // C8: land value below 0 -> open ground 0x1D; above 0 -> C9; exactly 0 -> stays
        auto f = fresh();
        put(f->city, 10, 10, 0xC8, -1, 0);
        put(f->city, 11, 10, 0xC8, 1, 0);
        put(f->city, 12, 10, 0xC8, 0, 0);
        CHECK(develop_building(f->city, 10, 10, 0, none) == 0);
        develop_building(f->city, 11, 10, 0, none);
        develop_building(f->city, 12, 10, 0, none);
        CHECK(T(f->city, 10, 10) == 0x1D);
        CHECK(T(f->city, 11, 10) == 0xC9);
        CHECK(T(f->city, 12, 10) == 0xC8);
    }
    {  // C8 with unrest above 20: unrest_collapses fires first
        auto f = fresh();
        put(f->city, 10, 10, 0xC8, 5, 0);
        f->city.unrest[10][10] = 21;
        develop_building(f->city, 10, 10, 0, none);
        CHECK(T(f->city, 10, 10) == 0xA7);
    }
    {  // C9 promotes only with water
        auto f = fresh();
        put(f->city, 10, 10, 0xC9, 2, 0);
        develop_building(f->city, 10, 10, 0, none);
        CHECK(T(f->city, 10, 10) == 0xC9);
        develop_building(f->city, 10, 10, 0x01, none);
        CHECK(T(f->city, 10, 10) == 0xCA);
    }
    {  // CB merges rightwards over open ground into a CC pair
        auto f = fresh();
        put(f->city, 10, 10, 0xCB, 5, 0x03);
        f->city.tile[10][11] = 0x20;
        CHECK(develop_building(f->city, 10, 10, 0x03, at_pop(25)) == 1);
        CHECK(T(f->city, 10, 10) == 0xCC && P(f->city, 10, 10) == 0);
        CHECK(T(f->city, 11, 10) == 0xCC && P(f->city, 11, 10) == 1);
    }
    {  // ...becomes a one-cell CF when the cell to its right is taken
        auto f = fresh();
        put(f->city, 10, 10, 0xCB, 5, 0x03);
        f->city.tile[10][11] = 0xF0;
        CHECK(develop_building(f->city, 10, 10, 0x03, at_pop(25)) == 0);
        CHECK(T(f->city, 10, 10) == 0xCF);
        CHECK(T(f->city, 11, 10) == 0xF0);
    }
    {  // ...and does nothing below the population gate
        auto f = fresh();
        put(f->city, 10, 10, 0xCB, 5, 0x03);
        f->city.tile[10][11] = 0x20;
        develop_building(f->city, 10, 10, 0x03, at_pop(24));
        CHECK(T(f->city, 10, 10) == 0xCB);
    }
    {  // CC demotion splits the pair into two independent CB houses
        auto f = fresh();
        put(f->city, 10, 10, 0xCC, 4, 0x03);
        f->city.tile[10][11] = 0xCC;
        f->city.operational_state[10][11] = 1;
        CHECK(develop_building(f->city, 10, 10, 0x03, none) == 1);
        CHECK(T(f->city, 10, 10) == 0xCB && P(f->city, 10, 10) == 0);
        CHECK(T(f->city, 11, 10) == 0xCB && P(f->city, 11, 10) == 0);
    }
    {  // CF -> D0 needs the market bit and 75 population units
        auto f = fresh();
        put(f->city, 10, 10, 0xCF, 7, 0x0B);
        develop_building(f->city, 10, 10, 0x0B, at_pop(74));
        CHECK(T(f->city, 10, 10) == 0xCF);
        develop_building(f->city, 10, 10, 0x0B, at_pop(75));
        CHECK(T(f->city, 10, 10) == 0xD0);
    }
    {  // D0 forms a pair by absorbing a neighbouring CF
        auto f = fresh();
        put(f->city, 10, 10, 0xD0, 8, 0x0F);
        f->city.tile[10][11] = 0xCF;
        CHECK(develop_building(f->city, 10, 10, 0x0F, at_pop(100)) == 1);
        CHECK(T(f->city, 10, 10) == 0xD1 && T(f->city, 11, 10) == 0xD1 && P(f->city, 11, 10) == 1);
    }
    {  // D4 grows into a 2x2 D5 over open ground below
        auto f = fresh();
        put(f->city, 10, 10, 0xD4, 19, all);
        f->city.tile[10][11] = 0xD4;
        f->city.operational_state[10][11] = 1;
        f->city.tile[11][10] = 0x20;
        f->city.tile[11][11] = 0x20;
        CHECK(develop_building(f->city, 10, 10, all, at_pop(200)) == 1);
        CHECK(T(f->city, 10, 10) == 0xD5 && P(f->city, 10, 10) == 0);
        CHECK(T(f->city, 11, 10) == 0xD5 && P(f->city, 11, 10) == 1);
        CHECK(T(f->city, 10, 11) == 0xD5 && P(f->city, 10, 11) == 4);
        CHECK(T(f->city, 11, 11) == 0xD5 && P(f->city, 11, 11) == 5);
    }
    {  // ...but not over a civic building
        auto f = fresh();
        put(f->city, 10, 10, 0xD4, 19, all);
        f->city.tile[11][10] = 0xF0;
        f->city.tile[11][11] = 0x20;
        CHECK(develop_building(f->city, 10, 10, all, at_pop(200)) == 0);
        CHECK(T(f->city, 10, 10) == 0xD4);
    }
    {  // D5 demotes into two stacked D4 pairs
        auto f = fresh();
        put(f->city, 10, 10, 0xD5, 18, all);
        CHECK(develop_building(f->city, 10, 10, all, none) == 1);
        CHECK(T(f->city, 10, 10) == 0xD4 && P(f->city, 11, 10) == 1);
        CHECK(T(f->city, 10, 11) == 0xD4 && P(f->city, 10, 11) == 0 && P(f->city, 11, 11) == 1);
    }
    {  // D6 grows into a 3x3 D7 and skips two columns
        auto f = fresh();
        put(f->city, 10, 10, 0xD6, 23, all);
        for (int y = 10; y < 13; ++y)
            for (int x = 10; x < 13; ++x)
                if (x > 11 || y > 11) f->city.tile[y][x] = 0x20;
        CHECK(develop_building(f->city, 10, 10, all, at_pop(250)) == 2);
        for (int y = 0; y < 3; ++y) {
            for (int x = 0; x < 3; ++x) {
                CHECK(T(f->city, 10 + x, 10 + y) == 0xD7);
                CHECK(P(f->city, 10 + x, 10 + y) == 4 * y + x);
            }
        }
    }
    {  // D7 demotion breaks the 3x3 into a D6 2x2, a D4 pair and three D0 singles
        auto f = fresh();
        put(f->city, 10, 10, 0xD7, 22, all);
        CHECK(develop_building(f->city, 10, 10, all, none) == 2);
        CHECK(T(f->city, 10, 10) == 0xD6 && T(f->city, 11, 11) == 0xD6 && P(f->city, 11, 11) == 5);
        CHECK(T(f->city, 12, 10) == 0xD0 && T(f->city, 12, 11) == 0xD0 && T(f->city, 12, 12) == 0xD0);
        CHECK(T(f->city, 10, 12) == 0xD4 && T(f->city, 11, 12) == 0xD4 && P(f->city, 11, 12) == 1);
    }
    {  // Temple stages: D8 -> D9 -> DA, growing downwards
        auto f = fresh();
        put(f->city, 10, 10, 0xD8, 3, 0);
        develop_building(f->city, 10, 10, 0, at_pop(15));
        CHECK(T(f->city, 10, 10) == 0xD9);
        f->city.land_value[10][10] = 6;
        f->city.tile[11][10] = 0x20;
        CHECK(develop_building(f->city, 10, 10, 0, at_pop(15)) == 0);
        CHECK(T(f->city, 10, 10) == 0xDA && T(f->city, 10, 11) == 0xDA && P(f->city, 10, 11) == 4);
    }
    {  // DA shrinks back, leaving open ground below
        auto f = fresh();
        put(f->city, 10, 10, 0xDA, 5, 0);
        f->city.tile[11][10] = 0xDA;
        f->city.operational_state[11][10] = 4;
        develop_building(f->city, 10, 10, 0, none);
        CHECK(T(f->city, 10, 10) == 0xD9 && T(f->city, 10, 11) == 0x1D && P(f->city, 10, 11) == 0);
    }
    {  // DC widens into a 2x2 DD
        auto f = fresh();
        put(f->city, 10, 10, 0xDC, 18, 0);
        f->city.tile[10][11] = 0x20;
        f->city.tile[11][11] = 0x20;
        CHECK(develop_building(f->city, 10, 10, 0, at_pop(75)) == 1);
        CHECK(T(f->city, 11, 11) == 0xDD && P(f->city, 11, 11) == 5);
    }
    {  // DE widens into a 3x2 DF; DF shrinks back with open ground on the right
        auto f = fresh();
        put(f->city, 10, 10, 0xDE, 24, 0);
        f->city.tile[10][12] = 0x20;
        f->city.tile[11][12] = 0x20;
        CHECK(develop_building(f->city, 10, 10, 0, at_pop(200)) == 1);
        CHECK(T(f->city, 12, 11) == 0xDF && P(f->city, 12, 11) == 6);
        f->city.land_value[10][10] = 23;
        CHECK(develop_building(f->city, 10, 10, 0, none) == 1);
        CHECK(T(f->city, 10, 10) == 0xDE && T(f->city, 12, 10) == 0x1D && T(f->city, 12, 11) == 0x1D);
    }
    {  // E8 grows into a 2x2 EA
        auto f = fresh();
        put(f->city, 10, 10, 0xE8, 13, 0x01);
        f->city.tile[10][11] = 0x20;
        f->city.tile[11][10] = 0x20;
        f->city.tile[11][11] = 0x20;
        CHECK(develop_building(f->city, 10, 10, 0x01, at_pop(40)) == 1);
        CHECK(T(f->city, 11, 11) == 0xEA && P(f->city, 11, 11) == 5);
    }
    {  // E8's connected bit (7BB4.10) simply records whether it has water
        auto f = fresh();
        put(f->city, 10, 10, 0xE8, 0, 0x01);
        develop_building(f->city, 10, 10, 0x01, none);
        CHECK((P(f->city, 10, 10) & 0x10) != 0);
        f->city.service_flags[10][10] = 0;
        develop_building(f->city, 10, 10, 0, none);
        CHECK((P(f->city, 10, 10) & 0x10) == 0);
    }
    {  // EA shrinks to two E8 on the top row, with open ground below
        auto f = fresh();
        put(f->city, 10, 10, 0xEA, 11, 0);
        CHECK(develop_building(f->city, 10, 10, 0, none) == 1);
        CHECK(T(f->city, 10, 10) == 0xE8 && T(f->city, 11, 10) == 0xE8 && P(f->city, 11, 10) == 0x40);
        CHECK(T(f->city, 10, 11) == 0x1D && T(f->city, 11, 11) == 0x1D);
    }
    {  // The row pass: unrest, fountains, anchors only, and column skipping
        auto f = fresh();
        CityMap& c = f->city;
        DevelopmentContext rc;
        rc.population_units = 60;
        rc.unrest_growth = 3;
        c.tile[5][0] = 0x20;
        c.unrest[5][0] = -5;  // below 0xC8: zeroed
        put(c, 1, 5, 0xC8, 0, 0x20);
        c.unrest[5][1] = 4;  // housing with C9D4.20: grows by 3
        put(c, 2, 5, 0xD7, 30, all);
        c.unrest[5][2] = 9;         // 0xD7 and above: zeroed
        put(c, 3, 5, 0xCC, 4, 0x03);   // this pair demotes...
        put(c, 4, 5, 0xCC, 2, 0x03);   // ...and its right half, now a CB that would demote, is skipped
        c.operational_state[5][4] = 1;
        put(c, 5, 5, 0xC9, 2, 0x01);   // a non-anchor cell is never developed
        c.operational_state[5][5] = 1;
        put(c, 6, 5, 0xB9, 11, 0x01);  // small fountain grows; watered -> BB
        put(c, 7, 5, 0xBB, 9, 0x00);   // big fountain shrinks; dry -> BA
        develop_row(c, 5, rc);
        CHECK(c.unrest[5][0] == 0);
        CHECK(c.unrest[5][1] == 7);
        CHECK(c.unrest[5][2] == 0);
        CHECK(c.tile[5][3] == 0xCB && c.tile[5][4] == 0xCB);
        CHECK(c.tile[5][5] == 0xC9);
        CHECK(c.tile[5][6] == 0xBB);
        CHECK(c.tile[5][7] == 0xBA);
    }
}

void test_housing_population() {
    std::printf("test_housing_population (units per cell from 3496:007E; population = 4 x units)\n");
    CHECK(kPopulationUnitsPerCell.size() == 16);
    CHECK(kPopulationUnitsPerCell[0] == 1 && kPopulationUnitsPerCell[6] == 6 && kPopulationUnitsPerCell[15] == 1);
    auto f = fresh();
    f->city.tile[0][0] = 0xC9;  // 1
    f->city.tile[0][1] = 0xCC;  // 3
    f->city.tile[0][2] = 0xCC;  // 3 -- a pair counts once per cell
    f->city.tile[1][0] = 0xD4;  // 3
    f->city.tile[1][1] = 0xE0;  // a temple: not housing
    CHECK(population_units(f->city) == 10);
    CHECK(population(f->city) == 40);
}

// systems::construction (Phase 5). kCommandNames is a transcription of a
// real, located table (docs/CAESAR_CONSTRUCTION_DISPATCH_FINDINGS.md
// section 1) -- this checks the transcription itself (structure/count/a
// few spot values), not the RE claim. See
// test_construction_command_table_corpus below for the actual golden
// check against real executable bytes.
void test_construction_command_table_fixtures() {
    std::printf("test_construction_command_table_fixtures (transcription sanity, no assets needed)\n");
    CHECK(kCommandNames.size() == static_cast<size_t>(kCommandCount));
    CHECK(kCommandCount == 34);
    CHECK(std::string(command_name(CommandId::NoAction)) == "No action");
    CHECK(std::string(command_name(CommandId::Road)) == "Road");
    CHECK(std::string(command_name(CommandId::ReservoirPipe)) == "Resevoir\\pipe");  // the original's own typo, verbatim
    CHECK(std::string(command_name(CommandId::Temple)) == "Temple");
    CHECK(std::string(command_name(CommandId::CohortGoHome)) == "Cohort Go Home");
    CHECK(static_cast<int>(CommandId::CohortGoHome) == 33);
    CHECK(std::string(kWorkshopGoodsNames[0]) == "Glass" && std::string(kWorkshopGoodsNames[7]) == "Spices");
    CHECK(kForumGradeCost[0] == 60 && kForumGradeCost[7] == 500);
}

// Golden-data check: decodes the real US-build CSR.EXE and confirms all 34
// command strings are present, in order, starting from the documented
// table base -- i.e. this is checking the *RE finding itself* against real
// bytes, not just the C++ transcription of it. Skips cleanly without
// GAIUS_TEST_ASSETS, same as every other corpus test.
//
// Deliberately does NOT assert a fixed per-entry byte stride: an earlier
// version of this test assumed a uniform 16-byte field width (based on
// the first 14 entries, which happen to all be exactly 16 bytes apart)
// and the golden check against real bytes caught it -- 8 of the 34
// entries are actually 17 bytes wide, not 16, so a formula-based offset
// is wrong for them. There's no null terminator or other in-band
// delimiter (checked -- zero 0x00 bytes across the whole table region),
// so the true field-width rule (if a single rule exists at all) isn't
// determined; searching for each string in sequence, rather than at a
// computed offset, is what's actually verified here.
void test_construction_command_table_corpus() {
    std::printf("test_construction_command_table_corpus (order + presence vs. real US-build CSR.EXE bytes)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    fs::path p = fs::path(dir) / "CSR.EXE";
    if (!fs::exists(p)) { skip("CSR.EXE not found under " + dir); return; }

    exepack::DecodeResult r = exepack::decode(p.string());
    std::string image(reinterpret_cast<const char*>(r.image.data()), r.image.size());
    constexpr size_t kTableBase = 0x7659D;

    size_t search_from = kTableBase;
    for (int i = 0; i < kCommandCount; ++i) {
        std::string name = command_name(static_cast<CommandId>(i));
        size_t found = image.find(name, search_from);
        CHECK(found != std::string::npos);
        if (found == std::string::npos) break;  // avoid a cascade of failures if one entry is genuinely wrong
        CHECK(found - search_from < 20);         // each entry should follow closely, not be found far downstream
        search_from = found + 1;
    }

    // The goods names, in index order, from their string table.
    size_t goods_from = 0x78F40;
    for (const char* goods : kWorkshopGoodsNames) {
        size_t found = image.find(goods, goods_from);
        CHECK(found != std::string::npos && found - goods_from < 40);
        if (found == std::string::npos) break;
        goods_from = found + 1;
    }
    // The forum grade costs at 3496:15A0.
    constexpr size_t kCosts = 0x34960 + 0x15A0;
    for (size_t i = 0; i < kForumGradeCost.size(); ++i) {
        CHECK(kCosts + 2 * i + 1 < image.size() &&
              (static_cast<uint8_t>(image[kCosts + 2 * i]) | (static_cast<uint8_t>(image[kCosts + 2 * i + 1]) << 8)) ==
                  kForumGradeCost[i]);
    }
}

// systems::construction placement (Phase 5). Every seed tile and footprint
// below is transcribed from the real per-command handlers reached through
// the DS:127C dispatch table -- see
// docs/CAESAR_CONSTRUCTION_DISPATCH_FINDINGS.md sections 13-14. These
// tests catch a transcription slip, same spirit as the C9D4 bit fixtures.
void test_construction_placement_specs() {
    std::printf("test_construction_placement_specs (seed tiles + footprints from the real handlers)\n");
    auto spec = [](CommandId id) { return placement_spec(id); };

    // Single-cell seeds.
    CHECK(spec(CommandId::Housing).kind == PlacementKind::SingleCell);
    CHECK(spec(CommandId::Housing).seed_tile == 0xC8);
    CHECK(spec(CommandId::Temple).seed_tile == 0xD8);
    CHECK(spec(CommandId::BathHouses).seed_tile == 0xE8);
    CHECK(spec(CommandId::Well).seed_tile == 0xB8);
    CHECK(spec(CommandId::Fountain).seed_tile == 0xBA);
    CHECK(spec(CommandId::Prefecture).seed_tile == 0xEE);

    // Multi-cell footprints -- note these are genuinely different sizes,
    // matching the manual's relative building scale (hippodrome largest).
    CHECK(spec(CommandId::Theater).kind == PlacementKind::MultiCell);
    CHECK(spec(CommandId::Theater).seed_tile == 0xF0);
    CHECK(spec(CommandId::Theater).width == 2 && spec(CommandId::Theater).height == 1);
    CHECK(spec(CommandId::Coliseum).width == 3 && spec(CommandId::Coliseum).height == 2);
    CHECK(spec(CommandId::Hippodrome).width == 4 && spec(CommandId::Hippodrome).height == 2);
    CHECK(spec(CommandId::Barracks).width == 3 && spec(CommandId::Barracks).height == 3);
    CHECK(spec(CommandId::HeavyIndustry).width == 4 && spec(CommandId::HeavyIndustry).height == 4);
    CHECK(spec(CommandId::Hospital).seed_tile == 0xED && spec(CommandId::Hospital).width == 2);
    CHECK(spec(CommandId::School).seed_tile == 0xEC);
    CHECK(spec(CommandId::Oracle).seed_tile == 0xEB);

    // Forum/Workshop: footprint known, seed selected per variant at
    // runtime -- must NOT claim a seed tile.
    CHECK(spec(CommandId::Forum).kind == PlacementKind::VariantSelected);
    CHECK(spec(CommandId::Forum).width == 4 && spec(CommandId::Forum).height == 4);
    CHECK(spec(CommandId::Workshop).kind == PlacementKind::VariantSelected);

    // Drag-based auto-tiling -- mechanism not implementable yet, must not
    // be given a fabricated seed.
    CHECK(spec(CommandId::Road).kind == PlacementKind::DragAutoTiled);
    CHECK(spec(CommandId::Wall).kind == PlacementKind::DragAutoTiled);

    // Pure UI/mode actions place nothing.
    CHECK(spec(CommandId::NoAction).kind == PlacementKind::NonPlacing);
    CHECK(spec(CommandId::Maps).kind == PlacementKind::NonPlacing);
    CHECK(spec(CommandId::GoToProvince).kind == PlacementKind::NonPlacing);
}

void test_construction_place() {
    std::printf("test_construction_place (terrain gate 0x1D..0x35, footprint writes, 7BB4 part index)\n");
    // Fill a patch with buildable terrain; leave the rest at 0x00 (not buildable).
    CityMap city;
    for (int y = 10; y < 30; ++y)
        for (int x = 10; x < 30; ++x) city.tile[y][x] = 0x20;  // inside 0x1D..0x35

    // Single-cell: Temple seeds 0xD8 and clears 7BB4.
    city.operational_state[12][12] = 0xFF;
    CHECK(can_place(city, CommandId::Temple, 12, 12));
    CHECK(place(city, CommandId::Temple, 12, 12));
    CHECK(city.tile[12][12] == 0xD8);
    CHECK(city.operational_state[12][12] == 0);

    // The seed tile itself is NOT buildable terrain, so you can't build on top of it.
    CHECK(can_place(city, CommandId::Temple, 12, 12) == false);
    CHECK(place(city, CommandId::Temple, 12, 12) == false);

    // Multi-cell: Coliseum is 3 wide x 2 tall -- exactly 6 cells written.
    CHECK(place(city, CommandId::Coliseum, 20, 20));
    for (int y = 20; y < 22; ++y)
        for (int x = 20; x < 23; ++x) CHECK(city.tile[y][x] == 0xF1);
    CHECK(city.tile[20][23] == 0x20);  // one past the width -- untouched
    CHECK(city.tile[22][20] == 0x20);  // one past the height -- untouched
    // Each footprint cell records its part index, 4*dy + dx (engine routine 0x1232E).
    for (int y = 20; y < 22; ++y)
        for (int x = 20; x < 23; ++x) CHECK(city.operational_state[y][x] == 4 * (y - 20) + (x - 20));

    // Terrain gate: a footprint that overlaps non-buildable ground is rejected
    // wholesale, and must not partially write.
    CityMap city2;
    for (int y = 5; y < 8; ++y)
        for (int x = 5; x < 8; ++x) city2.tile[y][x] = 0x20;
    city2.tile[5][6] = 0x00;  // one bad cell inside a 2x2 at (5,5)
    CHECK(can_place(city2, CommandId::Hospital, 5, 5) == false);
    CHECK(place(city2, CommandId::Hospital, 5, 5) == false);
    CHECK(city2.tile[5][5] == 0x20);  // nothing written

    // Grid bounds: a 4-wide building at the right edge must be rejected.
    CityMap city3;
    for (int y = 0; y < 100; ++y)
        for (int x = 0; x < 100; ++x) city3.tile[y][x] = 0x20;
    CHECK(can_place(city3, CommandId::Hippodrome, 96, 50));           // occupies 96..99 -- the last legal spot
    CHECK(can_place(city3, CommandId::Hippodrome, 97, 50) == false);  // would need cell 100

    // Non-placing and drag-based commands never place.
    CHECK(place(city3, CommandId::Maps, 50, 50) == false);
    CHECK(place(city3, CommandId::Road, 50, 50) == false);
    CHECK(place(city3, CommandId::Forum, 50, 50) == false);  // VariantSelected: seed unknown, must refuse
}

// The full pipeline, end to end: a construction command seeds a tile, and
// the simulation dispatcher then recognises that tile's grown form.
void test_construction_to_simulation_pipeline() {
    std::printf("test_construction_to_simulation_pipeline (place -> seed tile -> dispatch_tile)\n");
    auto f = fresh();
    CityMap& city = f->city;
    for (int y = 40; y < 60; ++y)
        for (int x = 40; x < 60; ++x) city.tile[y][x] = 0x20;

    // Theater seeds 0xF0, which is exactly the tile DS:153A routes to the
    // theater simulation handler -- so placing it makes dispatch_tile do
    // theater work at that cell with no further wiring.
    CHECK(place(city, CommandId::Theater, 50, 50));
    CHECK(city.tile[50][50] == 0xF0);
    dispatch_tile(city, f->svc, 50, 50);
    CHECK((city.service_flags[50][54] & 0x80) != 0);  // entertainment flag, radius 4
    CHECK(city.land_value[50][53] == 1);                 // land value radius 3
}

void test_p32_expand_math() {
    std::printf("test_p32_expand_math\n");
    // Two packed colors: value 0x0000 (all nibbles 0) and 0x0FFF is invalid
    // (16 bits total; layout is R=bits0-3, unused=4-7, B=8-11, G=12-15).
    // Build: color0 = R=0xF,unused=0,B=0,G=0 -> pure red at max.
    //        color1 = R=0,unused=0,B=0xF,G=0xF -> full blue+green (cyan).
    std::vector<uint8_t> buf(64, 0);
    uint16_t c0 = 0x000F;  // R=0xF
    uint16_t c1 = 0xF000;  // G=0xF (bits12-15), B=0
    uint16_t c2 = 0x0F00;  // B=0xF (bits8-11), G=0
    buf[0] = c0 & 0xFF; buf[1] = (c0 >> 8) & 0xFF;
    buf[2] = c1 & 0xFF; buf[3] = (c1 >> 8) & 0xFF;
    buf[4] = c2 & 0xFF; buf[5] = (c2 >> 8) & 0xFF;

    std::string tmp = (fs::temp_directory_path() / "gaius_test.p32").string();
    { std::ofstream out(tmp, std::ios::binary); out.write(reinterpret_cast<char*>(buf.data()), buf.size()); }

    // A full nibble is DAC 60 (15 * 4), which widens to 243 -- not 255.
    Palette pal = p32::load(tmp);
    CHECK(pal.filled_count == 32);
    CHECK(pal.colors[0].r == 243 && pal.colors[0].g == 0 && pal.colors[0].b == 0);
    CHECK(pal.colors[1].r == 0 && pal.colors[1].g == 243 && pal.colors[1].b == 0);
    CHECK(pal.colors[2].r == 0 && pal.colors[2].g == 0 && pal.colors[2].b == 243);
    fs::remove(tmp);
}

void test_pal256_expand_math() {
    std::printf("test_pal256_expand_math\n");
    std::vector<uint8_t> buf(768, 0);
    // color0 = (63,0,0) -> should expand to (255,0,0) since (63<<2)|(63>>4) = 252|3 = 255
    buf[0] = 63; buf[1] = 0; buf[2] = 0;
    // color1 = (0,32,16)
    buf[3] = 0; buf[4] = 32; buf[5] = 16;

    std::string tmp = (fs::temp_directory_path() / "gaius_test.256").string();
    { std::ofstream out(tmp, std::ios::binary); out.write(reinterpret_cast<char*>(buf.data()), buf.size()); }

    Palette pal = pal256::load(tmp);
    CHECK(pal.filled_count == 256);
    CHECK(pal.colors[0].r == 255 && pal.colors[0].g == 0 && pal.colors[0].b == 0);
    uint8_t expected_g = static_cast<uint8_t>((32 << 2) | (32 >> 4));
    uint8_t expected_b = static_cast<uint8_t>((16 << 2) | (16 >> 4));
    CHECK(pal.colors[1].g == expected_g);
    CHECK(pal.colors[1].b == expected_b);

    // A channel byte above 63 isn't a 6-bit DAC value: rejected, not masked.
    buf[767] = 64;
    { std::ofstream out(tmp, std::ios::binary); out.write(reinterpret_cast<char*>(buf.data()), buf.size()); }
    bool threw = false;
    try {
        pal256::load(tmp);
    } catch (const FormatError&) {
        threw = true;
    }
    CHECK(threw);
    fs::remove(tmp);
}

void test_pl8_synthetic() {
    std::printf("test_pl8_synthetic\n");
    // header: unknown_a=0, frame_count=2
    // frame0: pixel_offset=20 (BE), w=4, h=2, x=0, y=0 -> 8 pixel bytes at offset 20
    // frame1: pixel_offset=28 (BE), w=4, h=1, x=5, y=7 -> 4 pixel bytes at offset 28
    // Pixels are stored as four streams (see formats/pl8/pl8.hpp): row-major
    // pixel i is entry i/4 of stream i%4.
    std::vector<uint8_t> buf;
    auto push_u16le = [&](uint16_t v) { buf.push_back(v & 0xFF); buf.push_back((v >> 8) & 0xFF); };
    auto push_u16be = [&](uint16_t v) { buf.push_back((v >> 8) & 0xFF); buf.push_back(v & 0xFF); };
    auto write = [&](const std::string& path) {
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<char*>(buf.data()), buf.size());
    };

    push_u16le(0);   // unknown_a
    push_u16le(2);   // frame_count

    push_u16be(20); buf.push_back(4); buf.push_back(2); push_u16le(0); push_u16le(0);   // frame0 descriptor
    push_u16be(28); buf.push_back(4); buf.push_back(1); push_u16le(5); push_u16le(7);   // frame1 descriptor

    while (buf.size() < 20) buf.push_back(0xAA);  // padding up to pixel_offset 20
    // frame0, image rows {1,2,3,4} / {5,6,7,8}: streams {1,5} {2,6} {3,7} {4,8}
    buf.insert(buf.end(), {1, 5, 2, 6, 3, 7, 4, 8});
    // frame1, 4x1: one entry per stream, so stored order equals image order
    buf.insert(buf.end(), {55, 66, 77, 88});

    std::string tmp = (fs::temp_directory_path() / "gaius_test.pl8").string();
    write(tmp);

    PL8Sheet sheet = pl8::load(tmp);
    CHECK(sheet.frames.size() == 2);
    if (sheet.frames.size() == 2) {
        CHECK(sheet.frames[0].width == 4 && sheet.frames[0].height == 2);
        CHECK(sheet.frames[0].x == 0 && sheet.frames[0].y == 0);
        CHECK((sheet.frames[0].pixels == std::vector<uint8_t>{1, 2, 3, 4, 5, 6, 7, 8}));

        CHECK(sheet.frames[1].width == 4 && sheet.frames[1].height == 1);
        CHECK(sheet.frames[1].x == 5 && sheet.frames[1].y == 7);
        CHECK((sheet.frames[1].pixels == std::vector<uint8_t>{55, 66, 77, 88}));
    }

    // A frame whose width isn't a multiple of 4 can't be split into planes:
    // rejected, not guessed (no shipped frame has one).
    buf[14] = 2;  // frame1's width byte
    buf[15] = 2;  // and height: now 2x2, still 4 pixels but only 2 wide
    write(tmp);
    bool threw = false;
    try {
        pl8::load(tmp);
    } catch (const FormatError&) {
        threw = true;
    }
    CHECK(threw);
    fs::remove(tmp);
}

void test_format_errors_are_thrown_not_swallowed() {
    std::printf("test_format_errors_are_thrown_not_swallowed\n");
    bool threw = false;
    try {
        p32::load("/nonexistent/path/does/not/exist.p32");
    } catch (const FormatError&) {
        threw = true;
    }
    CHECK(threw);
}

// ---------------------------------------------------------------------
// Corpus tests — require GAIUS_TEST_ASSETS, skip otherwise.
// ---------------------------------------------------------------------

void test_empire2_corpus_roundtrip() {
    std::printf("test_empire2_corpus_roundtrip (all supplied EMPIRE2.0xx)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }

    int found = 0;
    for (int i = 0; i <= 49; ++i) {
        char name[32];
        std::snprintf(name, sizeof(name), "EMPIRE2.%03d", i);
        fs::path p = fs::path(dir) / name;
        if (!fs::exists(p)) continue;
        ++found;

        std::vector<uint8_t> original = read_whole_file(p.string());
        CHECK(original.size() == empire2::kFileSize);

        empire2::EmpireMap map = empire2::load(p.string());
        std::string tmp_out = (fs::temp_directory_path() / (std::string(name) + ".roundtrip")).string();
        empire2::save(map, tmp_out);
        std::vector<uint8_t> roundtripped = read_whole_file(tmp_out);

        CHECK(roundtripped == original);
        fs::remove(tmp_out);
    }
    std::printf("  (%d/50 EMPIRE2 files found under %s)\n", found, dir.c_str());
    CHECK(found > 0);
}

void test_vpx_golden_image() {
    std::printf("test_vpx_golden_image (EMAP2.VPX + EMAP2.P32 vs EMAP2_decoded.png)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }

    fs::path vpx_path = fs::path(dir) / "EMAP2.VPX";
    fs::path p32_path = fs::path(dir) / "EMAP2.P32";
    fs::path ref_path = fs::path(dir) / "EMAP2_decoded.png";

    if (!fs::exists(vpx_path) || !fs::exists(p32_path) || !fs::exists(ref_path)) {
        skip("EMAP2.VPX / EMAP2.P32 / EMAP2_decoded.png not all found under " + dir);
        return;
    }

    vpx::DecodeResult result = vpx::decode(vpx_path.string());
    Palette pal = p32::load(p32_path.string());
    CHECK(result.image.width == 320 && result.image.height == 200);
    for (const auto& h : result.headers) CHECK(h.decoded_size == vpx::kPlaneSize);

    int ref_w, ref_h, ref_channels;
    unsigned char* ref_pixels = stbi_load(ref_path.string().c_str(), &ref_w, &ref_h, &ref_channels, 3);
    CHECK(ref_pixels != nullptr);
    if (!ref_pixels) return;

    CHECK(ref_w == result.image.width);
    CHECK(ref_h == result.image.height);

    // EMAP2_decoded.png was generated by a tool that widened nibbles as n * 17,
    // not the game's n * 4 (see formats/p32/p32.hpp), so compare nibbles: it
    // still pins the VPX decode and the P32 channel layout exactly.
    auto nibble = [](uint8_t ours) { return (ours >> 2) / 4; };
    size_t mismatches = 0;
    size_t total = static_cast<size_t>(result.image.width) * result.image.height;
    for (size_t i = 0; i < total; ++i) {
        uint8_t idx = result.image.pixels[i];
        RGB c = pal.colors[idx];
        if (nibble(c.r) != ref_pixels[i * 3 + 0] / 17 || nibble(c.g) != ref_pixels[i * 3 + 1] / 17 ||
            nibble(c.b) != ref_pixels[i * 3 + 2] / 17) {
            ++mismatches;
        }
    }
    stbi_image_free(ref_pixels);

    std::printf("  pixel mismatches vs EMAP2_decoded.png (nibble level): %zu / %zu\n", mismatches, total);
    CHECK(mismatches == 0);

    // And against the running game: a DOSBox screenshot of the map screen, at
    // 6-bit DAC level. The game draws province markers and a status line over
    // the map inside x 79..237, y 86..196; everywhere else must match exactly.
    fs::path shot_path = fs::path(dir) / "gaius_test_screens" / "7489888-caesar-dos-map.png";
    if (!fs::exists(shot_path)) {
        skip("map screenshot not found under " + dir + "/gaius_test_screens");
        return;
    }
    int sw, sh, sc;
    unsigned char* shot = stbi_load(shot_path.string().c_str(), &sw, &sh, &sc, 3);
    CHECK(shot != nullptr && sw == 320 && sh == 200);
    if (!shot) return;
    size_t outside = 0, outside_bad = 0, inside_bad = 0;
    for (int y = 0; y < 200; ++y) {
        for (int x = 0; x < 320; ++x) {
            const RGB c = pal.colors[result.image.pixels[static_cast<size_t>(y) * 320 + x]];
            const unsigned char* s = shot + (y * 320 + x) * 3;
            const bool same = (c.r >> 2) == (s[0] >> 2) && (c.g >> 2) == (s[1] >> 2) && (c.b >> 2) == (s[2] >> 2);
            const bool overlay = x >= 79 && x <= 237 && y >= 86 && y <= 196;
            if (overlay) {
                inside_bad += !same;
            } else {
                ++outside;
                outside_bad += !same;
            }
        }
    }
    stbi_image_free(shot);
    std::printf("  vs map screenshot (6-bit): %zu / %zu mismatches outside the overlay, %zu inside it\n", outside_bad,
                outside, inside_bad);
    CHECK(outside_bad == 0);
}

// .256 against real files. There's no independent golden image for a
// .256-paired picture, so this checks the decoder against the one palette
// format that has one: PANEL1 and SHADE ship as both .256 and .P32 (proven by
// test_vpx_golden_image). Compared at 6-bit DAC level -- a .P32 nibble times 4
// -- since that's what the VGA card receives.
void test_pal256_corpus() {
    std::printf("test_pal256_corpus (all .256 files; PANEL1/SHADE vs .P32; PANEL1.VPX through both)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }

    int found = 0;
    for (const char* name : {"IMPRLOGO", "NEWFORUM", "PANEL1", "ROME1", "SHADE", "TEMPLE", "TITLE3", "WAR2"}) {
        fs::path p = fs::path(dir) / (std::string(name) + ".256");
        if (!fs::exists(p)) continue;
        ++found;
        bool loaded = true;
        try {
            CHECK(pal256::load(p.string()).filled_count == 256);
        } catch (const FormatError& e) {
            std::fprintf(stderr, "  %s\n", e.what());
            loaded = false;
        }
        CHECK(loaded);
    }
    std::printf("  (%d/8 .256 files found)\n", found);
    CHECK(found > 0);

    // Both decoders widen the same 6-bit DAC value the same way, so >> 2
    // recovers it for either.
    auto dac6 = [](const RGB& c) { return std::array<int, 3>{c.r >> 2, c.g >> 2, c.b >> 2}; };
    auto p32_dac6 = dac6;

    // PANEL1: all 32 entries agree. SHADE: entries 0-19 agree; 20-31 are a
    // different colour ramp in each file.
    for (const auto& [name, agree] : {std::pair<const char*, int>{"PANEL1", 32}, {"SHADE", 20}}) {
        fs::path p256 = fs::path(dir) / (std::string(name) + ".256");
        fs::path p32p = fs::path(dir) / (std::string(name) + ".P32");
        if (!fs::exists(p256) || !fs::exists(p32p)) continue;
        Palette a = pal256::load(p256.string());
        Palette b = p32::load(p32p.string());
        int same = 0;
        for (int i = 0; i < agree; ++i) same += dac6(a.colors[i]) == p32_dac6(b.colors[i]);
        std::printf("  %s: %d/%d entries match the .P32\n", name, same, agree);
        CHECK(same == agree);
    }

    // PANEL1.VPX, the real bottom control panel, rendered through both palettes.
    fs::path vpx_path = fs::path(dir) / "PANEL1.VPX";
    if (fs::exists(vpx_path) && fs::exists(fs::path(dir) / "PANEL1.P32") && fs::exists(fs::path(dir) / "PANEL1.256")) {
        vpx::DecodeResult img = vpx::decode(vpx_path.string());
        Palette a = pal256::load((fs::path(dir) / "PANEL1.256").string());
        Palette b = p32::load((fs::path(dir) / "PANEL1.P32").string());
        size_t total = static_cast<size_t>(img.image.width) * img.image.height, mismatches = 0;
        for (size_t i = 0; i < total; ++i) {
            const uint8_t idx = img.image.pixels[i];
            if (idx >= 32 || dac6(a.colors[idx]) != p32_dac6(b.colors[idx])) ++mismatches;
        }
        std::printf("  PANEL1.VPX pixel mismatches, .256 vs .P32: %zu / %zu\n", mismatches, total);
        CHECK(mismatches == 0);
    }
}

// formats::pl8::load_pl1: PL8's container with 1 bit per pixel, a row per
// ceil(width / 8) bytes, most significant bit first.
void test_pl1_synthetic() {
    std::printf("test_pl1_synthetic (1 bit per pixel frames)\n");
    std::vector<uint8_t> buf = {61, 0, 2, 0};
    auto desc = [&](uint16_t off, uint8_t w, uint8_t h) {
        buf.insert(buf.end(), {static_cast<uint8_t>(off >> 8), static_cast<uint8_t>(off & 0xFF), w, h, 0, 0, 0, 0});
    };
    desc(20, 8, 2);
    desc(22, 10, 1);
    buf.insert(buf.end(), {0x80, 0x01, 0xFF, 0xC0});
    std::string tmp = (fs::temp_directory_path() / "gaius_test.pl1").string();
    { std::ofstream out(tmp, std::ios::binary); out.write(reinterpret_cast<char*>(buf.data()), buf.size()); }
    const auto sheet = pl8::load_pl1(tmp);
    CHECK(sheet.frames.size() == 2);
    if (sheet.frames.size() == 2) {
        const auto& a = sheet.frames[0];
        CHECK(a.pixels.size() == 16 && a.pixels[0] == 1 && a.pixels[7] == 0 && a.pixels[8] == 0 && a.pixels[15] == 1);
        const auto& b = sheet.frames[1];  // 10 wide: two bytes a row
        CHECK(b.pixels.size() == 10 && b.pixels[7] == 1 && b.pixels[8] == 1 && b.pixels[9] == 1);
    }
    fs::remove(tmp);
}

// MINIFONT.PL1 as 1 bit per pixel: clean glyphs, through the DS:0F64 table.
void test_minifont_corpus() {
    std::printf("test_minifont_corpus (MINIFONT.PL1 glyphs)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    if (!fs::exists(fs::path(dir) / "MINIFONT.PL1")) { skip("MINIFONT.PL1 not found"); return; }
    const auto font = gaius::ui::load_mini_font(dir, gaius::formats::RGB{255, 255, 255});
    CHECK(font.sheet.frames.size() == 72);
    auto row = [&](char c, int y) {
        std::string s;
        const int f = gaius::ui::game_glyph_frame(c);
        if (f < 0 || f >= static_cast<int>(font.sheet.frames.size())) return s;
        const auto& g = font.sheet.frames[static_cast<size_t>(f)];
        for (int x = 0; x < g.width; ++x) s += g.pixels[static_cast<size_t>(y) * g.width + x] ? '#' : '.';
        return s;
    };
    CHECK(row('A', 0) == ".###...." && row('A', 2) == "#####...");
    CHECK(row('a', 0) == row('A', 0));  // lower case folds onto the capitals
    CHECK(row('0', 1) == "#..##..." && row('7', 0) == "#####...");
    CHECK(row('-', 2) == "#####..." && row('-', 0) == "........");
    CHECK(gaius::ui::game_text_width("ABC", 1, font) == 18);
}

void test_pl8_corpus_sanity() {
    std::printf("test_pl8_corpus_sanity (HOUSES.PL8 documented worked example)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }

    fs::path p = fs::path(dir) / "HOUSES.PL8";
    if (!fs::exists(p)) { skip("HOUSES.PL8 not found under " + dir); return; }

    PL8Sheet sheet = pl8::load(p.string());
    // Per CAESAR_REVERSE_ENGINEERING_COMPLETE.md section 8.1:
    // 50 frames, frame 0 = offset 0x0194, w=16, h=16, x=0, y=0.
    CHECK(sheet.frames.size() == 50);
    if (!sheet.frames.empty()) {
        CHECK(sheet.frames[0].width == 16);
        CHECK(sheet.frames[0].height == 16);
        CHECK(sheet.frames[0].x == 0);
        CHECK(sheet.frames[0].y == 0);
        CHECK(!sheet.frames[0].pixels.empty());
    }
    // New finding (see formats/pl8/pl8.hpp): frames 44-49 are trailing
    // placeholders with no real pixel data (pixel_offset sits at EOF).
    if (sheet.frames.size() == 50) {
        for (int i = 44; i <= 49; ++i) CHECK(sheet.frames[i].pixels.empty());
        for (int i = 0; i <= 43; ++i) CHECK(!sheet.frames[i].pixels.empty());
    }
}

// Sprites and palette against the running game. DOSBox screenshots of the city
// view (320x200, from a real play session) live in
// GAIUS_TEST_ASSETS/gaius_test_screens/, never in the repo. Each case is a PL8
// frame found verbatim in a screenshot, drawn with SHADE.256 -- the palette
// the city view runs with (the screenshots' own palettes equal it in all 256
// entries). Compared at 6-bit DAC level, since screenshot tools differ in how
// they widen 6-bit colour to 8-bit.
void test_pl8_matches_real_screenshots() {
    std::printf("test_pl8_matches_real_screenshots (PL8 frames + SHADE.256 vs DOSBox captures)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    const fs::path screens = fs::path(dir) / "gaius_test_screens";
    const fs::path shade = fs::path(dir) / "SHADE.256";
    if (!fs::exists(screens) || !fs::exists(shade)) {
        skip("gaius_test_screens/ or SHADE.256 not found under " + dir);
        return;
    }
    const Palette pal = pal256::load(shade.string());

    struct Case {
        const char* sheet;
        int frame;
        const char* screenshot;
        int x, y;
    };
    const Case cases[] = {
        {"HOUSES.PL8", 1, "2049596-caesar-dos-main-game-screen.png", 144, 48},
        {"FIXTS.PL8", 55, "2049596-caesar-dos-main-game-screen.png", 32, 16},
        {"HOUSES2.PL8", 4, "2053010-caesar-dos-building-your-city.png", 64, 64},
    };
    for (const Case& c : cases) {
        const fs::path sheet_path = fs::path(dir) / c.sheet;
        const fs::path shot_path = screens / c.screenshot;
        if (!fs::exists(sheet_path) || !fs::exists(shot_path)) {
            skip(std::string(c.sheet) + " or " + c.screenshot + " not found");
            continue;
        }
        const PL8Sheet sheet = pl8::load(sheet_path.string());
        CHECK(c.frame < static_cast<int>(sheet.frames.size()));
        if (c.frame >= static_cast<int>(sheet.frames.size())) continue;
        const PL8Frame& fr = sheet.frames[c.frame];

        int w, h, channels;
        unsigned char* shot = stbi_load(shot_path.string().c_str(), &w, &h, &channels, 3);
        CHECK(shot != nullptr && w == 320 && h == 200);
        if (!shot) continue;
        CHECK(c.x + fr.width <= w && c.y + fr.height <= h);

        int mismatches = 0;
        for (int y = 0; y < fr.height; ++y) {
            for (int x = 0; x < fr.width; ++x) {
                const RGB col = pal.colors[fr.pixels[static_cast<size_t>(y) * fr.width + x]];
                const unsigned char* s = shot + ((c.y + y) * w + (c.x + x)) * 3;
                if ((col.r >> 2) != (s[0] >> 2) || (col.g >> 2) != (s[1] >> 2) || (col.b >> 2) != (s[2] >> 2)) ++mismatches;
            }
        }
        stbi_image_free(shot);
        std::printf("  %s frame %d (%dx%d) at (%d,%d): %d mismatched pixels\n", c.sheet, c.frame, fr.width, fr.height,
                    c.x, c.y, mismatches);
        CHECK(mismatches == 0);
    }
}

// Real save files -- the first this project has ever had (2026-09-12): four
// saves of one city from a single play session in the US build. They live in
// GAIUS_TEST_ASSETS/gaius_test_saves/ rather than the game's own directory, so
// playing the original again can't silently overwrite a fixture.
//
// Two things are checked here that no synthetic buffer could ever prove:
//
//  1. model::load -> model::serialize is byte-identical against saves the
//     ORIGINAL ENGINE wrote. Phase 2's round trip was previously proven only
//     against bytes this project made up.
//
//  2. systems::construction's footprints -- transcribed from the executable's
//     placement handlers in Phase 5 -- match what the real game actually wrote
//     into the tile grid. In CAESARUX.SAV, every connected component of each
//     building's seed tile must be a full rectangle of exactly its spec's
//     width x height, read row-major. That also confirms the row-major grid
//     layout the model and viewer have assumed since Phase 1: the Hippodrome
//     (4x2) and Coliseum (3x2) are non-square, so a column-major reading
//     would show them transposed.
//
// Golden against these specific fixtures, the same way test_exepack_golden_
// decode is golden against the analyzed US-build CSR.EXE.
// The drag-built commands on small synthetic grids, against the lifted
// handlers (findings section 18).
void test_construction_drag_rules() {
    std::printf("test_construction_drag_rules (Road/Wall/Plaza/Clear Area handlers)\n");
    using namespace gaius::systems::construction;
    auto f = fresh();
    for (auto& row : f->city.tile) row.fill(0x1D);
    DragState drag;

    // A lone road piece, then one to its east: both horizontal.
    f->city.operational_state[10][10] = 0x0F;
    CHECK(place_road(f->city, drag, 10, 10));
    CHECK(f->city.tile[10][10] == 0x37);
    CHECK(f->city.operational_state[10][10] == 0);
    CHECK(place_road(f->city, drag, 11, 10));
    CHECK(f->city.tile[10][11] == 0x37 && f->city.tile[10][10] == 0x37);

    // A road south of a lone piece turns both vertical.
    CHECK(place_road(f->city, drag, 30, 30));
    CHECK(place_road(f->city, drag, 30, 31));
    CHECK(f->city.tile[31][30] == 0x36 && f->city.tile[30][30] == 0x36);

    // Refused: below the buildable range.
    f->city.tile[40][40] = 0x10;
    CHECK(!place_road(f->city, drag, 40, 40));

    // A road over water builds a crossing.
    f->city.tile[50][50] = 0x4A;
    CHECK(place_road(f->city, drag, 50, 50));
    CHECK(f->city.tile[50][50] == 0x82);

    // A wall across a vertical road makes a gate; walls tile like roads.
    CHECK(place_wall(f->city, drag, 30, 30));
    CHECK(f->city.tile[30][30] == 0x94);
    CHECK(place_wall(f->city, drag, 60, 60));
    CHECK(f->city.tile[60][60] == 0x92);

    // Plaza paves a road piece once.
    CHECK(place_plaza(f->city, 11, 10));
    CHECK((f->city.operational_state[10][11] & 0x10) != 0);
    CHECK(!place_plaza(f->city, 11, 10));
    CHECK(!place_plaza(f->city, 12, 10));  // open ground

    // Clear Area: a road to open ground, a crossing back to water, and a
    // market demolished whole into rubble, one random draw per cell.
    gaius::systems::month::Random random;
    CHECK(clear_area(f->city, random, 10, 10));
    CHECK(f->city.tile[10][10] == 0x1D);
    CHECK(clear_area(f->city, random, 50, 50));
    CHECK(f->city.tile[50][50] == 0x4A);
    CHECK(place(f->city, CommandId::Market, 70, 70));
    gaius::systems::month::Random expect = random;
    CHECK(clear_area(f->city, random, 71, 71));  // any cell of the building
    for (int dy = 0; dy < 2; ++dy) {
        for (int dx = 0; dx < 2; ++dx) {
            expect.advance();
            CHECK(f->city.tile[70 + dy][70 + dx] == 0xA7 + 3 * (expect.walk & 3));
            CHECK(f->city.operational_state[70 + dy][70 + dx] == 0);
        }
    }
    CHECK(random.walk == expect.walk && random.lfsr == expect.lfsr);
    CHECK(!clear_area(f->city, random, 12, 10));  // open ground: nothing to clear
}

// Every road network in the real saves, rebuilt cell by cell with
// place_road: road pieces (0x36-0x40) are reset to open ground and placed
// again in row order.
void test_construction_road_rebuild_real_saves() {
    std::printf("test_construction_road_rebuild_real_saves (place_road vs the real saves)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    using namespace gaius::systems::construction;
    struct Case {
        const char* name;
        int roads, identical;
    };
    const Case cases[] = {{"CAESARXX.SAV", 40, 40}, {"CAESARWX.SAV", 90, 90}, {"CAESARVX.SAV", 141, 137}, {"CAESARUX.SAV", 153, 149},
                          {"CAESARXW.SAV", 76, 63},   {"CAESARXV.SAV", 162, 146}, {"CAESARXU.SAV", 162, 146},
                          {"CAESARXT.SAV", 210, 195}, {"CAESARXS.SAV", 213, 198}, {"CAESARXR.SAV", 213, 198},
                          {"CAESARXQ.SAV", 214, 199}, {"BAESARUX.SAV", 153, 149},     {"AAESARUX.SAV", 153, 149},
                          {"DAESARUX.SAV", 153, 149},     {"EAESARUX.SAV", 153, 149},     {"FAESARUX.SAV", 153, 149},
                          {"GAESARUX.SAV", 153, 149}};
    for (const Case& c : cases) {
        fs::path p = fs::path(dir) / "gaius_test_saves" / c.name;
        if (!fs::exists(p)) {
            skip(std::string(c.name) + " not found");
            continue;
        }
        CityState st = load(save::load(p.string()));
        const auto saved = std::make_unique<CityMap>(st.city);
        std::vector<std::pair<int, int>> roads;
        for (int y = 0; y < kCityH; ++y) {
            for (int x = 0; x < kCityW; ++x) {
                if (saved->tile[y][x] >= 0x36 && saved->tile[y][x] <= 0x40) {
                    roads.push_back({x, y});
                    st.city.tile[y][x] = 0x1D;
                }
            }
        }
        DragState drag;
        int refused = 0;
        for (const auto& [x, y] : roads) refused += !place_road(st.city, drag, x, y);
        int identical = 0, others_changed = 0;
        for (int y = 0; y < kCityH; ++y) {
            for (int x = 0; x < kCityW; ++x) {
                const bool road = saved->tile[y][x] >= 0x36 && saved->tile[y][x] <= 0x40;
                if (road) identical += st.city.tile[y][x] == saved->tile[y][x];
                else others_changed += st.city.tile[y][x] != saved->tile[y][x];
            }
        }
        std::printf("  %s: %d/%zu road tiles rebuilt identical (refused %d, other cells changed %d)\n", c.name,
                    identical, roads.size(), refused, others_changed);
        CHECK(static_cast<int>(roads.size()) == c.roads);
        CHECK(identical == c.identical);
        CHECK(refused == 0 && others_changed == 0);
    }
}

// Reservoir/pipe (0x13846): a reservoir on water, pipe on land, crossings under roads and gates, over water.
void test_construction_pipes() {
    std::printf("test_construction_pipes (reservoir on water, pipe on land, crossings)\n");
    using namespace gaius::systems::construction;
    auto f = fresh();
    for (auto& row : f->city.tile) row.fill(0x1D);
    DragState drag;
    const auto& tile = f->city.tile;

    // A click on water builds a reservoir and remembers the water in 7BB4; another beside it is refused.
    f->city.tile[20][20] = 0x4A;
    f->city.tile[20][21] = 0x4A;
    CHECK(place_pipe(f->city, drag, 20, 20));
    CHECK(tile[20][20] == 0xA4 && f->city.operational_state[20][20] == 0x4A);
    CHECK(!place_pipe(f->city, drag, 21, 20) && tile[20][21] == 0x4A);

    // On land beside the reservoir it is pipe, not another reservoir, and it joins the reservoir.
    CHECK(place_pipe(f->city, drag, 19, 20));
    CHECK(tile[20][19] == 0x45 && tile[20][20] == 0xA4);
    CHECK(place_pipe(f->city, drag, 18, 20));
    CHECK(tile[20][18] == 0x45 && tile[20][19] == 0x45);
    // A pipe south of a lone pipe is vertical, and turns the one above it the same way.
    CHECK(place_pipe(f->city, drag, 18, 21));
    CHECK(tile[21][18] == 0x44);
    // Pipe over a pipe is refused for charging (the engine flags it failed) but still re-tiles.
    CHECK(!place_pipe(f->city, drag, 18, 20));
    // A lone pipe on open ground is horizontal.
    CHECK(place_pipe(f->city, drag, 70, 70));
    CHECK(tile[70][70] == 0x45);

    // A corner: pipes at the east and the south make the south-east piece.
    CHECK(place_pipe(f->city, drag, 51, 50));
    CHECK(place_pipe(f->city, drag, 50, 51));
    CHECK(place_pipe(f->city, drag, 50, 50));
    CHECK(tile[50][50] == 0x46);

    // Under a road: 0x36 -> 0x42 and 0x37 -> 0x43, refused beside a piece already holding the crossing.
    f->city.tile[30][30] = 0x36;
    f->city.tile[31][30] = 0x36;
    CHECK(place_pipe(f->city, drag, 30, 30));
    CHECK(tile[30][30] == 0x42);
    CHECK(!place_pipe(f->city, drag, 30, 31));
    f->city.tile[35][35] = 0x37;
    CHECK(place_pipe(f->city, drag, 35, 35));
    CHECK(tile[35][35] == 0x43);
    // Through a wall gate: 0x93 -> 0xA1, 0x92 -> 0xA0.
    f->city.tile[36][40] = 0x93;
    f->city.tile[38][40] = 0x92;
    CHECK(place_pipe(f->city, drag, 40, 36) && tile[36][40] == 0xA1);
    CHECK(place_pipe(f->city, drag, 40, 38) && tile[38][40] == 0xA0);

    // Across water: a pipe beside water 0x4A / 0x56 / 0x5A turns it into a pipe across, 0x8A / 0x72 / 0x8E.
    CHECK(place_pipe(f->city, drag, 39, 60));
    f->city.tile[60][40] = 0x4A;
    CHECK(place_pipe(f->city, drag, 40, 60));
    CHECK(tile[60][40] == 0x8A);
    CHECK(place_pipe(f->city, drag, 39, 62));
    f->city.tile[62][40] = 0x56;
    CHECK(place_pipe(f->city, drag, 40, 62) && tile[62][40] == 0x72);
    CHECK(place_pipe(f->city, drag, 39, 64));
    f->city.tile[64][40] = 0x5A;
    CHECK(place_pipe(f->city, drag, 40, 64) && tile[64][40] == 0x8E);
    // Water with no pipe beside it is a place for a reservoir, whichever of its pieces it is.
    for (uint8_t water : std::initializer_list<uint8_t>{0x4E, 0x52, 0x56, 0x5A, 0x62, 0x66, 0x6A, 0x6E}) {
        f->city.tile[80][80] = water;
        CHECK(place_pipe(f->city, drag, 80, 80));
        CHECK(tile[80][80] == 0xA4 && f->city.operational_state[80][80] == water);
        f->city.tile[80][80] = 0x1D;
    }
    // Deep water (below 0x1D) takes a reservoir too, but not beside a pipe.
    f->city.tile[85][85] = 0x05;
    CHECK(place_pipe(f->city, drag, 85, 85) && tile[85][85] == 0xA4);
    f->city.tile[90][90] = 0x05;
    CHECK(place_pipe(f->city, drag, 89, 90));
    CHECK(!place_pipe(f->city, drag, 90, 90) && tile[90][90] == 0x05);

    // Refused: nothing there, road corners, a wall, a building.
    f->city.tile[5][5] = 0;
    CHECK(!place_pipe(f->city, drag, 5, 5));
    f->city.tile[5][8] = 0x40;
    CHECK(!place_pipe(f->city, drag, 8, 5));
    f->city.tile[5][12] = 0x95;
    CHECK(!place_pipe(f->city, drag, 12, 5));
    f->city.tile[5][14] = 0xC8;
    CHECK(!place_pipe(f->city, drag, 14, 5));
    CHECK(!place_pipe(f->city, drag, -1, 5) && !place_pipe(f->city, drag, 5, 100));

    // The table: 53 patterns, every real piece in 0x44-0x49 and the first four refusing.
    for (size_t i = 0; i < kPipePatterns.size(); ++i)
        CHECK(i < 4 ? kPipePatterns[i].tile == 0 : (kPipePatterns[i].tile >= 0x44 && kPipePatterns[i].tile <= 0x49));
}

// The real saves: every reservoir stands on a water piece with no other reservoir beside it, and the pipe network
// rebuilds the way the roads do (the plain pieces reset to open ground and laid again in row order).
void test_construction_pipes_real_saves() {
    std::printf("test_construction_pipes_real_saves (reservoirs and pipes vs the real saves)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    using namespace gaius::systems::construction;
    const char* names[] = {"CAESARXX.SAV", "CAESARWX.SAV", "CAESARVX.SAV", "CAESARUX.SAV", "CAESARXW.SAV", "CAESARXV.SAV",
                           "CAESARXU.SAV", "CAESARXT.SAV", "CAESARXS.SAV", "CAESARXR.SAV", "CAESARXQ.SAV", "BAESARUX.SAV",
                           "AAESARUX.SAV", "DAESARUX.SAV", "EAESARUX.SAV", "FAESARUX.SAV", "GAESARUX.SAV"};
    int reservoirs = 0;
    for (const char* name : names) {
        fs::path p = fs::path(dir) / "gaius_test_saves" / name;
        if (!fs::exists(p)) {
            skip(std::string(name) + " not found");
            continue;
        }
        CityState st = load(save::load(p.string()));
        const auto saved = std::make_unique<CityMap>(st.city);
        std::vector<std::pair<int, int>> pipes;
        for (int y = 0; y < kCityH; ++y) {
            for (int x = 0; x < kCityW; ++x) {
                const uint8_t t = saved->tile[y][x];
                if (t == 0xA4) {
                    ++reservoirs;
                    const uint8_t under = saved->operational_state[y][x];
                    CHECK(under < 0x1D || under == 0x4A || under == 0x4E || under == 0x52 || under == 0x56 || under == 0x5A ||
                          under == 0x62 || under == 0x66 || under == 0x6A || under == 0x6E);
                    for (const auto& [dx, dy] : {std::pair{1, 0}, std::pair{0, 1}})
                        if (x + dx < kCityW && y + dy < kCityH) CHECK(saved->tile[y + dy][x + dx] != 0xA4);
                }
                if (t >= 0x44 && t <= 0x49) {
                    pipes.push_back({x, y});
                    st.city.tile[y][x] = 0x1D;
                }
            }
        }
        DragState drag;
        int refused = 0;
        for (const auto& [x, y] : pipes) refused += !place_pipe(st.city, drag, x, y);
        int identical = 0, others_changed = 0;
        for (int y = 0; y < kCityH; ++y) {
            for (int x = 0; x < kCityW; ++x) {
                const uint8_t t = saved->tile[y][x];
                if (t >= 0x44 && t <= 0x49) identical += st.city.tile[y][x] == t;
                else others_changed += st.city.tile[y][x] != t;
            }
        }
        std::printf("  %s: %d/%zu plain pipe pieces rebuilt identical (refused %d, other cells changed %d)\n", name,
                    identical, pipes.size(), refused, others_changed);
        CHECK(identical == static_cast<int>(pipes.size()) && refused == 0 && others_changed == 0);
    }
    CHECK(reservoirs > 0);
}

// The Tower (command 8, 0x1483F): a wall piece becomes its tower; anything else is refused.
void test_construction_tower() {
    std::printf("test_construction_tower (the Tower handler on wall pieces)\n");
    using namespace gaius::systems::construction;
    CHECK(placement_spec(CommandId::Tower).kind == PlacementKind::DragAutoTiled);
    auto f = fresh();
    for (auto& row : f->city.tile) row.fill(0x1D);
    // Every wall piece the handler names, and nothing else.
    const std::pair<int, int> pieces[] = {{0x92, 0x9E}, {0x93, 0x9F}, {0x96, 0x9A},
                                          {0x97, 0x9B}, {0x98, 0x9C}, {0x99, 0x9D}};
    for (int t = 0; t < 256; ++t) {
        int want = 0;
        for (const auto& [wall, tower] : pieces)
            if (t == wall) want = tower;
        CHECK(tower_form(static_cast<uint8_t>(t)) == want);
        f->city.tile[5][5] = static_cast<uint8_t>(t);
        f->city.operational_state[5][5] = 0x23;
        CHECK(place_tower(f->city, 5, 5) == (want != 0));
        CHECK(f->city.tile[5][5] == (want != 0 ? want : t) && f->city.operational_state[5][5] == 0x23);
    }
    CHECK(!place_tower(f->city, -1, 0) && !place_tower(f->city, kCityW, 0));

    // A wall run, then a tower on its west end: nothing else changes, and laying the wall on beside it keeps it.
    for (auto& row : f->city.tile) row.fill(0x1D);
    DragState drag;
    for (int x = 10; x <= 12; ++x) CHECK(place_wall(f->city, drag, x, 10));
    CHECK(f->city.tile[10][10] == 0x92 && f->city.tile[10][11] == 0x92 && f->city.tile[10][12] == 0x92);
    CHECK(place_tower(f->city, 10, 10) && f->city.tile[10][10] == 0x9E);
    CHECK(!place_tower(f->city, 10, 10));  // a tower already: refused, so not charged
    CHECK(f->city.tile[10][11] == 0x92 && f->city.tile[10][12] == 0x92);
    CHECK(place_wall(f->city, drag, 13, 10) && f->city.tile[10][10] == 0x9E && f->city.tile[10][13] == 0x92);
    // A vertical run: its pieces are 0x93 and take 0x9F.
    for (int y = 20; y <= 22; ++y) CHECK(place_wall(f->city, drag, 30, y));
    CHECK(place_tower(f->city, 30, 21) && f->city.tile[21][30] == 0x9F);
    CHECK(f->city.tile[20][30] == 0x93 && f->city.tile[22][30] == 0x93);
    // A corner piece takes a corner tower.
    CHECK(place_wall(f->city, drag, 40, 40) && place_wall(f->city, drag, 41, 40) && place_wall(f->city, drag, 40, 41));
    const uint8_t corner = f->city.tile[40][40];
    CHECK(corner >= 0x96 && corner <= 0x99);
    CHECK(place_tower(f->city, 40, 40) && f->city.tile[40][40] == corner + 4);
    // Ground, a gate and a T piece are refused.
    CHECK(!place_tower(f->city, 50, 50));
    f->city.tile[50][50] = 0x94;
    CHECK(!place_tower(f->city, 50, 50));
    f->city.tile[50][50] = 0xB3;
    CHECK(!place_tower(f->city, 50, 50));
}

// Every tower in the real saves: the walls cleared to open ground and laid again in row order, then a tower raised
// where the save has one, give back the save's grid cell for cell.
void test_construction_towers_real_saves() {
    std::printf("test_construction_towers_real_saves (walls and towers rebuilt from the real saves)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    using namespace gaius::systems::construction;
    const fs::path saves = fs::path(dir) / "gaius_test_saves";
    if (!fs::exists(saves)) { skip("gaius_test_saves not found"); return; }
    std::vector<fs::path> files;
    for (const auto& e : fs::directory_iterator(saves))
        if (e.is_regular_file() && e.file_size() == 57126) files.push_back(e.path());
    std::sort(files.begin(), files.end());
    int towers_total = 0;
    for (const fs::path& p : files) {
        CityState st = load(save::load(p.string()));
        const auto saved = std::make_unique<CityMap>(st.city);
        std::vector<std::pair<int, int>> walls, towers;
        for (int y = 0; y < kCityH; ++y) {
            for (int x = 0; x < kCityW; ++x) {
                const uint8_t t = saved->tile[y][x];
                const bool tower = t >= 0x9A && t <= 0x9F;
                if (tower || t == 0x92 || t == 0x93 || (t >= 0x96 && t <= 0x99) || (t >= 0xB3 && t <= 0xB7)) {
                    walls.push_back({x, y});
                    st.city.tile[y][x] = 0x1D;
                }
                if (tower) towers.push_back({x, y});
            }
        }
        if (towers.empty()) continue;
        DragState drag;
        int refused = 0;
        for (const auto& [x, y] : walls) refused += !place_wall(st.city, drag, x, y);
        for (const auto& [x, y] : towers) refused += !place_tower(st.city, x, y);
        int changed = 0;
        for (int y = 0; y < kCityH; ++y)
            for (int x = 0; x < kCityW; ++x) changed += st.city.tile[y][x] != saved->tile[y][x];
        std::printf("  %s: %zu wall cells, %zu towers rebuilt (refused %d, cells different %d)\n",
                    p.filename().string().c_str(), walls.size(), towers.size(), refused, changed);
        CHECK(refused == 0 && changed == 0);
        towers_total += static_cast<int>(towers.size());
    }
    if (towers_total == 0) skip("no save with a tower");
}

// Forum (0x14D2F) and Workshop (0x15377), and removing their records on
// demolition (0x1287C / 0x12963), on a synthetic save.
void test_construction_forum_and_workshop() {
    std::printf("test_construction_forum_and_workshop (records, counts, sizes, demolition)\n");
    using namespace gaius::systems::construction;
    auto st = std::make_unique<CityState>();
    st->global_words_128.assign(256, 0);
    st->final_state.assign(68, 0);
    st->table_480.assign(480, 0);
    st->table_720.assign(720, 0);
    st->table_120.assign(120, 0);
    st->table_8.assign(8, 0);
    for (auto& row : st->city.tile) row.fill(0x1D);
    auto word = [](const std::vector<uint8_t>& t, size_t o) { return static_cast<int16_t>(t[o] | (t[o + 1] << 8)); };

    // Grades 0 / 3 / 7: tile 0xE0 + grade, sizes 2 / 3 / 4.
    CHECK(place_forum(*st, 0, 10, 10));
    CHECK(place_forum(*st, 3, 20, 10));
    CHECK(place_forum(*st, 7, 30, 10));
    CHECK(st->city.tile[11][11] == 0xE0 && st->city.tile[10][12] == 0x1D);
    CHECK(st->city.tile[12][22] == 0xE3 && st->city.tile[10][23] == 0x1D);
    CHECK(st->city.tile[13][33] == 0xE7 && st->city.operational_state[13][33] == 15);
    CHECK(global_word(*st, 0x6CA0) == 3);
    CHECK(word(st->table_480, 16 + 0) == 20 && word(st->table_480, 16 + 2) == 10);
    CHECK(word(st->table_480, 16 + 4) == 3 && word(st->table_480, 16 + 8) == 1);
    CHECK(!place_forum(*st, 0, 10, 10));  // occupied
    set_global_word(*st, 0x6CA0, 30);
    CHECK(!place_forum(*st, 0, 50, 50));  // 30 forums already
    set_global_word(*st, 0x6CA0, 3);

    // A workshop for goods 5: tile 0xF6, 3x3, per-goods count.
    CHECK(place_workshop(*st, 5, 40, 40));
    CHECK(st->city.tile[42][42] == 0xF6 && st->city.tile[40][40] == 0xF6);
    CHECK(global_word(*st, 0x6C9E) == 1 && st->table_8[5] == 1);
    CHECK(word(st->table_720, 4) == 5 && word(st->table_720, 8) == 1);
    CHECK(place_workshop(*st, 2, 60, 40));
    CHECK(st->city.tile[40][60] == 0xF5);

    gaius::systems::month::Random random;
    // Demolish the goods-5 workshop from a non-anchor cell.
    CHECK(clear_area(*st, random, 42, 41));
    CHECK(st->city.tile[40][40] >= 0xA7 && st->city.tile[40][40] <= 0xB0 && (st->city.tile[40][40] - 0xA7) % 3 == 0);
    CHECK(global_word(*st, 0x6C9E) == 1 && st->table_8[5] == 0);
    CHECK(word(st->table_720, 8) == 0 && word(st->table_720, 0) == 0);

    // Demolish the grade-3 forum: record gone, count down, and the flag
    // routine's clear mode -- the square's first cell keeps only the mask,
    // every other cell gains it.
    for (int y = 0; y < kCityH; ++y) st->city.service_flags[y].fill(0x81);
    CHECK(clear_area(*st, random, 21, 11));
    CHECK(global_word(*st, 0x6CA0) == 2);
    CHECK(word(st->table_480, 16 + 8) == 0);
    CHECK(st->city.service_flags[0][10] == 0x00);  // first cell of the radius-10 square around (20,10): &= 0x02, then &= 0x10
    CHECK(st->city.service_flags[0][11] == (0x81 | 0x02 | 0x10));
    CHECK(st->city.service_flags[20][30] == (0x81 | 0x02 | 0x10));
    CHECK(st->city.service_flags[21][30] == 0x81);  // outside the square

    // The Barracks (0x15185): tile 0xEF, 3x3, the count and a record in table_120 -- column, row, timer 0, active.
    CHECK(place_barracks(*st, 70, 40));
    CHECK(st->city.tile[42][72] == 0xEF && st->city.operational_state[42][72] == 10);
    CHECK(global_word(*st, 0x6C9C) == 1);
    CHECK(word(st->table_120, 0) == 70 && word(st->table_120, 2) == 40 && word(st->table_120, 4) == 0 &&
          word(st->table_120, 6) == 1);
    CHECK(!place_barracks(*st, 70, 40) && global_word(*st, 0x6C9C) == 1);  // occupied
    set_global_word(*st, 0x6C9C, 10);
    CHECK(!place_barracks(*st, 80, 40) && st->city.tile[40][80] == 0x1D);  // ten barracks already
    set_global_word(*st, 0x6C9C, 1);
    CHECK(place_barracks(*st, 80, 40) && word(st->table_120, 12) == 80 && global_word(*st, 0x6C9C) == 2);
    // Clearing one removes its record and takes the count down; the other's stays.
    CHECK(clear_area(*st, random, 71, 41));
    CHECK(global_word(*st, 0x6C9C) == 1 && word(st->table_120, 6) == 0 && word(st->table_120, 12 + 6) == 1);

    // Saves Gaius wrote before place_barracks: a barracks on the map without a record, and a count that clearing
    // one took below zero. The repair gives each its record and counts them; a second look changes nothing.
    CHECK(repair_barracks_records(*st) == 0);
    CHECK(place(st->city, CommandId::Barracks, 20, 60));
    set_global_word(*st, 0x6C9C, -2);
    CHECK(repair_barracks_records(*st) == 1);
    CHECK(global_word(*st, 0x6C9C) == 2 && word(st->table_120, 0) == 20 && word(st->table_120, 2) == 60 &&
          word(st->table_120, 6) == 1);
    CHECK(repair_barracks_records(*st) == 0);
    // A record whose barracks is gone is dropped.
    for (int y = 60; y < 63; ++y)
        for (int x = 20; x < 23; ++x) st->city.tile[y][x] = 0x1D;
    CHECK(repair_barracks_records(*st) == 1 && global_word(*st, 0x6C9C) == 1 && word(st->table_120, 6) == 0);
}

// The fountain supply check (0x2CAE6) and pipe trace (0x2CBF1) inside the
// water pass (0x2C93F).
void test_service_fountain_supply() {
    std::printf("test_service_fountain_supply (0x2C93F / 0x2CAE6 / 0x2CBF1)\n");
    auto f = fresh();
    for (auto& row : f->city.tile) row.fill(0x1D);
    // Dry fountain at (10,10), a vertical pipe piece above it, a reservoir above that.
    f->city.tile[10][10] = 0xBA;
    f->city.tile[9][10] = 0x44;
    f->city.tile[8][10] = 0xA4;
    // A working fountain on its own, far away.
    f->city.tile[50][50] = 0xB9;

    apply_water(f->city);
    CHECK(f->city.tile[10][10] == 0xB9);  // supplied: now working
    CHECK(f->city.operational_state[10][10] == 1);
    CHECK((f->city.service_flags[16][10] & 0x01) != 0);  // radius 6
    CHECK((f->city.service_flags[17][10] & 0x01) == 0);
    CHECK(f->city.tile[50][50] == 0xBA);  // no supply: dry
    CHECK((f->city.service_flags[50][50] & 0x01) == 0);

    // Next month: the level drops to 0, and the trace sets it back to 1.
    apply_water(f->city);
    CHECK(f->city.tile[10][10] == 0xB9 && f->city.operational_state[10][10] == 1);

    // A second fountain piped only to the first. A reservoir gives level 1 and a fountain passes on its level less
    // one, so the second gets none; it is supplied only by 0x2CBB9, which gives a *dry* fountain water when its
    // pipes reach exactly one fountain that has some. So it works every other month (seen in a play session's
    // saves, 2026-10-11: `sim_check <save> --water N`).
    f->city.tile[14][10] = 0xBA;
    for (int y = 11; y <= 13; ++y) f->city.tile[y][10] = 0x44;
    for (int month = 0; month < 6; ++month) {
        apply_water(f->city);
        CHECK(f->city.tile[10][10] == 0xB9 && f->city.operational_state[10][10] == 1);
        CHECK(f->city.tile[14][10] == (month % 2 == 0 ? 0xB9 : 0xBA) && f->city.operational_state[14][10] == 0);
    }
    // With a reservoir of its own it settles.
    f->city.tile[15][10] = 0xA4;
    for (int month = 0; month < 4; ++month) {
        apply_water(f->city);
        CHECK(f->city.tile[14][10] == 0xB9 && f->city.operational_state[14][10] == 1);
    }
    f->city.tile[14][10] = f->city.tile[15][10] = 0x1D;
    for (int y = 11; y <= 13; ++y) f->city.tile[y][10] = 0x1D;
    apply_water(f->city);

    // Cut the pipe: the fountain runs dry once its level is spent.
    f->city.tile[9][10] = 0x1D;
    apply_water(f->city);
    CHECK(f->city.tile[10][10] == 0xBA);
}

// 2EF9:1425 from the image's initial state, computed independently.
void test_month_random_sequence() {
    std::printf("test_month_random_sequence (2EF9:1425 from the image's initial state)\n");
    struct Expect {
        int walk, low7, prev_low7, draw;
    };
    const Expect expected[] = {
        {58, 27, 49, 16411}, {63, 13, 27, 24589}, {69, 6, 13, 28678}, {72, 3, 6, 14339}, {73, 1, 3, 23553},
    };
    gaius::systems::month::Random r;
    for (const Expect& e : expected) {
        r.advance();
        CHECK(r.walk == e.walk && r.low7 == e.low7 && r.prev_low7 == e.prev_low7 && r.draw == e.draw);
        CHECK(r.lfsr == e.draw);
    }
}

// 106 steps a month; month wraps into year; the 18-month counter; and 111
// random draws a month: the main loop's one before each step, plus step 80's
// and four at step 105.
void test_month_calendar_and_draws() {
    std::printf("test_month_calendar_and_draws (0x29476 calendar, 111 draws a month)\n");
    using namespace gaius::systems::month;
    auto f = fresh();
    SimState sim;
    sim.month = 11;
    sim.year = -1;
    Random expect = sim.random;
    for (int i = 0; i < kStepsPerMonth + 5; ++i) expect.advance();

    int steps = 0;
    do {
        run_step(f->city, sim);
        ++steps;
    } while (sim.step != 0);
    CHECK(steps == kStepsPerMonth);
    CHECK(sim.month == 0 && sim.year == 0);
    CHECK(sim.month_counter_18 == 1);
    CHECK(sim.random.walk == expect.walk && sim.random.lfsr == expect.lfsr);

    for (int m = 1; m < 18; ++m) run_month(f->city, sim);
    CHECK(sim.month_counter_18 == 0);
    CHECK(sim.month == 5 && sim.year == 1);
}

// A housing row's growth uses the generator's walk after its own step's draw
// (the main loop's, before the step); step 80 draws once more after its row.
void test_month_growth_draws() {
    std::printf("test_month_growth_draws (0x294CF growth vs the per-step and step-80 draws)\n");
    using namespace gaius::systems::month;
    auto f = fresh();
    for (int row : {80, 81}) {
        f->city.tile[row][5] = 0xC8;
        f->city.service_flags[row][5] = 0x20;  // growth applies only with C9D4.20
    }
    SimState sim;
    sim.unrest_growth_base = 3;
    sim.step = 80;
    Random r;
    r.advance();  // step 80's frame draw
    const int growth_80 = 3 + (r.walk & 3) - 1;
    Random skipped = r;
    skipped.advance();  // what step 81 would see without step 80's own draw
    const int growth_81_without = 3 + (skipped.walk & 3) - 1;
    r.advance();  // 0x2E209, after row 80
    r.advance();  // step 81's frame draw
    const int growth_81 = 3 + (r.walk & 3) - 1;
    CHECK(growth_81 != growth_81_without);

    run_step(f->city, sim);
    run_step(f->city, sim);
    CHECK(f->city.unrest[80][5] == growth_80);
    CHECK(f->city.unrest[81][5] == growth_81);
    CHECK(sim.random.walk == r.walk && sim.random.lfsr == r.lfsr);
}

namespace {

// A city of one tile everywhere, with room for the global words.
struct ActorWorld {
    CityState s;
    explicit ActorWorld(uint8_t ground) {
        for (auto& row : s.city.tile) row.fill(ground);
        s.global_words_128.assign(256, 0);
        s.final_state.assign(68, 0);
    }
};

int raw_byte(const CityState& s, int slot, int off) { return s.objects[static_cast<size_t>(slot)].raw[static_cast<size_t>(off)]; }

void put_word(std::vector<uint8_t>& t, size_t o, int v) {
    t[o] = static_cast<uint8_t>(v & 0xFF);
    t[o + 1] = static_cast<uint8_t>((v >> 8) & 0xFF);
}

int get_word(const std::vector<uint8_t>& t, size_t o) { return static_cast<int16_t>(t[o] | (t[o + 1] << 8)); }

}  // namespace

// 0x5C39 / 0x5DC7: first free slot, the per-type counters and their limits,
// the record fields a spawn sets, and 7BB4 bit 0x40 cleared on release.
void test_actors_spawn_and_release() {
    std::printf("test_actors_spawn_and_release (0x5C39 / 0x5DC7)\n");
    using namespace gaius::systems::actors;
    using gaius::model::global_word;
    auto w = std::make_unique<ActorWorld>(uint8_t{0x1D});
    CityState& s = w->s;
    CHECK(spawn(s, 0, 10, 20) == 0);
    CHECK(s.objects[0].active() == 1 && s.objects[0].type() == 0 && s.objects[0].index() == 0);
    CHECK(s.objects[0].screen_x() == 160 && s.objects[0].screen_y() == 320);
    CHECK(s.objects[0].packed_xy() == 2010 && s.objects[0].raw_x() == 10 && s.objects[0].raw_y() == 20);
    CHECK(global_word(s, 0x6C1A) == 1);
    for (int i = 1; i < 30; ++i) spawn(s, i % 3, 10, 20);
    CHECK(global_word(s, 0x6C1A) == 30);
    CHECK(spawn(s, 2, 1, 1) == -1);  // types 0-2 are full
    CHECK(spawn(s, 4, 1, 1) == 30);
    CHECK(spawn(s, 13, 5, 6) == 31 && s.objects[31].packed_xy() == 6 * 40 + 5);
    CHECK(spawn(s, 14, 1, 1) == -1);
    s.city.operational_state[20][10] = 0x40;
    release(s, 0);
    CHECK(global_word(s, 0x6C1A) == 29 && s.objects[0].active() == 0 && s.objects[0].packed_xy() == 0);
    CHECK(s.city.operational_state[20][10] == 0);
    CHECK(spawn(s, 1, 3, 4) == 0);

    CHECK(road_table()[0x36] == 0 && road_table()[0x82] == 0 && road_table()[0x1D] == 1);
    CHECK(road_table()[0xC8] == 2 && road_table()[0xD8] == 3);
    CHECK(ground_table()[0x1D] == 0 && ground_table()[0x2E] == 5 && ground_table()[0x92] == 4);
    CHECK(ground_table()[0xA7] == 0 && ground_table()[0xA8] == 1);
    s.city.tile[3][3] = 0x82;
    s.city.tile[3][4] = 0x5E;
    CHECK(!spawnable(s.city, 3, 3) && spawnable(s.city, 4, 3));
    // The ring tables 3496:1A20 / 1A90 / 1B10.
    CHECK(ring_offset(2, 0) == std::make_pair(-1, -1) && ring_offset(2, 5) == std::make_pair(2, 1));
    CHECK(ring_offset(2, 11) == std::make_pair(-1, 0) && ring_offset(3, 8) == std::make_pair(3, 3));
    CHECK(ring_offset(4, 15) == std::make_pair(-1, 4) && ring_offset(4, 19) == std::make_pair(-1, 0));
}

// 0x254DF: a citizen walks a road a pixel a tick, re-aiming at each cell
// centre, marks C9D4 0x12 around each cell (0x2417C), and stops on arrival.
void test_actors_walk_road() {
    std::printf("test_actors_walk_road (0x254DF movement, state 1)\n");
    using namespace gaius::systems::actors;
    auto w = std::make_unique<ActorWorld>(uint8_t{0x1D});
    CityState& s = w->s;
    for (int x = 10; x <= 30; ++x) s.city.tile[20][x] = 0x36;
    CHECK(spawn(s, 2, 10, 20) == 0);
    auto& raw = s.objects[0].raw;
    raw[field::kDestX] = 30;
    raw[field::kDestY] = 20;
    raw[field::kState] = kCitizenWalk;
    gaius::systems::month::Random r;
    update(s, r, 1);
    CHECK(s.objects[0].screen_x() == 161 && (raw[field::kStatus] & kStatusCentre));
    for (int tick = 2; tick <= 321; ++tick) update(s, r, tick);
    CHECK(s.objects[0].active() == 1);
    CHECK(s.objects[0].screen_x() == 480 && s.objects[0].screen_y() == 320);
    CHECK(raw[field::kStatus] == kStatusStopped);
    CHECK(s.city.operational_state[20][30] == 0x40 && s.city.operational_state[20][29] == 0);
    CHECK((s.city.service_flags[21][9] & 0x12) == 0x12 && (s.city.service_flags[19][30] & 0x12) == 0x12);
    CHECK(s.city.service_flags[19][31] == 0);
    CHECK(s.objects[0].frame() == 24 + 9 + 1);  // type 2, facing east, stride 1
}

// 0x254DF around a corner: the direct facing is blocked, so the walker turns
// until a step passes, and takes the diagonal once it opens.
void test_actors_walk_around_obstacle() {
    std::printf("test_actors_walk_around_obstacle (0x254DF / 0x25909 blocked steps)\n");
    using namespace gaius::systems::actors;
    auto w = std::make_unique<ActorWorld>(uint8_t{0x1D});
    CityState& s = w->s;
    for (int x = 10; x <= 15; ++x) s.city.tile[20][x] = 0x36;
    for (int y = 10; y <= 20; ++y) s.city.tile[y][15] = 0x36;
    CHECK(spawn(s, 2, 10, 20) == 0);
    auto& raw = s.objects[0].raw;
    raw[field::kDestX] = 15;
    raw[field::kDestY] = 10;
    raw[field::kState] = kCitizenWalk;
    gaius::systems::month::Random r;
    for (int tick = 1; tick <= 224; ++tick) update(s, r, tick);
    CHECK(!(raw[field::kStatus] & kStatusStopped));
    update(s, r, 225);  // 4 cells east, 1 north-east, 9 north
    CHECK(s.objects[0].screen_x() == 240 && s.objects[0].screen_y() == 160);
    CHECK(raw[field::kStatus] == kStatusStopped);
}

// 0x2D2F5: a forum's timer runs out at step 0; a citizen of the kind the
// random number picks starts on the first road of the ring around it.
void test_actors_forum_spawner() {
    std::printf("test_actors_forum_spawner (0x2D2F5)\n");
    using namespace gaius::systems::actors;
    auto w = std::make_unique<ActorWorld>(uint8_t{0x1D});
    CityState& s = w->s;
    s.table_480.assign(480, 0);
    put_word(s.table_480, 0, 20);
    put_word(s.table_480, 2, 20);
    put_word(s.table_480, 8, 1);
    gaius::model::set_global_word(s, 0x6C10, 50);
    s.city.tile[21][22] = 0x36;  // ring index 5 of the 2x2 forum
    const gaius::systems::month::Random r;  // low 7 bits 49: ring start 1, kind 0
    run_spawners(s, r, 1);
    CHECK(s.objects[0].active() == 0);
    run_spawners(s, r, 0);
    CHECK(s.objects[0].active() == 1 && s.objects[0].type() == 0);
    CHECK(s.objects[0].screen_x() == 22 * 16 && s.objects[0].screen_y() == 21 * 16);
    CHECK(s.objects[0].raw_x() == 99 && s.objects[0].raw_y() == 0);  // the edge for facing 1
    CHECK(raw_byte(s, 0, field::kFacing) == 1 && s.objects[0].state() == kCitizenWalk);
    CHECK(get_word(s.table_480, 6) == 7 && get_word(s.table_480, 0x0A) == 1);
    run_spawners(s, r, 50);
    CHECK(s.objects[1].active() == 0 && get_word(s.table_480, 6) == 6);
}

// 0x2CE7C / 0x2D19A: a workshop's level from its goods, nearby housing and
// industry, sales and the city's globals; then a trader leaves for an edge.
void test_actors_workshop() {
    std::printf("test_actors_workshop (0x2CE7C level and trader)\n");
    using namespace gaius::systems::actors;
    auto w = std::make_unique<ActorWorld>(uint8_t{0x1D});
    CityState& s = w->s;
    auto& t = s.table_720;
    t.assign(720, 0);
    put_word(t, 0, 40);
    put_word(t, 2, 40);
    put_word(t, 4, 2);  // goods 2: base level 1 in row 0
    put_word(t, 8, 1);
    put_word(t, 0x0E, 1);  // sales
    put_word(t, 0x10, 3);  // last month's level
    s.table_8.assign(8, 0);
    s.table_8[2] = 2;  // two workshops of these goods: -1
    gaius::model::set_global_word(s, 0x6BF4, 3);
    gaius::model::set_global_word(s, 0x6BFC, 4);  // -2
    gaius::model::set_global_word(s, 0x6C10, 50);
    s.city.tile[38][38] = 0xF3;  // heavy industry: +2
    for (int y = 42; y <= 43; ++y)
        for (int x = 37; x <= 44; ++x) s.city.tile[y][x] = 0xCE;  // 16 cells x 6 units: 96 >> 4 = 6, -4 -> +2
    s.city.tile[39][40] = 0x36;
    CHECK(workshop_level(s, 0) == 6);  // 1 + 2 + 3 + 1 + 2 - 2 - 1
    gaius::model::set_global_word(s, 0x6CA6, 47);  // province 47, as in the real saves: base -3
    CHECK(workshop_level(s, 0) == 2);
    gaius::model::set_global_word(s, 0x6CA6, 0);
    CHECK(get_word(t, 0x0C) == 96 && get_word(t, 0x14) == 2);
    run_spawners(s, gaius::systems::month::Random{}, 25);
    CHECK(get_word(t, 0x10) == 6 && get_word(t, 0x12) == 3);
    CHECK(get_word(t, 6) == 4 && get_word(t, 0x0A) == 1);
    CHECK(s.objects[0].active() == 1 && s.objects[0].type() == 8 && s.objects[0].state() == kTrade);
    CHECK(s.objects[0].screen_x() == 40 * 16 && s.objects[0].screen_y() == 39 * 16);
}

// A barracks the player builds sends its patrol: the record place_barracks writes is the one the spawner reads
// (0x2CD1C, steps 75-84). Until 2026-10-11 the viewer placed barracks without it, and none ever patrolled.
void test_barracks_built_sends_patrol() {
    std::printf("test_barracks_built_sends_patrol (0x15185 -> 0x2CD1C)\n");
    using namespace gaius::systems::actors;
    auto w = std::make_unique<ActorWorld>(uint8_t{0x1D});
    CityState& s = w->s;
    gaius::model::set_global_word(s, 0x6C10, 50);  // a populated city
    s.city.tile[39][40] = 0x36;                    // a road beside it
    CHECK(gaius::systems::construction::place_barracks(s, 40, 40));
    for (int step = 75; step < 85; ++step) run_spawners(s, gaius::systems::month::Random{}, step);
    CHECK(s.objects[0].active() == 1 && s.objects[0].type() == 4 && s.objects[0].state() == kPatrol);
    CHECK(get_word(s.table_120, 4) == 6);  // the timer starts again
    // The same barracks placed as a plain building, as the viewer did: nothing comes out of it.
    auto old = std::make_unique<ActorWorld>(uint8_t{0x1D});
    gaius::model::set_global_word(old->s, 0x6C10, 50);
    old->s.city.tile[39][40] = 0x36;
    old->s.table_120.assign(120, 0);
    CHECK(gaius::systems::construction::place(old->s.city, gaius::systems::construction::CommandId::Barracks, 40, 40));
    for (int step = 75; step < 85; ++step) run_spawners(old->s, gaius::systems::month::Random{}, step);
    CHECK(old->s.objects[0].active() == 0);
}

// 0x24A6B / 0x26D9D: a chasing soldier that comes within 16 px of a hostile
// sends it to state 2, and it is freed later the same tick.
void test_actors_soldier_removes_rioter() {
    std::printf("test_actors_soldier_removes_rioter (state 8)\n");
    using namespace gaius::systems::actors;
    auto w = std::make_unique<ActorWorld>(uint8_t{0x1D});
    CityState& s = w->s;
    CHECK(spawn(s, 4, 10, 10) == 0);
    CHECK(spawn(s, 10, 11, 10) == 1);
    s.objects[0].raw[field::kState] = kChase;
    s.objects[0].raw[field::kHome] = 1;
    gaius::systems::month::Random r;
    update(s, r, 1);
    CHECK(s.objects[1].active() == 0 && gaius::model::global_word(s, 0x6C16) == 0);
    CHECK(s.objects[0].active() == 1 && s.objects[0].screen_x() == 161);
}

// 0x2DB49 / 0x245FF: a collapsed house's rioter heads south; the house in its
// way is demolished to rubble the first tick.
void test_actors_rioter_demolishes() {
    std::printf("test_actors_rioter_demolishes (0x2DB49 spawn, state 5)\n");
    using namespace gaius::systems::actors;
    using gaius::model::global_word;
    auto w = std::make_unique<ActorWorld>(uint8_t{0x1D});
    CityState& s = w->s;
    s.city.tile[11][10] = 0xC8;
    gaius::model::set_global_word(s, 0x6C3C, 5);
    spawn_rioter(s, 10, 10);
    CHECK(s.objects[0].type() == 10 && s.objects[0].state() == kRiot);
    CHECK(s.objects[0].raw_x() == 10 && s.objects[0].raw_y() == 11 && raw_byte(s, 0, field::kFacing) == 4);
    CHECK(global_word(s, 0x6C3C) == 3 && global_word(s, 0x6C84) == 2);
    gaius::systems::month::Random r;
    update(s, r, 1);
    CHECK(s.city.tile[11][10] >= 0xA7 && s.city.tile[11][10] <= 0xB0 && (s.city.tile[11][10] - 0xA7) % 3 == 0);
    CHECK(raw_byte(s, 0, field::kFacing) == 5);  // turned south-west past the house
}

// Three months of walkers on each real save: every counter moves exactly with
// its walkers, and walkers on roads stay on roads.
void test_actors_real_saves() {
    std::printf("test_actors_real_saves (spawners and walkers over three months)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    using namespace gaius::systems;
    for (const char* name : kRealSaves) {
        fs::path p = fs::path(dir) / "gaius_test_saves" / name;
        if (!fs::exists(p)) {
            skip(std::string(name) + " not found");
            continue;
        }
        auto st = std::make_unique<CityState>(load(save::load(p.string())));
        struct Band {
            uint16_t ds;
            int lo, hi;
        };
        const Band bands[] = {{0x6C1A, 0, 2}, {0x6C18, 3, 4}, {0x6C14, 8, 9}};
        auto active = [&](const Band& b) {
            int n = 0;
            for (const auto& a : st->objects)
                if (a.active() && a.type() >= b.lo && a.type() <= b.hi) ++n;
            return n;
        };
        std::array<int, 3> offset{};
        for (size_t i = 0; i < 3; ++i) offset[i] = gaius::model::global_word(*st, bands[i].ds) - active(bands[i]);
        auto sim = month::sim_state_from_save(*st);
        int most = 0, spawned = 0;
        bool on_roads = true;
        for (int m = 0; m < 3; ++m) {
            do {
                month::run_step(*st, sim);
                int n = 0;
                for (const auto& a : st->objects) {
                    if (!a.active() || a.type() >= 11) continue;
                    ++n;
                    const int state = a.state();
                    if (state == actors::kCitizenWalk || state == actors::kTrade || state == actors::kPatrol) {
                        const int cell = a.packed_xy();
                        if (actors::road_table()[st->city.tile[cell / 100][cell % 100]] != 0) on_roads = false;
                    }
                }
                if (n > most) most = n;
                if (n > 0) ++spawned;
            } while (sim.step != 0);
        }
        for (size_t i = 0; i < 3; ++i)
            CHECK(gaius::model::global_word(*st, bands[i].ds) - active(bands[i]) == offset[i]);
        CHECK(on_roads);
        std::printf("  %s: up to %d city walkers at once, walkers out on %d of %d steps\n", name, most, spawned,
                    3 * gaius::systems::month::kStepsPerMonth);
    }
}

// 0x28215's four routines, recomputed from each real save's own inputs.
// systems::economy (findings section 25): costs and the two treasury tables
// against the executable, the manual's prices, and the one-off money moves.
void test_economy_costs() {
    std::printf("test_economy_costs (3496:1548, 3496:008E, the manual's prices, grants and donations)\n");
    using namespace gaius::systems;
    // The manual's Construction chapter.
    CHECK(economy::construction_cost(CommandId::ClearArea) == 1);
    CHECK(economy::construction_cost(CommandId::Housing) == 2);
    CHECK(economy::construction_cost(CommandId::Temple) == 20);
    CHECK(economy::construction_cost(CommandId::Hospital) == 60);
    CHECK(economy::construction_cost(CommandId::School) == 60);
    CHECK(economy::construction_cost(CommandId::Oracle) == 200);
    CHECK(economy::construction_cost(CommandId::Prefecture) == 25);
    CHECK(economy::construction_cost(CommandId::Barracks) == 80);
    CHECK(economy::construction_cost(CommandId::Workshop) == 50);
    CHECK(economy::construction_cost(CommandId::Forum, 0) == 60);
    CHECK(economy::construction_cost(CommandId::Forum, 7) == 500);
    CHECK(economy::construction_cost(CommandId::NoAction) == 0);

    auto st = std::make_unique<CityState>();
    st->global_words_128.assign(256, 0);
    st->final_state.assign(68, 0);
    set_global_word(*st, economy::kFunds, 100);
    CHECK(economy::can_afford(*st, 100) && !economy::can_afford(*st, 101));
    economy::charge(*st, 60);
    CHECK(global_word(*st, economy::kFunds) == 40 && global_word(*st, 0x6BC0) == 60);
    economy::refund(*st, 20);
    CHECK(global_word(*st, economy::kFunds) == 60 && global_word(*st, 0x6BC0) == 40);
    // Emergency funds: once a game, and only up to rank 6.
    set_global_word(*st, 0x6C30, 7);
    CHECK(!economy::grant_emergency_funds(*st));
    set_global_word(*st, 0x6C30, 6);
    CHECK(economy::grant_emergency_funds(*st) && global_word(*st, economy::kFunds) == 560);
    CHECK(!economy::grant_emergency_funds(*st));
    // A donation from the governor's savings: 90 % reaches the city.
    set_global_word(*st, 0x6C2E, 30);
    CHECK(!economy::donate_savings(*st, 31));
    CHECK(economy::donate_savings(*st, 20) && global_word(*st, 0x6C2E) == 10 &&
          global_word(*st, economy::kFunds) == 578);

    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    fs::path p = fs::path(dir) / "CSR.EXE";
    if (!fs::exists(p)) { skip("CSR.EXE not found under " + dir); return; }
    exepack::DecodeResult r = exepack::decode(p.string());
    constexpr size_t kSeg3496 = 0x34960;
    auto byte_at = [&](size_t o) { return o < r.image.size() ? static_cast<uint8_t>(r.image[o]) : uint8_t{0}; };
    for (size_t i = 0; i < economy::kConstructionCost.size(); ++i) {
        const size_t o = kSeg3496 + 0x1548 + 2 * i;
        CHECK(static_cast<int16_t>(byte_at(o) | (byte_at(o + 1) << 8)) == economy::kConstructionCost[i]);
    }
    for (size_t i = 0; i < economy::kTaxUnitsPerCell.size(); ++i)
        CHECK(byte_at(kSeg3496 + 0x8E + i) == economy::kTaxUnitsPerCell[i]);
}

void test_economy_taxes() {
    std::printf("test_economy_taxes (0x282A1, 0x283D3, 0x09FF1 on a built city)\n");
    using namespace gaius::systems;
    auto st = std::make_unique<CityState>();
    st->global_words_128.assign(256, 0);
    st->final_state.assign(68, 0);
    st->table_720.assign(720, 0);
    // Three houses inside a forum's reach (C9D4 0x20), one outside it.
    st->city.tile[10][10] = 0xC8;  // 1 tax unit
    st->city.tile[10][11] = 0xD7;  // 25
    st->city.tile[10][12] = 0xCE;  // 14
    for (int x = 10; x <= 12; ++x) st->city.service_flags[10][x] = 0x20;
    st->city.tile[20][20] = 0xD0;  // 13, not collected
    auto t = economy::population_tax(st->city, 6, 9);
    // 40 units x 6 / 20 = 12; 1200 / (9 + 1) = 1.20 a head
    CHECK(t.tax == 12 && t.uncollected && t.per_head == 1 && t.per_head_cents == 20);
    st->city.service_flags[20][20] = 0x20;
    t = economy::population_tax(st->city, 6, 159);
    CHECK(t.tax == 15 && !t.uncollected);  // 53 x 6 / 20 = 15.9

    auto workshop = [&](int i, int active, int level) {
        const size_t r = static_cast<size_t>(i) * 24;
        st->table_720[r + 8] = static_cast<uint8_t>(active);
        st->table_720[r + 0x10] = static_cast<uint8_t>(level);
    };
    workshop(0, 1, 3);
    workshop(1, 1, 7);
    workshop(2, 0, 5);     // inactive
    workshop(3, 1, 0x0A);  // the engine keeps the low 3 bits: 2
    CHECK(economy::industrial_tax(*st, 7) == 215);     // 12 x 64 x 7 / 25 = 215.04
    CHECK(economy::average_workshop_level(*st) == 4);  // 12 / 3

    CHECK(economy::industrial_tax_pressure(-20, 5, 1) == -20);
    CHECK(economy::industrial_tax_pressure(-20, 3, 1) == -24);
    CHECK(economy::industrial_tax_pressure(-20, 12, 1) == -6);
    CHECK(economy::industrial_tax_pressure(-20, 8, 1) == -16);  // below 3: +1, then +3
    CHECK(economy::industrial_tax_pressure(3, 8, 1) == 6);
    CHECK(economy::industrial_tax_pressure(10, 9, 0) == -44);  // no forum: from -50, +2 and +4
    CHECK(economy::industrial_tax_pressure(-50, 0, 1) == -50);
    CHECK(economy::industrial_tax_pressure(20, 25, 1) == 24);
}

void test_economy_settle() {
    std::printf("test_economy_settle (0x284AA: taxes, costs, the tribute, dismissal)\n");
    using namespace gaius::systems;
    auto fresh = [](int funds) {
        auto st = std::make_unique<CityState>();
        st->global_words_128.assign(256, 0);
        st->final_state.assign(68, 0);
        set_global_word(*st, economy::kFunds, funds);
        set_global_word(*st, 0x6BC6, 200);  // population tax
        set_global_word(*st, 0x6BC4, 100);  // industrial tax
        set_global_word(*st, 0x6BC0, 40);   // construction this year
        set_global_word(*st, 0x6C46, 50);   // welfare
        set_global_word(*st, 0x6C2C, 10);   // salary
        set_global_word(*st, 0x6C08, 20);   // army wages
        set_global_word(*st, 0x6C2E, 100);  // savings
        set_global_word(*st, 0x6BBA, 60);   // tribute due
        return st;
    };
    // 200 + 300 - 80 = 420, less the tribute (now 61) = 359. Profit 300 - 40 - 80
    // = 180, but funds are under 500, so Rome takes no share of it.
    auto st = fresh(200);
    auto s = economy::settle_accounts(*st);
    CHECK(!s.tribute_missed && !s.dismissed && !s.savings_capped);
    CHECK(global_word(*st, economy::kFunds) == 359);
    CHECK(global_word(*st, 0x6BBA) == 61 && global_word(*st, 0x6BAA) == 61);
    CHECK(global_word(*st, 0x6BB6) == 119 && global_word(*st, 0x6BB4) == 119);
    CHECK(global_word(*st, 0x6BC2) == 40 && global_word(*st, 0x6BC0) == 0 && global_word(*st, 0x6BBE) == 80);
    CHECK(global_word(*st, 0x6BB2) == 200 && global_word(*st, 0x6BAE) == 40 && global_word(*st, 0x6C2E) == 110);
    // Over 500 after the tribute: Rome also takes 60 % of the profit.
    st = fresh(1000);
    economy::settle_accounts(*st);
    CHECK(global_word(*st, economy::kFunds) == 1051 && global_word(*st, 0x6BAA) == 169);  // 1159 - 108
    CHECK(global_word(*st, 0x6BB6) == 11);
    // Not enough for the whole tribute: what's left is paid.
    st = fresh(0);
    set_global_word(*st, 0x6BC6, 0);
    set_global_word(*st, 0x6BC4, 110);
    economy::settle_accounts(*st);
    CHECK(global_word(*st, economy::kFunds) == 0 && global_word(*st, 0x6BAA) == 30);
    // Nothing left: a missed tribute, and the third in a row ends the game.
    st = fresh(0);
    set_global_word(*st, 0x6BC6, 0);
    set_global_word(*st, 0x6BC4, 0);
    set_global_word(*st, 0x6BB8, 1);
    s = economy::settle_accounts(*st);
    CHECK(s.tribute_missed && !s.dismissed && global_word(*st, 0x6BB8) == 2);
    CHECK(global_word(*st, 0x6C46) == 0);  // welfare cut to the funds left
    s = economy::settle_accounts(*st);
    CHECK(s.dismissed && global_word(*st, 0x6BB8) == 3);
    // Savings stop at 25000, and so does the salary.
    st = fresh(200);
    set_global_word(*st, 0x6C2E, 24995);
    s = economy::settle_accounts(*st);
    CHECK(s.savings_capped && global_word(*st, 0x6C2E) == 25000 && global_word(*st, 0x6C2C) == 0);
    CHECK(global_word(*st, 0x6BBE) == 70);
}

// Every save keeps last year's accounts (final_state) and fifteen years of
// funds, profit and population (table_60_c, table_72, table_60_d). From the
// funds a year earlier, less the year's construction, settle_accounts has to
// land on the saved funds, tribute paid and profit. Money moved outside the
// accounts in two years, each visible in the saves: in CAESARUX's year -2
// (and so in the six saves continuing it) the governor's savings fall from 210
// to 190 with the salary unchanged, a donation of 20 that gave the city 18;
// and in CAESARXT's year 3 the one-time emergency funds flag DS:0x6C9A, still
// 0 in CAESARXU, is set: 500 Dn.
void test_economy_year_end_matches_saves() {
    std::printf("test_economy_year_end_matches_saves (0x284AA vs each real save's last year)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    using namespace gaius::systems;
    for (const char* name : kRealSaves) {
        fs::path p = fs::path(dir) / "gaius_test_saves" / name;
        if (!fs::exists(p)) {
            skip(std::string(name) + " not found");
            continue;
        }
        const auto st = std::make_unique<CityState>(load(save::load(p.string())));
        auto record = [&](const std::vector<uint8_t>& t, uint16_t index_ds, int records, int back) {
            int i = (global_word(*st, index_ds) - back) % records;
            if (i < 0) i += records;
            const size_t o = static_cast<size_t>(i) * 4;
            auto word = [&](size_t at) { return static_cast<int>(static_cast<int16_t>(t[at] | (t[at + 1] << 8))); };
            return std::make_pair(word(o), word(o + 2));
        };
        const int year = global_word(*st, 0x6C32);
        const auto [end_year, funds_end] = record(st->table_60_c, 0x6B32, 15, 0);
        const auto [start_year, funds_start] = record(st->table_60_c, 0x6B32, 15, 1);
        const auto [profit_year, profit] = record(st->table_72, 0x6B38, 17, 0);
        const auto [units_year, units] = record(st->table_60_d, 0x6B30, 15, 0);
        CHECK(end_year == year - 1 && start_year == year - 2 && profit_year == year - 1 && units_year == year - 1);

        const std::string n(name);
        int outside = 0;
        if (n.size() == 12 && n.substr(1) == "AESARUX.SAV") outside = 18;
        if (n == "CAESARXT.SAV") outside = 500;
        const int construction = global_word(*st, 0x6BAE);
        auto y = std::make_unique<CityState>();
        y->global_words_128.assign(256, 0);
        y->final_state.assign(68, 0);
        set_global_word(*y, economy::kFunds, funds_start - construction + outside);
        set_global_word(*y, 0x6BC0, construction);
        set_global_word(*y, 0x6BC6, global_word(*st, 0x6BB2));
        set_global_word(*y, 0x6BC4, global_word(*st, 0x6BB0));
        set_global_word(*y, 0x6C46, global_word(*st, 0x6BAC));  // operating costs, as one figure
        set_global_word(*y, 0x6BBA, global_word(*st, 0x6BBA) - 1);
        economy::settle_accounts(*y);
        std::printf("  %s: year %d funds %d -> %d (saved %d), tribute %d (saved %d), profit %d (saved %d)\n", name,
                    year - 1, funds_start, global_word(*y, economy::kFunds), funds_end, global_word(*y, 0x6BAA),
                    global_word(*st, 0x6BAA), global_word(*y, 0x6BB6), profit);
        CHECK(global_word(*y, economy::kFunds) == funds_end);
        CHECK(global_word(*y, 0x6BAA) == global_word(*st, 0x6BAA));
        CHECK(global_word(*y, 0x6BB6) == profit && profit == global_word(*st, 0x6BB6));
        // Tax per head, from last year's population tax and population.
        const int32_t hundredths = static_cast<int32_t>(global_word(*st, 0x6BB2)) * 100 / (4 * units + 1);
        CHECK(hundredths / 100 == global_word(*st, 0x6BCA) && hundredths % 100 == global_word(*st, 0x6BC8));
    }
}

// 0x289C0/0x28A8F: recruitment and the assignment to Cohorts, on made-up
// figures that reach every branch.
void test_military_recruitment() {
    std::printf("test_military_recruitment (0x289C0 recruiting, 0x28A8F assigning Centuries)\n");
    using namespace gaius::systems;
    CHECK(military::regulars_after_year(2, 19) == 2);  // 16 <= 19 < 24
    CHECK(military::regulars_after_year(2, 24) == 3);
    CHECK(military::regulars_after_year(2, 15) == 1);
    CHECK(military::regulars_after_year(0, 0) == 0);
    CHECK(military::irregulars_target(415, 10) == 1);  // 16600 / 10000
    CHECK(military::irregulars_target(505, 12) == 2);
    CHECK(military::irregulars_target(10000, 50) == 200);
    CHECK(military::irregulars_after_year(0, 1) == 1);
    CHECK(military::irregulars_after_year(6, 1) == 2);  // four at a time
    CHECK(military::irregulars_after_year(2, 1) == 0);  // not below 0
    CHECK(military::irregulars_after_year(3, 3) == 3);

    auto st = std::make_unique<CityState>();
    st->global_words_128.assign(256, 0);
    st->final_state.assign(68, 0);
    auto cohort = [&](int i, uint8_t state, uint8_t regulars, uint8_t irregulars, uint8_t auxiliaries) {
        auto& r = st->objects[i].raw;
        r[0x06] = 1;
        r[0x07] = military::kCohortType;
        r[0x31] = state;
        r[military::kCohortRegulars] = regulars;
        r[military::kCohortIrregulars] = irregulars;
        r[military::kCohortAuxiliaries] = auxiliaries;
    };
    cohort(0, military::kCohortMobilized, 0, 0, 0);
    cohort(1, military::kCohortMobilized, 9, 0, 0);
    cohort(2, military::kCohortDemobilized, 3, 3, 3);
    st->objects[3].raw[0x06] = 1;
    st->objects[3].raw[0x07] = 11;  // a barbarian army keeps its bytes
    st->objects[3].raw[military::kCohortRegulars] = 7;
    set_global_word(*st, military::kRegulars, 4);
    set_global_word(*st, military::kIrregulars, 1);
    set_global_word(*st, military::kAuxiliaries, 2);
    set_global_word(*st, military::kArmyWages, 48);  // pays for 6 Centuries
    set_global_word(*st, military::kConscription, 25);
    set_global_word(*st, 0x6C10, 300);  // 300 x 100 / 10000 = 3 irregular Centuries
    military::run_year(*st);
    CHECK(global_word(*st, military::kRegularsLastYear) == 4 && global_word(*st, military::kRegulars) == 5);
    CHECK(global_word(*st, military::kIrregularsLastYear) == 1 && global_word(*st, military::kIrregulars) == 2);
    CHECK(global_word(*st, military::kAuxiliariesLastYear) == 2 && global_word(*st, military::kAuxiliaries) == 2);
    // Two mobilized Cohorts: regulars 5 = 2 each, 1 over; irregulars 2 = 1 each.
    CHECK(st->objects[0].raw[military::kCohortRegulars] == 1);  // below its share: one a year
    CHECK(st->objects[1].raw[military::kCohortRegulars] == 3);  // down to its share, plus the one over
    CHECK(st->objects[0].raw[military::kCohortIrregulars] == 1 && st->objects[1].raw[military::kCohortIrregulars] == 1);
    CHECK(st->objects[0].raw[military::kCohortAuxiliaries] == 1 && st->objects[1].raw[military::kCohortAuxiliaries] == 1);
    CHECK(st->objects[2].raw[military::kCohortRegulars] == 0 && st->objects[2].raw[military::kCohortIrregulars] == 0 &&
          st->objects[2].raw[military::kCohortAuxiliaries] == 0);
    CHECK(st->objects[3].raw[military::kCohortRegulars] == 7);
}

// Each save keeps last year's Legion beside this year's, and the population
// units at the year's end in table_60_d: recruiting from those must give the
// saved Legion, and the saved Cohorts must already hold their share.
void test_military_year_matches_saves() {
    std::printf("test_military_year_matches_saves (0x289C0 vs each real save's Legion)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    using namespace gaius::systems;
    for (const char* name : kRealSaves) {
        fs::path p = fs::path(dir) / "gaius_test_saves" / name;
        if (!fs::exists(p)) {
            skip(std::string(name) + " not found");
            continue;
        }
        const auto st = std::make_unique<CityState>(load(save::load(p.string())));
        const int i = global_word(*st, 0x6B30);
        const size_t o = static_cast<size_t>(i) * 4;
        const int units = static_cast<int16_t>(st->table_60_d[o + 2] | (st->table_60_d[o + 3] << 8));
        const int regulars = military::regulars_after_year(global_word(*st, military::kRegularsLastYear),
                                                           global_word(*st, military::kArmyWages));
        const int irregulars = military::irregulars_after_year(
            global_word(*st, military::kIrregularsLastYear),
            military::irregulars_target(units, global_word(*st, military::kConscription)));
        std::printf("  %s: units %d, regulars %d (saved %d), irregulars %d (saved %d)\n", name, units, regulars,
                    global_word(*st, military::kRegulars), irregulars, global_word(*st, military::kIrregulars));
        CHECK(regulars == global_word(*st, military::kRegulars));
        CHECK(irregulars == global_word(*st, military::kIrregulars));

        auto assigned = std::make_unique<CityState>(*st);
        military::assign_centuries(*assigned);
        bool unchanged = true;
        int cohorts = 0;
        for (size_t k = 0; k < st->objects.size(); ++k) {
            unchanged = unchanged && assigned->objects[k].raw == st->objects[k].raw;
            if (st->objects[k].active() && st->objects[k].type() == military::kCohortType) ++cohorts;
        }
        CHECK(unchanged);
        CHECK(cohorts == 1);
    }
}

// 0x229A3 and the outcome routines on a made-up Cohort and army.
void test_battle_screen() {
    std::printf("test_battle_screen (0x22116 screen: 0x2250F buttons, 0x225EE messages and animations, 0x0934B bars)\n");
    using namespace gaius::systems;
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    gaius::ui::BattleArt art;
    try {
        art = gaius::ui::load_battle_art(dir);
    } catch (const gaius::formats::FormatError& e) {
        skip(std::string("battle screen files: ") + e.what());
        return;
    }
    CHECK(art.background.width == 320 && art.background.height == 200);
    CHECK(art.lose.frame_offsets.size() == 21 && art.wins.frame_offsets.size() == 20);

    auto st = std::make_unique<CityState>(gaius::model::blank_state());
    set_global_word(*st, 0x6CA6, 20);  // the Picts
    battle::load_race(*st);
    auto& c = st->objects[0].raw;
    c[0x06] = 1;
    c[0x07] = military::kCohortType;
    c[0x31] = 12;
    c[0x2A] = 2;  // the Snake
    c[military::kCohortRegulars] = 2;
    c[military::kCohortIrregulars] = 1;
    c[military::kCohortMorale] = 5;
    set_global_word(*st, military::kRegulars, 2);
    set_global_word(*st, military::kIrregulars, 1);
    auto& a = st->objects[1].raw;
    a[0x06] = 1;
    a[0x07] = 11;
    a[battle::kArmySize] = 20;  // taller than the bars go

    gaius::ui::BattleScreen b = gaius::ui::begin_battle(*st, art, 0, 1);
    CHECK(b.roman_banner == 8 && b.barbarian_banner == 41 && b.start_men == 6 && b.start_army == 20);
    // The bars: 3 Centuries x 4 = 12 px of colour 12 standing on y 0x62; the
    // army's 80 px cut at 64.
    CHECK(b.screen.at(0x10F, 0x61) == 12 && b.screen.at(0x10F, 0x62 - 12) == 12 &&
          b.screen.at(0x10F, 0x62 - 13) != 12);
    CHECK(b.screen.at(0x125, 0x62 - 64) == 12 && b.screen.at(0x125, 0x62 - 65) != 12);

    // The buttons by x along the bottom, and nothing between them or above.
    CHECK(gaius::ui::button_at(b, 0x20, 0xB0) == static_cast<int>(battle::Tactic::Tortoise));
    CHECK(gaius::ui::button_at(b, 0x50, 0xB0) == static_cast<int>(battle::Tactic::Assault));
    CHECK(gaius::ui::button_at(b, 0x80, 0xB0) == static_cast<int>(battle::Tactic::Flank));
    CHECK(gaius::ui::button_at(b, 0xB0, 0xB0) == static_cast<int>(battle::Tactic::Charge));
    CHECK(gaius::ui::button_at(b, 0xE0, 0xB0) == gaius::ui::kRetreatButton);
    CHECK(gaius::ui::button_at(b, 0x38, 0xB0) == -1 && gaius::ui::button_at(b, 0x50, 0xA0) == -1 &&
          gaius::ui::button_at(b, 0xF8, 0xB0) == -1);

    // A round: a message for 130 frames, during which the buttons don't answer.
    month::Random rnd;
    gaius::ui::play_round(b, *st, art, battle::Tactic::Assault, rnd);
    CHECK(b.message_timer == 0x82 || b.message_timer == 0xAA);
    CHECK(gaius::ui::button_at(b, 0x50, 0xB0) == -1);
    const bool lost = b.hit_frame == 2 || b.lose_frame == 2;
    const gaius::formats::IndexedImage before = b.screen;
    gaius::ui::battle_frame(b, *st, art, false);
    if (lost) {
        size_t changed = 0;
        for (size_t i = 0; i < before.pixels.size(); ++i) changed += before.pixels[i] != b.screen.pixels[i];
        CHECK(changed > 0);  // the animation's first frame
    }
    if (!b.ended()) {
        // A click cuts the message short: the next frame shows the buttons.
        gaius::ui::battle_frame(b, *st, art, true);
        CHECK(b.message_timer == 0 && b.hit_frame == 0 && gaius::ui::button_at(b, 0x50, 0xB0) >= 0);
        // The retreat dialog: No goes back, Yes retreats and closes after 0x78 frames.
        b.confirming_retreat = true;
        CHECK(gaius::ui::answer_retreat(b, *st, art, 12 * 16 + 4, 7 * 16 + 4) && !b.confirming_retreat);
        b.confirming_retreat = true;
        const int morale = c[military::kCohortMorale];
        CHECK(gaius::ui::answer_retreat(b, *st, art, 12 * 16 + 4, 6 * 16 + 4));
        CHECK(b.retreated && b.closing == 0x78 && c[military::kCohortMorale] == morale - 2);
        int frames = 0;
        while (!b.finished() && frames < 1000) {
            gaius::ui::battle_frame(b, *st, art, false);
            ++frames;
        }
        CHECK(frames == 0x77);
    }
    std::vector<uint8_t> rgb;
    gaius::ui::compose_battle(b, *st, art, rgb);
    CHECK(rgb.size() == 320 * 200 * 3);
}

void test_battle_rounds() {
    std::printf("test_battle_rounds (0x229A3 rounds, 0x22D5D victory, 0x22EDB defeat, 0x230BE retreat)\n");
    using namespace gaius::systems;
    auto st = std::make_unique<CityState>();
    st->global_words_128.assign(256, 0);
    st->final_state.assign(68, 0);
    set_global_word(*st, 0x6CA6, 20);  // W. Britannia: the Picts
    battle::load_race(*st);
    CHECK(global_word(*st, 0x6BD6) == 9 && global_word(*st, 0x6BD8) == 41);
    CHECK(battle::tactic_strength(*st, battle::Tactic::Assault) == 4 &&
          battle::tactic_strength(*st, battle::Tactic::Flank) == 7 &&
          battle::tactic_strength(*st, battle::Tactic::Charge) == 4 &&
          battle::tactic_strength(*st, battle::Tactic::Tortoise) == 7);

    auto cohort = [&](int regulars, int irregulars, int auxiliaries, int morale) {
        auto& r = st->objects[0].raw;
        r.fill(0);
        r[0x06] = 1;
        r[0x07] = military::kCohortType;
        r[0x31] = 12;
        r[0x02] = 0x50;  // x 336 = column 21
        r[0x03] = 0x01;
        r[0x04] = 0x70;  // y 368 = row 23
        r[0x05] = 0x01;
        r[0x18] = 0xAD;  // cell 23 * 40 + 21 = 941
        r[0x19] = 0x03;
        r[battle::kCohortHomeX] = 5;
        r[battle::kCohortHomeY] = 6;
        r[military::kCohortRegulars] = static_cast<uint8_t>(regulars);
        r[military::kCohortIrregulars] = static_cast<uint8_t>(irregulars);
        r[military::kCohortAuxiliaries] = static_cast<uint8_t>(auxiliaries);
        r[military::kCohortMorale] = static_cast<uint8_t>(morale);
        set_global_word(*st, military::kRegulars, regulars);
        set_global_word(*st, military::kIrregulars, irregulars);
        set_global_word(*st, military::kAuxiliaries, auxiliaries);
    };
    auto army = [&](int size) {
        auto& r = st->objects[1].raw;
        r.fill(0);
        r[0x06] = 1;
        r[0x07] = 11;
        r[0x31] = 9;
        r[battle::kArmySize] = static_cast<uint8_t>(size);
        set_global_word(*st, 0x6C16, 1);
    };
    month::Random rnd;

    // Romans (2x3 + 1x2 + 3/2 + 2) / 4 = 2 against (4x2 + 3 + 5) / 4 = 4: one
    // Century of each kind lost, morale down.
    cohort(2, 1, 3, 5);
    army(3);
    rnd.walk = 5;
    rnd.low7 = 2;
    auto r1 = battle::fight_round(*st, 0, 1, battle::Tactic::Assault, rnd);
    CHECK(r1.romans == 2 && r1.barbarians == 4 && r1.outcome == battle::Outcome::BarbariansWon && !r1.defeat);
    CHECK(st->objects[0].raw[military::kCohortRegulars] == 1 && st->objects[0].raw[military::kCohortIrregulars] == 0 &&
          st->objects[0].raw[military::kCohortAuxiliaries] == 2 && st->objects[0].raw[military::kCohortMorale] == 4);
    CHECK(global_word(*st, military::kRegulars) == 1 && global_word(*st, military::kIrregulars) == 0 &&
          global_word(*st, military::kAuxiliaries) == 2);

    // Victory: (1x3 + 0 + 2/2 + 0) / 4 = 1 against a size-1 army with its
    // Tortoise strength set to 0, (0 + 1 + 0) / 4 = 0.
    set_global_word(*st, 0x6BCE, 0);
    army(1);
    rnd.walk = 0;
    rnd.low7 = 0;
    auto r2 = battle::fight_round(*st, 0, 1, battle::Tactic::Tortoise, rnd);
    CHECK(r2.romans == 1 && r2.barbarians == 0 && r2.victory);
    CHECK(st->objects[0].raw[military::kCohortMorale] == 6 && st->objects[0].raw[0x31] == 10);
    CHECK(st->objects[0].raw[0x12] == 21 && st->objects[0].raw[0x13] == 23);
    CHECK(st->objects[1].raw[0x06] == 0 && global_word(*st, 0x6C16) == 0);

    // Even: (1x3 + 0 + 0 + 1) / 4 = 1 against (0 + 4 + 0) / 4 = 1.
    cohort(1, 0, 0, 5);
    army(4);
    rnd.low7 = 1;
    auto r3 = battle::fight_round(*st, 0, 1, battle::Tactic::Tortoise, rnd);
    CHECK(r3.outcome == battle::Outcome::Even && st->objects[1].raw[battle::kArmySize] == 4);

    // Defeat: morale 1 costs 4, (3 - 4) / 4 = -1 against (4x2 + 5 + 7) / 4 = 5.
    cohort(1, 0, 0, 1);
    army(5);
    st->empire.cells[941] = 0xCA;
    rnd.walk = 7;
    rnd.low7 = 0;
    auto r4 = battle::fight_round(*st, 0, 1, battle::Tactic::Charge, rnd);
    CHECK(r4.romans == -1 && r4.barbarians == 5 && r4.defeat);
    CHECK(st->objects[0].raw[military::kCohortMorale] == 0 && st->objects[0].raw[military::kCohortRegulars] == 0);
    CHECK(st->objects[0].raw[0x02] == 0x50 && st->objects[0].raw[0x03] == 0 && st->objects[0].raw[0x04] == 0x60);
    CHECK(st->objects[0].raw[0x12] == 5 && st->objects[0].raw[0x13] == 6 && st->objects[0].raw[0x31] == 10);
    CHECK(st->empire.cells[941] == 0x4A && st->objects[1].raw[0x06] == 1);

    // Retreat: morale -2, stopped where it stands.
    cohort(1, 0, 0, 5);
    battle::retreat(*st, 0);
    CHECK(st->objects[0].raw[military::kCohortMorale] == 3 && st->objects[0].raw[0x31] == 10 &&
          st->objects[0].raw[0x12] == 21 && st->objects[0].raw[0x13] == 23);
}

// ---------------------------------------------------------------------
// Audio (Phase 9, findings section 45)
// ---------------------------------------------------------------------

namespace {

struct RegLog {
    std::vector<std::pair<int, int>> writes;
    gaius::audio::AilXmidi::RegisterWrite fn() {
        return [this](uint8_t r, uint8_t v) { writes.push_back({r, v}); };
    }
};

// A 14-byte .BNK timbre: FM (connection 0), carrier TL 0 with KSL 0x40.
const std::vector<uint8_t> kTestTimbre = {14, 0, 0, 0x21, 0x10, 0xF2, 0x74, 0x01, 0x06, 0x31, 0x40, 0xF3, 0x75, 0x02};

void put_be32(std::vector<uint8_t>& d, uint32_t v) {
    for (int s = 24; s >= 0; s -= 8) d.push_back(static_cast<uint8_t>((v >> s) & 0xFF));
}

void put_chunk(std::vector<uint8_t>& d, const char* id, const std::vector<uint8_t>& body) {
    d.insert(d.end(), id, id + 4);
    put_be32(d, static_cast<uint32_t>(body.size()));
    d.insert(d.end(), body.begin(), body.end());
}

// FORM XDIR { INFO 1 } CAT XMID { FORM XMID { TIMB EVNT } }, as the game's files.
std::vector<uint8_t> make_xmi(const std::vector<std::pair<uint8_t, uint8_t>>& timb, const std::vector<uint8_t>& events) {
    std::vector<uint8_t> xdir = {'X', 'D', 'I', 'R'};
    put_chunk(xdir, "INFO", {1, 0});
    std::vector<uint8_t> form = {'X', 'M', 'I', 'D'};
    std::vector<uint8_t> tb = {static_cast<uint8_t>(timb.size()), 0};
    for (const auto& [patch, bank] : timb) {
        tb.push_back(patch);
        tb.push_back(bank);
    }
    put_chunk(form, "TIMB", tb);
    put_chunk(form, "EVNT", events);
    std::vector<uint8_t> cat = {'X', 'M', 'I', 'D'};
    put_chunk(cat, "FORM", form);
    std::vector<uint8_t> out;
    put_chunk(out, "FORM", xdir);
    put_chunk(out, "CAT ", cat);
    return out;
}

int key_ons(const RegLog& log) {
    int n = 0;
    for (const auto& [r, v] : log.writes)
        if (r >= 0xB0 && r <= 0xB8 && (v & 0x20)) ++n;
    return n;
}

bool wrote(const RegLog& log, int reg, int value) {
    return std::find(log.writes.begin(), log.writes.end(), std::make_pair(reg, value)) != log.writes.end();
}

}  // namespace

// ---------------------------------------------------------------------
// Phase 9: paths, settings, languages
// ---------------------------------------------------------------------

void test_platform_game_detection() {
    std::printf("test_platform_game_detection (game folders found in and below a folder)\n");
    namespace plat = gaius::platform;
    const fs::path root = fs::temp_directory_path() / "gaius_test_game_detect";
    std::error_code ec;
    fs::remove_all(root, ec);
    const auto make_game = [](const fs::path& dir) {
        fs::create_directories(dir);
        for (int i = 0; i < plat::kEssentialGameFileCount; ++i) {
            std::string name = plat::kEssentialGameFiles[i];
            if (i % 2 == 0) std::transform(name.begin(), name.end(), name.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });  // any letter case
            std::ofstream(dir / name).put('x');
        }
    };
    make_game(root / "Caesar");
    make_game(root / "Caesar" / "US");
    fs::create_directories(root / "Other" / "Deep" / "Deeper" / "Deepest");
    make_game(root / "Other" / "Deep" / "Deeper" / "Deepest" / "TooFar");
    const std::vector<std::string> found = plat::game_folders_under(root.string(), 3);
    CHECK(found.size() == 2);
    // the US build first, though the folder holding it comes after its parent in the search
    if (found.size() == 2) {
        CHECK(fs::path(found[0]).filename() == "US");
        CHECK(fs::path(found[1]).filename() == "Caesar");
    }
    CHECK(plat::game_folders_under(root.string(), 0).empty());          // the root itself is not one
    CHECK(plat::game_folders_under((root / "Missing").string(), 3).empty());
    CHECK(plat::game_folders_under("", 3).empty());
    CHECK(plat::game_folders_under((root / "Other").string(), 2).empty());  // the deep one is out of reach
    CHECK(!plat::looks_like_game_folder((root / "Other").string()));

    // What a folder is: GOG's top folder holds the international release (Caesar's files, but the music as .MDI and
    // no SHADE.256), which is not a folder to play from; its US folder is. The report says which, for the setup screen.
    using plat::GameFolderStatus;
    const fs::path gog = root / "GOG";
    fs::create_directories(gog / "US");
    make_game(gog / "US");
    for (const char* name : {"EMPIRE2.001", "HOUSES.PL8", "HOUSES2.PL8", "FIXTS.PL8", "MOREMEN.PL8", "FONT1.PL8",
                             "CSR.EXE", "czarjin1.mdi", "MUSIC.MOD"})
        std::ofstream(gog / name).put('x');
    const plat::GameFolderReport top = plat::inspect_game_folder(gog.string());
    CHECK(top.status == GameFolderStatus::International && top.missing == std::vector<std::string>{"SHADE.256"});
    CHECK(!plat::looks_like_game_folder(gog.string()));
    const std::vector<std::string> in_gog = plat::game_folders_under(gog.string(), 2);
    CHECK(in_gog.size() == 1 && fs::path(in_gog[0]).filename() == "US");  // the top folder is skipped, the US one found
    CHECK(plat::inspect_game_folder((gog / "US").string()).status == GameFolderStatus::Usable);
    // Gaius's own game folder may hold the whole top folder (an import, or files copied by hand): the US folder inside it
    // is where the game is. A folder that is itself the game wins over what is below it.
    const std::string in_top = plat::first_game_folder({(root / "Missing").string(), gog.string()});
    CHECK(fs::path(in_top).filename() == "US" && fs::path(in_top).parent_path() == gog);
    CHECK(plat::first_game_folder({gog.string(), (root / "Caesar").string()}) == (root / "Caesar").string());
    CHECK(plat::first_game_folder({(root / "Missing").string(), (root / "Other").string()}).empty());
    CHECK(plat::first_game_folder({}).empty());
    // The US release with files lost is incomplete, and says which; a folder without Caesar's files is not Caesar's.
    const fs::path lost = root / "Lost";
    fs::create_directories(lost);
    for (const char* name : {"EMPIRE2.001", "HOUSES.PL8", "csr.exe"}) std::ofstream(lost / name).put('x');
    const plat::GameFolderReport part = plat::inspect_game_folder(lost.string());
    CHECK(part.status == GameFolderStatus::Incomplete && part.missing.size() == 5 && part.missing[0] == "HOUSES2.PL8");
    CHECK(plat::inspect_game_folder((root / "Other").string()).status == GameFolderStatus::NotCaesar);
    CHECK(plat::inspect_game_folder("").status == GameFolderStatus::NotCaesar);
    CHECK(plat::inspect_game_folder((root / "Missing").string()).status == GameFolderStatus::NotCaesar);
    fs::remove_all(root, ec);
}

void test_game_folder_note() {
    std::printf("test_game_folder_note (what the setup screen says about a folder Gaius cannot play from)\n");
    namespace viewer = gaius::viewer;
    namespace plat = gaius::platform;
    using plat::GameFolderStatus;
    plat::GameFolderReport r;
    r.status = GameFolderStatus::Usable;
    CHECK(viewer::game_folder_note(r).empty());
    r.status = GameFolderStatus::NotCaesar;
    CHECK(viewer::game_folder_note(r) == "That folder doesn't hold Caesar's files");
    r.status = GameFolderStatus::International;
    const std::string intl = viewer::game_folder_note(r);
    CHECK(intl.find("international") != std::string::npos && intl.find("US") != std::string::npos);
    r.status = GameFolderStatus::Incomplete;
    r.missing = {"SHADE.256", "FONT1.PL8"};
    CHECK(viewer::game_folder_note(r) == "Some of Caesar's files are missing: SHADE.256, FONT1.PL8");
    r.missing = {"A", "B", "C", "D", "E"};
    CHECK(viewer::game_folder_note(r) == "Some of Caesar's files are missing: A, B, C and 2 more");
    // Wrapping: lines no longer than the width (a long word alone), and nothing lost.
    CHECK((viewer::wrap_note("one two three", 7) == std::vector<std::string>{"one two", "three"}));
    CHECK((viewer::wrap_note("abcdefghij kl", 5) == std::vector<std::string>{"abcdefghij", "kl"}));
    CHECK(viewer::wrap_note("").empty());
    std::string joined;
    for (const std::string& line : viewer::wrap_note(intl)) {
        CHECK(line.size() <= 36);
        joined += (joined.empty() ? "" : " ") + line;
    }
    CHECK(joined == intl);
}

void test_game_file_lookup() {
    std::printf("test_game_file_lookup (game files found in any letter case)\n");
    namespace formats = gaius::formats;
    const fs::path dir = fs::temp_directory_path() / "gaius_test_game_files";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    for (const char* name : {"houses.pl8", "Fixts.Pl8", "SHADE.256", "Empire2.001"}) std::ofstream(dir / name).put('x');
    // The search itself, which a case-insensitive file system would otherwise make unnecessary.
    CHECK(formats::find_name_ignoring_case(dir.string(), "HOUSES.PL8") == "houses.pl8");
    CHECK(formats::find_name_ignoring_case(dir.string(), "FIXTS.PL8") == "Fixts.Pl8");
    CHECK(formats::find_name_ignoring_case(dir.string(), "EMPIRE2.001") == "Empire2.001");
    CHECK(formats::find_name_ignoring_case(dir.string(), "SHADE.256") == "SHADE.256");
    CHECK(formats::find_name_ignoring_case(dir.string(), "FONT1.PL8").empty());
    CHECK(formats::find_name_ignoring_case((dir / "nowhere").string(), "SHADE.256").empty());
    // What the loaders call: a path that opens, or the exact name when there is no such file.
    for (const char* name : {"HOUSES.PL8", "FIXTS.PL8", "SHADE.256", "EMPIRE2.001"}) {
        CHECK(formats::game_file_exists(dir.string(), name));
        CHECK(fs::exists(formats::game_file_path(dir.string(), name)));
    }
    CHECK(!formats::game_file_exists(dir.string(), "FONT1.PL8"));
    CHECK(fs::path(formats::game_file_path(dir.string(), "FONT1.PL8")).filename() == "FONT1.PL8");
    fs::remove_all(dir, ec);
}

// The version CMake writes from the VERSION.txt file: x.y.z, and the program's name for itself starts with it.
void test_version() {
    std::printf("test_version (VERSION as x.y.z; the displayed version starts with it)\n");
    const std::string number = gaius::kVersionNumber;
    CHECK(number == std::to_string(gaius::kVersionMajor) + "." + std::to_string(gaius::kVersionMinor) + "." +
                        std::to_string(gaius::kVersionPatch));
    CHECK(gaius::kVersionMajor >= 0 && gaius::kVersionMinor >= 0 && gaius::kVersionPatch >= 0);
    const std::string shown = gaius::kVersion;
    CHECK(shown.rfind(number, 0) == 0 && (shown == number || shown[number.size()] == '-'));
}

void test_platform_paths() {
    std::printf("test_platform_paths (each OS's folders for settings, saves and the game)\n");
    using namespace gaius::platform;
    PathEnvironment w;
    w.os = Os::Windows;
    w.appdata = "C:\\Users\\p\\AppData\\Roaming\\";
    GaiusPaths p = resolve_paths(w);
    CHECK(fs::path(p.settings) == fs::path("C:\\Users\\p\\AppData\\Roaming") / "Gaius" / "settings");
    CHECK(fs::path(p.saves) == fs::path("C:\\Users\\p\\AppData\\Roaming") / "Gaius" / "saves");
    CHECK(fs::path(p.game) == fs::path("C:\\Users\\p\\AppData\\Roaming") / "Gaius" / "game");

    PathEnvironment l;
    l.os = Os::Linux;
    l.home = "/home/deck";
    p = resolve_paths(l);
    CHECK(fs::path(p.settings) == fs::path("/home/deck") / ".config" / "gaius");
    CHECK(fs::path(p.saves) == fs::path("/home/deck") / ".local" / "share" / "gaius" / "saves");
    CHECK(fs::path(p.game) == fs::path("/home/deck") / ".local" / "share" / "gaius" / "game");
    l.xdg_config_home = "/xdg/config";
    l.xdg_data_home = "/xdg/data/";
    p = resolve_paths(l);
    CHECK(fs::path(p.settings) == fs::path("/xdg/config") / "gaius");
    CHECK(fs::path(p.saves) == fs::path("/xdg/data") / "gaius" / "saves");

    PathEnvironment a;
    a.os = Os::Android;
    a.android_internal = "/data/user/0/org.gaius.game/files";
    a.android_external = "/storage/emulated/0/Android/data/org.gaius.game/files";
    p = resolve_paths(a);
    CHECK(fs::path(p.settings) == fs::path(a.android_internal) / "settings");
    CHECK(fs::path(p.saves) == fs::path(a.android_internal) / "saves");
    CHECK(fs::path(p.game) == fs::path(a.android_external) / "game");

    PathEnvironment web;
    web.os = Os::Web;
    web.web_root = "/persist/";
    p = resolve_paths(web);
    CHECK(fs::path(p.settings) == fs::path("/persist") / "settings");
    CHECK(fs::path(p.saves) == fs::path("/persist") / "saves");
    CHECK(fs::path(p.game) == fs::path("/persist") / "game");

    // No folder to be had: empty, not a relative path in the working folder.
    PathEnvironment none;
    none.os = Os::Linux;
    p = resolve_paths(none);
    CHECK(p.settings.empty() && p.saves.empty() && p.game.empty());
    // Gaius's folders are never the game's own, where the original writes.
    p = resolve_paths(w);
    CHECK(p.saves != p.game && p.settings != p.game);
}

void test_ui_settings_file() {
    std::printf("test_ui_settings_file (gaius.cfg: round trip, defaults, bad values ignored)\n");
    using namespace gaius::ui;
    Settings s;
    s.window_mode = WindowModeSetting::Borderless;
    s.ui_scale = 3;
    s.frame_cap = 60;
    s.music_volume = 40;
    s.effects_volume = 70;
    s.language = "de";
    s.game_dir = "D:\\Games\\Caesar";
    s.gamepad_cursor = false;
    s.edge_scroll = false;
    s.cursor = CursorStyle::Original;
    s.keys["cycle_tool"] = "Q";
    s.buttons["menu"] = "guide";
    const Settings r = parse_settings(settings_text(s));
    CHECK(r.window_mode == s.window_mode && r.ui_scale == 3 && r.frame_cap == 60 && r.music_volume == 40 &&
          r.effects_volume == 70 && r.language == "de" && r.game_dir == s.game_dir && !r.gamepad_cursor && !r.edge_scroll &&
          r.cursor == CursorStyle::Original && r.keys == s.keys && r.buttons == s.buttons);
    const Settings d = parse_settings("# nothing\nui_scale = 9\nframe_cap = 75\nmusic_volume = -3\nwindow_mode = x\n"
                                      "unknown = 1\nnot a line\n");
    const Settings defaults;
    CHECK(d.ui_scale == defaults.ui_scale && d.frame_cap == defaults.frame_cap &&
          d.music_volume == defaults.music_volume && d.window_mode == defaults.window_mode);
    const fs::path tmp = fs::temp_directory_path() / "gaius_test_settings.cfg";
    CHECK(save_settings(tmp.string(), s));
    Settings loaded;
    CHECK(load_settings(tmp.string(), loaded) && loaded.ui_scale == 3 && loaded.keys == s.keys);
    std::error_code ec;
    fs::remove(tmp, ec);
    CHECK(!load_settings(tmp.string(), loaded));
}

void test_ui_strings() {
    std::printf("test_ui_strings (language files: English as the key, partial translations)\n");
    using namespace gaius::ui;
    const Catalog c = parse_catalog("de", "\xEF\xBB\xBF# language = Deutsch\n# a comment\nSave the game = Spiel speichern\n"
                                          "Load = Laden\nbroken line\nEmpty =  \n");
    CHECK(c.code == "de" && c.name == "Deutsch" && c.text.size() == 2);
    CHECK(std::string(tr("Save the game")) == "Save the game");  // English until a catalog is set
    set_catalog(c);
    CHECK(std::string(tr("Save the game")) == "Spiel speichern" && tr(std::string("Load")) == "Laden");
    CHECK(std::string(tr("Not translated")) == "Not translated");
    set_catalog(Catalog{"en", "English", {}});
    CHECK(std::string(tr("Load")) == "Load");
    // The shipped files parse, and every language listed has a file.
    const fs::path lang = fs::path(__FILE__).parent_path().parent_path() / "lang";
    const std::string index = [&] {
        std::ifstream f(lang / "languages.txt", std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    }();
    CHECK(!index.empty());
    std::istringstream codes(index);
    std::string code;
    int listed = 0;
    while (std::getline(codes, code)) {
        while (!code.empty() && (code.back() == '\r' || code.back() == ' ')) code.pop_back();
        if (code.empty() || code[0] == '#' || code == "en") continue;
        ++listed;
        std::ifstream f(lang / (code + ".txt"), std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        const Catalog lc = parse_catalog(code, text);
        CHECK(!lc.text.empty() && lc.name != code);
        // The copy built into the program is the file's text, byte for byte.
        CHECK(embedded_language_file(code + ".txt") == text);
    }
    CHECK(listed >= 1);
    CHECK(embedded_language_file("languages.txt") == index);
    CHECK(embedded_language_file("template.txt").empty() && embedded_language_file("nonsense.txt").empty());
}

void test_touch_scale_and_slots() {
    std::printf("test_touch_scale_and_slots (a phone's toolbar: the original's bar, a whole slot to press)\n");
    using namespace gaius::ui;
    using gaius::systems::construction::CommandId;
    CHECK(touch_scale(2400, 1080) == 1 && touch_scale(1920, 1080) == 1 && touch_scale(2560, 1600) == 1);
    CHECK(touch_scale(1280, 800) == 1 && touch_scale(1600, 720) == 1 && touch_scale(960, 600) == 1);
    CHECK(touch_scale(800, 480) == 2 && touch_scale(640, 400) == 2);
    // At 1x with touch, the bar answers in the whole 24 px slot, as high as the panel; without touch only on the icon.
    const CommandId ring[] = {CommandId::Road, CommandId::Wall, CommandId::Well};
    Metrics touch = metrics_for_scale(1);
    touch.touch = true;
    const Toolbar finger(ring, 3, touch, 320, 200, true);
    const Toolbar mouse(ring, 3, metrics_for_scale(1), 320, 200, true);
    CHECK(finger.original_bar() && mouse.original_bar());
    const Rect icon = mouse.button(2);
    CHECK(mouse.hit_test(icon.x + icon.w / 2, icon.y + icon.h / 2) == 2);
    CHECK(mouse.hit_test(icon.x + icon.w + 3, icon.y + icon.h / 2) == -1);   // beside the icon: nothing
    CHECK(mouse.hit_test(icon.x + icon.w / 2, mouse.panel().y + 1) == 2);    // above it, in the panel: the original's
                                                                               // own hit area (findings section 55)
    CHECK(finger.hit_test(icon.x + icon.w + 3, icon.y + icon.h / 2) == 2);   // a finger beside it still gets it
    CHECK(finger.hit_test(icon.x + icon.w / 2, finger.panel().y + 1) == 2);  // and above, in the panel
    CHECK(finger.hit_test(icon.x + icon.w + 6, icon.y + 4) == 3);            // the next slot starts 4 px before its icon
    CHECK(finger.hit_test(finger.button(0).x - 3, finger.button(0).y + 2) == 0);
    CHECK(finger.hit_test(2, finger.panel().y + 2) == -1);                   // left of the first slot
}

void test_touch_hud() {
    std::printf("test_touch_hud (the touch buttons beside the picture, a held finger, finger slack)\n");
    using namespace gaius::ui;
    // Sizes: about 9 mm, whole steps of the 32 px picture.
    CHECK(hud_button_px(2400, 1080) == 160 && hud_button_px(1600, 720) == 96 && hud_button_px(640, 400) == 64);

    HudState all;
    all.map = all.back = all.armed = all.undo = true;
    const auto apart = [](const HudLayout& l, int w, int h) {
        for (size_t i = 0; i < l.items.size(); ++i) {
            const Rect a = l.items[i].r;
            if (a.x < 0 || a.y < 0 || a.x + a.w > w || a.y + a.h > h) return false;
            for (size_t j = i + 1; j < l.items.size(); ++j) {
                const Rect b = l.items[j].r;
                if (a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h) return false;
            }
        }
        return true;
    };
    // 2400 x 1080 and 1600 x 720: bars both sides, nothing over the picture (1728 and 1152 wide).
    for (const auto& [w, h, pic] : {std::array<int, 3>{2400, 1080, 1728}, std::array<int, 3>{1600, 720, 1152}}) {
        const HudLayout l = hud_layout(w, h, all);
        CHECK(!l.overlay && l.margin_left == 0 && l.margin_right == 0 && l.items.size() == 6 && apart(l, w, h));
        for (const HudItem& i : l.items) CHECK(i.r.x + i.r.w <= (w - pic) / 2 || i.r.x >= (w + pic) / 2);
        for (size_t k = 0; k < l.items.size(); ++k) {
            const Rect r = l.items[k].r;
            CHECK(hud_hit(l, r.x + r.w / 2, r.y + r.h / 2) == static_cast<int>(k));
        }
        CHECK(hud_hit(l, w / 2, h / 2) == -1);
    }
    // 16:9: room on one side only once the picture moves over.
    const HudLayout one = hud_layout(1920, 1080, all);
    CHECK(!one.overlay && one.margin_right > 0 && one.margin_left == 0 && apart(one, 1920, 1080));
    for (const HudItem& i : one.items) CHECK(i.r.x >= (1920 - one.margin_right - 1728) / 2 + 1728);
    // 16:10: none; the column lies over the picture's right edge, between the corner and the bar.
    const HudLayout over = hud_layout(1280, 800, all);
    CHECK(over.overlay && over.margin_right == 0 && apart(over, 1280, 800));
    for (const HudItem& i : over.items) CHECK(i.r.y >= 34 * 4 && i.r.y + i.r.h <= 174 * 4 && i.r.x + i.r.w <= 1280);
    // Only what the screen offers.
    HudState page;
    page.back = true;
    const HudLayout p = hud_layout(2400, 1080, page);
    CHECK(p.items.size() == 1 && p.items[0].id == HudButton::Back);
    CHECK(hud_layout(2400, 1080, HudState{}).items.empty());
    // Back keeps its place as other buttons come and go.
    const HudLayout full = hud_layout(2400, 1080, all);
    for (const HudItem& i : full.items)
        if (i.id == HudButton::Back) CHECK(i.r.x == p.items[0].r.x && i.r.y == p.items[0].r.y);
    CHECK(hud_picture(HudButton::Speed, all, nullptr, false).size() == 32u * 32u * 3u);
    CHECK(next_touch_speed(0) == 10 && next_touch_speed(50) == 70 && next_touch_speed(100) == 10);

    LongPress lp;
    lp.down(100, 100, 1000);
    CHECK(!lp.poll(1000 + kLongPressMs - 1));
    lp.move(105, 100, 20);
    CHECK(lp.poll(1000 + kLongPressMs) && !lp.poll(1000 + 2 * kLongPressMs));  // once
    lp.up();
    lp.down(100, 100, 5000);
    lp.move(160, 100, 20);
    CHECK(!lp.poll(9000));  // a drag
    lp.up();
    lp.down(100, 100, 5000);
    lp.down(300, 100, 5010);
    lp.up();
    CHECK(!lp.poll(9000) && lp.fingers == 1);  // two fingers, even after one lifts
    lp.up();

    CHECK(confirm_hit(Rect{32, 32, 16, 16}, 32, 32, 5) && confirm_hit(Rect{32, 32, 16, 16}, 52, 40, 5) &&
          !confirm_hit(Rect{32, 32, 16, 16}, 53, 40, 5));
    CHECK(snap_zoom(1.3) == 1.0 && snap_zoom(1.6) == 2.0 && snap_zoom(0.6) == 0.5 && snap_zoom(0.8) == 1.0 &&
          snap_zoom(3.4) == 3.0);

    // A finger beside an original button, or a page's, still gets it.
    const std::vector<Button> two = {{2, 2, 0, 0, ButtonMode::Momentary}, {5, 2, 0, 0, ButtonMode::Momentary}};
    int x = 28, y = 40;
    snap_to_button(two, 8, x, y);
    CHECK(button_at(two, x, y) == 0);
    x = 64, y = 40;
    snap_to_button(two, 8, x, y);
    CHECK(x == 64 && button_at(two, x, y) == -1);
    Page pg;
    pg.title = "T";
    pg.rows.push_back({"Speed", "50", 1, 2});
    pg.buttons.push_back({"Back", 3});
    Metrics m = metrics_for_scale(1);
    const PanelLayout mouse = layout(pg, m, 320, 200);
    m.touch = true;
    const PanelLayout finger = layout(pg, m, 320, 200);
    CHECK(finger.rows[0].h > mouse.rows[0].h && finger.up[0].w > mouse.up[0].w);
    const Rect b = finger.buttons[0];
    CHECK(hit_test(pg, finger, b.x + b.w + 4, b.y + 2) == -1 && hit_test_near(pg, finger, b.x + b.w + 4, b.y + 2, 8) == 3);
    CHECK(hit_test_near(pg, finger, 160, 100, 8) == -1);
}

void test_pad_glyphs() {
    std::printf("test_pad_glyphs (gamepad buttons drawn as pictures, inside a panel's text)\n");
    using namespace gaius::ui;
    for (char c : std::string("abxylrLRstud<>vmgefhi")) {
        CHECK(is_pad_code(c));
        CHECK(pad_glyph_w(c, 1) >= 9 && pad_glyph_h(c, 1) >= 7 && pad_glyph_w(c, 2) == 2 * pad_glyph_w(c, 1));
    }
    CHECK(!is_pad_code('z') && pad_glyph_w('z', 1) == 0 && pad_glyph_h('z', 1) == 0);
    const auto count_colour = [](const std::vector<uint8_t>& img, int rgb) {  // 0 green, 1 red, 2 blue, 3 yellow
        int n = 0;
        for (size_t i = 0; i + 2 < img.size(); i += 3) {
            const int r = img[i], g = img[i + 1], b = img[i + 2];
            if (rgb == 0 && g > r + 60 && g > b + 60) ++n;
            if (rgb == 1 && r > g + 90 && r > b + 90) ++n;
            if (rgb == 2 && b > r + 90 && b > g + 40) ++n;
            if (rgb == 3 && r > 200 && g > 170 && b < 110) ++n;
        }
        return n;
    };
    // The four face buttons wear their colours.
    int colours[4] = {};
    for (int k = 0; k < 4; ++k) {
        std::vector<uint8_t> img(20 * 20 * 3, 0);
        draw_pad_glyph(img, 20, 20, 5, 5, "abxy"[k], 1);
        for (int c = 0; c < 4; ++c) colours[c] += count_colour(img, c) > 0 ? 1 : 0;
    }
    CHECK(colours[0] >= 1 && colours[1] >= 1 && colours[2] >= 1 && colours[3] >= 1);
    // Clipped at every edge, nothing breaks.
    std::vector<uint8_t> edge(20 * 20 * 3, 0);
    draw_pad_glyph(edge, 20, 20, 18, 18, 'L', 2);
    draw_pad_glyph(edge, 20, 20, -5, -5, 'R', 3);
    draw_pad_glyph(edge, 20, 20, 3, 3, 'z', 1);  // unknown: nothing
    // A panel row whose value holds two glyphs draws both, to the right of its label.
    Page page;
    page.title = "Keys";
    page.rows.push_back({"Select", pad_markup('a') + pad_markup('b')});
    const Metrics m = metrics_for_scale(1);
    const PanelLayout lay = layout(page, m, 320, 200);
    std::vector<uint8_t> frame(320 * 200 * 3, 0);
    render(page, lay, frame, 320, 200, m, nullptr, -1);
    const Rect row = lay.rows[0];
    std::vector<uint8_t> strip;
    for (int y = row.y - 2; y < row.y + row.h + 2; ++y)
        strip.insert(strip.end(), frame.begin() + (y * 320 + row.x) * 3, frame.begin() + (y * 320 + row.x + row.w) * 3);
    CHECK(count_colour(strip, 0) > 0 && count_colour(strip, 1) > 0);
    // Settings > Keys is marked so the controller page is shown once.
    CHECK(!Settings{}.pad_hints_seen);
    Settings s;
    s.pad_hints_seen = true;
    CHECK(parse_settings(settings_text(s)).pad_hints_seen && !parse_settings("ui_scale = 2\n").pad_hints_seen);
}

void test_settings_page_rows() {
    std::printf("test_settings_page_rows (the Settings screen's arrows change both settings files)\n");
    namespace viewer = gaius::viewer;
    using viewer::SettingRow;
    gaius::ui::Settings s;
    gaius::ui::GameOptions o = gaius::ui::default_options();
    bool messages = true;
    const std::vector<gaius::ui::Catalog> langs = {{"en", "English", {}}, {"de", "Deutsch", {}}};
    const auto down = [](SettingRow r, int i = 0) { return viewer::kActionSettingDown + 2 * viewer::row_id(r, i); };
    const auto up = [](SettingRow r, int i = 0) { return viewer::kActionSettingDown + 2 * viewer::row_id(r, i) + 1; };
    CHECK(viewer::adjust_setting(down(SettingRow::GameSpeed), s, o, messages, langs) && o.speed() == 90);
    viewer::adjust_setting(up(SettingRow::GameSpeed), s, o, messages, langs);
    viewer::adjust_setting(up(SettingRow::GameSpeed), s, o, messages, langs);
    CHECK(o.speed() == 100);  // clamped
    viewer::adjust_setting(up(SettingRow::Tunes), s, o, messages, langs);
    CHECK(!o.tunes());
    viewer::adjust_setting(down(SettingRow::CitySounds), s, o, messages, langs);
    CHECK(o.city_sounds_off());
    viewer::adjust_setting(up(SettingRow::Messages), s, o, messages, langs);
    CHECK(!messages);
    viewer::adjust_setting(down(SettingRow::MusicVolume), s, o, messages, langs);
    CHECK(s.music_volume == 90);
    viewer::adjust_setting(down(SettingRow::WindowMode), s, o, messages, langs);
    CHECK(s.window_mode == gaius::ui::WindowModeSetting::Fullscreen);  // wraps
    viewer::adjust_setting(down(SettingRow::UiScale), s, o, messages, langs);
    CHECK(s.ui_scale == 4);
    viewer::adjust_setting(up(SettingRow::FrameRate), s, o, messages, langs);
    CHECK(s.frame_cap == 30);
    viewer::adjust_setting(up(SettingRow::Language), s, o, messages, langs);
    CHECK(s.language == "de");
    int capture = -1;
    CHECK(!viewer::adjust_setting(up(SettingRow::Binding, 2), s, o, messages, langs, &capture) && capture == 5);
    CHECK(!viewer::adjust_setting(123, s, o, messages, langs));
}

void test_safety_net_settings() {
    std::printf("test_safety_net_settings (config_version, kept unknown keys, Autosave and Pause when away)\n");
    using namespace gaius::ui;
    namespace viewer = gaius::viewer;
    const Settings defaults;
    CHECK(defaults.autosave_years == 1 && defaults.pause_unfocused && defaults.file_version == kConfigVersion);
    CHECK(defaults.tribune_auto && parse_settings("tribune_auto = 0\n").tribune_auto == false);
    CHECK(parse_settings(settings_text(Settings{})).tribune_auto && parse_settings("ui_scale = 2\n").tribune_auto);
    // The file says which layout it has, and reads back as current.
    const std::string text = settings_text(defaults);
    CHECK(text.find("config_version = " + std::to_string(kConfigVersion)) != std::string::npos);
    CHECK(parse_settings(text).file_version == kConfigVersion);
    // A file from before versions (none written) says 0 and still loads.
    const Settings old = parse_settings("ui_scale = 2\nlanguage = de\n");
    CHECK(old.file_version == 0 && old.ui_scale == 2 && old.language == "de" && old.autosave_years == 1 &&
          old.pause_unfocused);
    // The two new settings round trip; a value that is not one of the choices keeps the default.
    Settings s;
    s.autosave_years = 5;
    s.pause_unfocused = false;
    const Settings r = parse_settings(settings_text(s));
    CHECK(r.autosave_years == 5 && !r.pause_unfocused);
    CHECK(parse_settings("autosave_years = 2\n").autosave_years == defaults.autosave_years);
    // A newer Gaius's keys are kept and written back; a known key with a bad value is not "unknown".
    const Settings newer = parse_settings("config_version = 7\nfuture_option = on\nui_scale = 3\nui_scale = 9\n");
    CHECK(newer.file_version == 7 && newer.ui_scale == 3 && newer.unknown.size() == 1 &&
          newer.unknown.at("future_option") == "on");
    CHECK(settings_text(newer).find("future_option = on") != std::string::npos);
    CHECK(parse_settings("ui_scale = 9\nkey.cycle_tool = Q\n").unknown.empty());
    // Written through a temporary file that is gone afterwards.
    const fs::path tmp = fs::temp_directory_path() / "gaius_test_settings_atomic.cfg";
    CHECK(save_settings(tmp.string(), s) && save_settings(tmp.string(), newer));
    Settings loaded;
    CHECK(load_settings(tmp.string(), loaded) && loaded.ui_scale == 3 && loaded.unknown.count("future_option") == 1);
    CHECK(!fs::exists(tmp.string() + ".tmp"));
    std::error_code ec;
    fs::remove(tmp, ec);
    // The Settings screen's Autosave row steps through off / each year / every 3 / every 5 years, wrapping.
    GameOptions o = default_options();
    bool messages = true;
    Settings t;
    const int down = viewer::kActionSettingDown + 2 * viewer::row_id(viewer::SettingRow::Autosave);
    const int up = down + 1;
    CHECK(t.autosave_years == 1);
    viewer::adjust_setting(up, t, o, messages, {});
    CHECK(t.autosave_years == 3);
    viewer::adjust_setting(up, t, o, messages, {});
    CHECK(t.autosave_years == 5);
    viewer::adjust_setting(up, t, o, messages, {});
    CHECK(t.autosave_years == 0);  // wraps to off
    viewer::adjust_setting(down, t, o, messages, {});
    CHECK(t.autosave_years == 5);
    viewer::adjust_setting(viewer::kActionSettingDown + 2 * viewer::row_id(viewer::SettingRow::PauseUnfocused), t, o,
                           messages, {});
    CHECK(!t.pause_unfocused);
    CHECK(t.tribune_auto);
    viewer::adjust_setting(viewer::kActionSettingDown + 2 * viewer::row_id(viewer::SettingRow::TribuneAuto), t, o,
                           messages, {});
    CHECK(!t.tribune_auto && !parse_settings(settings_text(t)).tribune_auto);
}

void test_save_slots() {
    std::printf("test_save_slots (quick and automatic saves: names, rotation, newest first; saves written whole)\n");
    namespace viewer = gaius::viewer;
    namespace fmt_save = gaius::formats::save;
    CHECK(viewer::slot_file_name(0) == "CAESAR01.SAV" && viewer::slot_file_name(7) == "CAESAR08.SAV");
    CHECK(viewer::quicksave_file_name() == "QUICKSAV.SAV" && viewer::autosave_file_name(0) == "AUTOSAV1.SAV" &&
          viewer::autosave_file_name(2) == "AUTOSAV3.SAV");

    const fs::path dir = fs::temp_directory_path() / "gaius_test_save_slots";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    CHECK(viewer::recoverable_saves(dir).empty() && viewer::next_autosave(dir) == 0);
    // The slots' names: none to begin with, kept by slot, and an emptied one is forgotten.
    {
        std::vector<std::string> names = viewer::read_slot_names(dir, 8);
        CHECK(names.size() == 8 && names[0].empty());
        names[2] = "Before the war";
        names[7] = "Livia";
        CHECK(viewer::write_slot_names(dir, names));
        names = viewer::read_slot_names(dir, 8);
        CHECK(names[2] == "Before the war" && names[7] == "Livia" && names[0].empty() && names[3].empty());
        names[2].clear();
        viewer::write_slot_names(dir, names);
        CHECK(viewer::read_slot_names(dir, 8)[2].empty() && viewer::read_slot_names(dir, 8)[7] == "Livia");
        fs::remove(dir / viewer::kSlotNamesFile, ec);
    }
    const auto touch = [&](const std::string& name, int minutes_ago) {
        std::ofstream(dir / name, std::ios::binary) << "x";
        fs::last_write_time(dir / name, fs::file_time_type::clock::now() - std::chrono::minutes(minutes_ago));
    };
    touch(viewer::autosave_file_name(0), 30);
    touch(viewer::autosave_file_name(1), 10);
    CHECK(viewer::next_autosave(dir) == 2);  // a missing one first
    touch(viewer::autosave_file_name(2), 20);
    CHECK(viewer::next_autosave(dir) == 0);  // then the one written longest ago
    touch(viewer::quicksave_file_name(), 5);
    touch(viewer::slot_file_name(3), 1);  // a player's slot is not listed
    using viewer::SaveKind;
    auto list = viewer::recoverable_saves(dir);
    CHECK(list.size() == 4 && list[0].kind == SaveKind::Quick && list[1].kind == SaveKind::Auto &&
          list[1].index == 1 && list[2].index == 2 && list[3].index == 0);
    touch(viewer::autosave_file_name(0), 0);  // written now: the next to go is the one from 20 minutes ago
    CHECK(viewer::next_autosave(dir) == 2);
    touch(viewer::away_save_file_name(), 2);  // the away save is listed, in its place by time, and is not an autosave slot
    list = viewer::recoverable_saves(dir);
    CHECK(list.size() == 5 && list[0].index == 0 && list[0].kind == SaveKind::Auto && list[1].kind == SaveKind::Away &&
          list[2].kind == SaveKind::Quick && list[3].index == 1 && list[4].index == 2);
    CHECK(viewer::next_autosave(dir) == 2);
    // The fingerprint tells a changed city from an unchanged one, and is never 0 (which means "never saved").
    const std::vector<uint8_t> bytes_a(57126, 0x11);
    std::vector<uint8_t> bytes_b = bytes_a;
    bytes_b[40000] ^= 1;
    CHECK(viewer::save_fingerprint(bytes_a) == viewer::save_fingerprint(std::vector<uint8_t>(57126, 0x11)) &&
          viewer::save_fingerprint(bytes_a) != viewer::save_fingerprint(bytes_b) &&
          viewer::save_fingerprint(bytes_a) != 0 && viewer::save_fingerprint({}) != 0);

    // The year counter: each turn counts down; due when it reaches 0, and the interval starts again.
    int countdown = 3;
    CHECK(!viewer::autosave_due(countdown, 3) && !viewer::autosave_due(countdown, 3) &&
          viewer::autosave_due(countdown, 3) && countdown == 3);
    countdown = 1;
    CHECK(viewer::autosave_due(countdown, 1) && viewer::autosave_due(countdown, 1));  // each year
    countdown = 5;
    CHECK(viewer::autosave_due(countdown, 1) && countdown == 1);  // the setting was shortened: no waiting out the old one
    countdown = 1;
    CHECK(!viewer::autosave_due(countdown, 0));  // off

    // The Load page's "Autosaves" page has its own title and keeps the buttons it is given.
    CHECK(viewer::files_page(false, {{"Back", viewer::kActionBack}}, true).title == "Autosaves");
    CHECK(viewer::files_page(false, {}).title == "Load a game");

    // A save is written whole: the temporary is renamed over the old file and does not outlive the write, and a write
    // that cannot start leaves the old file as it was.
    fmt_save::SaveFile a, b;
    a.raw.assign(fmt_save::kSaveSize, 0x11);
    b.raw.assign(fmt_save::kSaveSize, 0x22);
    const std::string path = (dir / "CAESAR01.SAV").string();
    fmt_save::write(a, path);
    fmt_save::write(b, path);
    CHECK(fmt_save::load(path).raw == b.raw && !fs::exists(path + ".tmp"));
    fs::create_directories(path + ".tmp");  // the temporary's name is taken by a folder: the write cannot start
    bool threw = false;
    try {
        fmt_save::write(a, path);
    } catch (const gaius::formats::FormatError&) {
        threw = true;
    }
    CHECK(threw && fmt_save::load(path).raw == b.raw);
    fs::remove_all(dir, ec);
}

void test_gtl_library() {
    std::printf("test_gtl_library (SAMPLE.AD: 162 timbres; every tune's TIMB list is in it)\n");
    const char* assets = std::getenv("GAIUS_TEST_ASSETS");
    if (!assets) {
        skip("GAIUS_TEST_ASSETS not set");
        return;
    }
    const std::vector<gtl::Timbre> lib = gtl::load((fs::path(assets) / "SAMPLE.AD").string());
    CHECK(lib.size() == 162);
    CHECK(std::all_of(lib.begin(), lib.end(), [](const gtl::Timbre& t) { return t.data.size() == 14 && t.data[0] == 14; }));
    int tunes = 0, started = 0;
    for (const auto& entry : fs::directory_iterator(assets)) {
        std::string ext = entry.path().extension().string();
        for (char& c : ext) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (ext != ".XMI") continue;
        ++tunes;
        RegLog log;
        gaius::audio::AilXmidi driver(log.fn());
        driver.init();
        if (!driver.register_sequence(gaius::formats::xmi::read_file(entry.path().string()))) continue;
        bool complete = true;
        for (int r = driver.request(); r != -1 && complete; r = driver.request()) {
            const auto it = std::find_if(lib.begin(), lib.end(), [&](const gtl::Timbre& t) {
                return t.bank == (r >> 8) && t.patch == (r & 0xFF);
            });
            if (it == lib.end()) {
                complete = false;
            } else {
                driver.install_timbre(it->bank, it->patch, it->data);
            }
        }
        if (complete) ++started;
    }
    CHECK(tunes == 14 && started == 14);
}

void test_ail_driver_registers() {
    std::printf("test_ail_driver_registers (YAMAHA.INC: reset, a note's registers, pitch, level, voice robbing)\n");
    using gaius::audio::AilXmidi;
    RegLog log;
    AilXmidi d(log.fn());
    d.init();
    // reset_synth writes 0x01-0xF5 first.
    CHECK(log.writes.size() >= 0xF5 && log.writes[0] == std::make_pair(0x01, 0x20) &&
          log.writes[3] == std::make_pair(0x04, 0x60));
    CHECK(wrote(log, 0xBD, 0xC0) && wrote(log, 0x43, 63) && wrote(log, 0x63, 255));

    d.install_timbre(0, 5, kTestTimbre);
    d.send(0xC1, 5, 0);
    log.writes.clear();
    d.send(0x91, 60, 127);
    // update_voice with every register flagged, on voice 0. Volume 127 x
    // expression 127: (16129 x 2) >> 8 = 126, rounded up to 127; with velocity
    // 127 (vel_graph[15]) 127 again, so the carrier keeps its level: 63 x 127 /
    // 127, attenuation 0, with KSL 0x40. The modulator of an FM timbre isn't
    // scaled.
    const std::vector<std::pair<int, int>> expect = {
        {0x20, 0x21}, {0x23, 0x31}, {0x40, 0x10}, {0x43, 0x40}, {0x60, 0xF2}, {0x63, 0xF3}, {0x80, 0x74},
        {0x83, 0x75}, {0xE3, 0x02}, {0xE0, 0x01}, {0xC0, 0x06}, {0xA0, 0xB2}, {0xB0, 0x2E}};
    CHECK(log.writes == expect);  // middle C: F-number 0x2B2, block 3, key on
    log.writes.clear();
    d.send(0x81, 60, 0);
    CHECK(log.writes.size() == 1 && log.writes[0] == std::make_pair(0xB0, 0x0E));

    // A bend of 0x555 above centre: >> 5 = 0x2A, x 12 = 0x1F8 sixteenths.
    // (48 << 8) + 0x1F8 + 8 = 0x3200 >> 4 = 800: note 50 (D), 0x306, block 3.
    // The rover gives the next note voice 1.
    d.send(0xE1, 0x55, 0x4A);
    log.writes.clear();
    d.send(0x91, 60, 127);
    CHECK(log.writes.size() >= 2 && log.writes[log.writes.size() - 2] == std::make_pair(0xA1, 0x06) &&
          log.writes.back() == std::make_pair(0xB1, 0x2F));
    d.send(0xE1, 0x00, 0x40);
    d.send(0x81, 60, 0);

    // Velocity 1 -> vel_graph[0] = 82: 127 x 82 -> 81, rounded up to 82;
    // 63 x 82 / 127 = 40, so
    // attenuation 23 on voice 2's carrier (register 0x45).
    log.writes.clear();
    d.send(0x91, 64, 1);
    CHECK(wrote(log, 0x45, 0x40 | 23));
    d.send(0x81, 64, 0);

    // Nine voices: the tenth note robs the lowest-priority voiced slot -- all
    // equal, so the last one found, the ninth note's -- and that note ends.
    RegLog vlog;
    AilXmidi v(vlog.fn());
    v.init();
    v.install_timbre(0, 5, kTestTimbre);
    v.send(0xC1, 5, 0);
    for (int k = 0; k < 9; ++k) v.send(0x91, static_cast<uint8_t>(60 + k), 100);
    bool nine = true;
    for (int s = 0; s < 9; ++s) nine = nine && !v.slot_free(s) && v.slot_voice(s) == s;
    CHECK(nine);
    v.send(0x91, 69, 100);
    CHECK(v.slot_free(8) && !v.slot_free(9) && v.slot_voice(9) == 8 && v.slot_voice(0) == 0);

    // Channels 1 and 11-16 play nothing; channel 10 needs bank 127, patch = key,
    // and plays the timbre's note.
    RegLog quiet;
    AilXmidi q(quiet.fn());
    q.init();
    q.install_timbre(0, 5, kTestTimbre);
    q.send(0xC0, 5, 0);
    q.send(0xCA, 5, 0);
    quiet.writes.clear();
    q.send(0x90, 60, 127);
    q.send(0x9A, 60, 127);
    q.send(0x99, 36, 127);
    CHECK(key_ons(quiet) == 0);
    std::vector<uint8_t> drum = kTestTimbre;
    drum[2] = 50;
    q.install_timbre(127, 36, drum);
    q.send(0x99, 36, 127);
    CHECK(key_ons(quiet) == 1 && quiet.writes.size() >= 2 &&
          quiet.writes[quiet.writes.size() - 2] == std::make_pair(0xA0, 0x06));
}

void test_ail_sequencer() {
    std::printf("test_ail_sequencer (XMIDI.ASM: requests, intervals, note durations, FOR/NEXT, the end)\n");
    using gaius::audio::AilXmidi;
    RegLog log;
    AilXmidi d(log.fn());
    d.init();
    // Program 5, middle C for 5 intervals, 10 intervals, the end.
    const std::vector<uint8_t> xmi = make_xmi({{uint8_t{5}, uint8_t{0}}}, {0xC1, 5, 0x91, 60, 127, 5, 10, 0xFF, 0x2F, 0x00});
    CHECK(d.register_sequence(xmi));
    CHECK(d.request() == 5);
    d.install_timbre(0, 5, kTestTimbre);
    CHECK(d.request() == -1);
    d.start();
    log.writes.clear();
    d.serve();  // the first interval plays the program and the note
    CHECK(key_ons(log) == 1 && d.queued_notes() == 1);
    int off_at = 0, done_at = 0;
    for (int i = 2; i <= 20; ++i) {
        log.writes.clear();
        d.serve();
        for (const auto& [r, val] : log.writes)
            if (r == 0xB0 && !(val & 0x20) && off_at == 0) off_at = i;
        if (d.status() == AilXmidi::kDone && done_at == 0) done_at = i;
    }
    CHECK(off_at == 6);    // a duration of 5 intervals
    CHECK(done_at == 11);  // the end, 10 intervals after the delay byte
    CHECK(d.queued_notes() == 0);

    // FOR 2 ... NEXT: the body plays twice.
    RegLog loop_log;
    AilXmidi l(loop_log.fn());
    l.init();
    l.install_timbre(0, 5, kTestTimbre);
    CHECK(l.register_sequence(
        make_xmi({{uint8_t{5}, uint8_t{0}}}, {0xC1, 5, 0xB1, 116, 2, 0x91, 60, 127, 1, 2, 0xB1, 117, 127, 0xFF, 0x2F, 0})));
    l.start();
    for (int i = 0; i < 20; ++i) l.serve();
    CHECK(key_ons(loop_log) == 2 && l.status() == AilXmidi::kDone);

    // Stopping ends the queued notes.
    RegLog stop_log;
    AilXmidi s(stop_log.fn());
    s.init();
    s.install_timbre(0, 5, kTestTimbre);
    CHECK(s.register_sequence(make_xmi({{uint8_t{5}, uint8_t{0}}}, {0xC1, 5, 0x91, 60, 127, 100, 50, 0xFF, 0x2F, 0})));
    s.start();
    s.serve();
    stop_log.writes.clear();
    s.stop();
    CHECK(s.status() == AilXmidi::kStopped && s.queued_notes() == 0 && stop_log.writes.size() == 1 &&
          stop_log.writes[0] == std::make_pair(0xB0, 0x0E));
    CHECK(!s.register_sequence({'F', 'O', 'R', 'M', 0, 0, 0, 4, 'X', 'D', 'I', 'R'}));
}

void test_game_audio_rules() {
    std::printf("test_game_audio_rules (31E0: the halving, the city sounds, one sound at a time, the options)\n");
    namespace audio = gaius::audio;
    CHECK(audio::halve_sample(0) == 64 && audio::halve_sample(128) == 128 && audio::halve_sample(255) == 191 &&
          audio::halve_sample(100) == 114 && audio::halve_sample(200) == 164);
    namespace sounds = gaius::systems::sounds;
    sounds::CitySoundFlags f;
    CHECK(sounds::city_sound_effect(0, f) == -1);
    f.theatre = f.forum = f.market = f.workshop = f.fountain = f.romans = f.barbarians = f.coliseum = f.hippodrome = true;
    CHECK(sounds::city_sound_effect(0x000, f) == 8 && sounds::city_sound_effect(0x040, f) == 9 &&
          sounds::city_sound_effect(0x080, f) == 10 && sounds::city_sound_effect(0x0C0, f) == 14 &&
          sounds::city_sound_effect(0x100, f) == 19 && sounds::city_sound_effect(0x140, f) == 14 &&
          sounds::city_sound_effect(0x170, f) == 11 && sounds::city_sound_effect(0x1A0, f) == 12 &&
          sounds::city_sound_effect(0x1D0, f) == 13 && sounds::city_sound_effect(0x001, f) == -1);
    // The renderer's flags: what is in view.
    auto st = std::make_unique<CityState>(gaius::model::blank_state());
    st->city.tile[10][10] = 0xF0;
    st->city.tile[40][40] = 0xBB;
    auto& walker = st->objects[3].raw;
    walker[0x06] = 1;
    walker[0x07] = 6;
    walker[0x02] = 15 * 16;
    walker[0x04] = 12 * 16 - 8;
    const sounds::CitySoundFlags view = gaius::render::city_sound_flags(*st, 0, 0, 20, 15);
    CHECK(view.theatre && !view.fountain && view.barbarians && !view.romans);
    const sounds::CitySoundFlags other = gaius::render::city_sound_flags(*st, 30, 30, 20, 15);
    CHECK(!other.theatre && other.fountain && !other.barbarians);

    const char* assets = std::getenv("GAIUS_TEST_ASSETS");
    if (!assets) {
        skip("GAIUS_TEST_ASSETS not set");
        return;
    }
    audio::GameAudio a;
    CHECK(a.load(assets));
    a.play_music("czarjin8.xmi", false);
    CHECK(!a.music_playing());  // tunes off
    a.play_music("czarjin8.xmi", true);
    CHECK(a.music_playing() && a.music_name() == "czarjin8.xmi");
    std::vector<int16_t> buf(4410);
    double energy = 0;
    for (int i = 0; i < 10; ++i) {
        a.render(buf.data(), buf.size(), 44100);
        for (int16_t s : buf) energy += static_cast<double>(s) * s;
    }
    CHECK(energy > 0);
    a.play_effect(0, false);
    CHECK(a.music_playing() && !a.effect_playing());  // effects off
    a.play_effect(0, true);
    CHECK(!a.music_playing() && a.effect_playing());  // an effect stops the music
    a.play_music("czarjin8.xmi", true);
    CHECK(a.music_playing() && !a.effect_playing());  // and the music the effect
    a.play_music("nosuch.xmi", true);
    CHECK(!a.music_playing());  // stopped before the file is looked for
    // RESPONSE.VOC: 636 samples at 8 kHz, about 3506 samples at 44.1 kHz.
    a.play_effect(0, true);
    a.render(buf.data(), 3000, 44100);
    CHECK(a.effect_playing());
    a.render(buf.data(), 1000, 44100);
    CHECK(!a.effect_playing());

    // A tune plays once: CZARJIN8 is 9.6 s of events.
    a.play_music("CZARJIN8.XMI", true);
    std::vector<int16_t> sec(8000);
    int seconds = 0;
    while (a.music_playing() && seconds < 30) {
        a.render(sec.data(), sec.size(), 8000);
        ++seconds;
    }
    CHECK(seconds == 10);
}

void test_simulation_sounds() {
    std::printf("test_simulation_sounds (the effects the simulation asks for, at the original's call sites)\n");
    namespace sounds = gaius::systems::sounds;
    namespace month = gaius::systems::month;
    sounds::take();
    auto f = fresh();
    for (auto& row : f->city.tile) row.fill(0x1D);
    f->city.tile[50][50] = 0xB9;
    apply_water(f->city);
    CHECK(sounds::take() == std::vector<int>{sounds::kWater});
    apply_water(f->city);  // already dry: nothing
    CHECK(sounds::take().empty());

    month::Random random;
    f->city.tile[20][20] = 0xCA;
    burn(f->city, random, 20, 20);
    CHECK(sounds::take() == std::vector<int>{sounds::kFire});
    f->city.tile[21][21] = 0xA8;
    CHECK(clear_area(f->city, random, 21, 21));
    CHECK(sounds::take() == std::vector<int>{sounds::kPutOut});
    f->city.tile[21][21] = 0xAA;  // rubble, not burning
    CHECK(clear_area(f->city, random, 21, 21));
    CHECK(sounds::take().empty());
    f->city.tile[30][30] = 0xCA;
    demolish(f->city, random, 30, 30);
    CHECK(sounds::take() == std::vector<int>{sounds::kDemolish});

    // The message's first frame and the year 0 banner.
    auto st = std::make_unique<CityState>(gaius::model::blank_state());
    set_global_word(*st, 0x6C78, 1);
    set_global_word(*st, 0x6CA2, 5000);
    month::SimState sim;
    sim.speed = 0;
    sim.messages.post(gaius::systems::messages::plain(gaius::systems::messages::Id::SalaryStopped));
    month::run_frame(*st, sim);
    std::vector<int> got = sounds::take();
    CHECK(std::count(got.begin(), got.end(), sounds::kFanfare) == 1);
    month::run_frame(*st, sim);
    got = sounds::take();
    CHECK(std::count(got.begin(), got.end(), sounds::kFanfare) == 0);
    sim.year = 0;
    sim.year_banner = 80;
    month::run_frame(*st, sim);
    got = sounds::take();
    CHECK(std::count(got.begin(), got.end(), sounds::kFanfare) == 1 && sim.year_banner == 79);

    // 0x212A1, each frame: the treasury is held to 0-25000 (the funds were 5000 and stayed so above).
    CHECK(global_word(*st, 0x6CA2) == 5000);
    set_global_word(*st, 0x6CA2, 25001);
    month::run_frame(*st, sim);
    CHECK(global_word(*st, 0x6CA2) == gaius::systems::economy::kFundsCap);
    set_global_word(*st, 0x6CA2, 32000);
    gaius::systems::economy::clamp_funds(*st);
    CHECK(global_word(*st, 0x6CA2) == 25000);
    set_global_word(*st, 0x6CA2, -7);
    gaius::systems::economy::clamp_funds(*st);
    CHECK(global_word(*st, 0x6CA2) == 0);
    set_global_word(*st, 0x6CA2, 5000);
    sounds::take();

    // The battle's message: a sword at 0x73, a war cry at 0x32.
    gaius::ui::BattleScreen b;
    gaius::ui::BattleArt art;
    b.message_timer = 0x74;
    gaius::ui::battle_frame(b, *st, art, false);
    CHECK(sounds::take() == std::vector<int>{sounds::kSword});
    b.message_timer = 0x33;
    gaius::ui::battle_frame(b, *st, art, false);
    CHECK(sounds::take() == std::vector<int>{sounds::kWarCry});
}

void test_cohort2_handover() {
    std::printf("test_cohort2_handover (0x23493 hand-over, 0x23272 take-back, cohort.csr, the offer)\n");
    using namespace gaius::systems;
    const auto setup = []() {
        auto st = std::make_unique<CityState>(gaius::model::blank_state());
        set_global_word(*st, 0x6CA6, 20);
        set_global_word(*st, 0x6C32, -7);
        set_global_word(*st, 0x6C1C, 4);
        battle::load_race(*st);
        auto& c = st->objects[0].raw;
        c[0x06] = 1;
        c[0x07] = province::kCohortType;
        c[0x31] = province::kAttack;
        c[0x2A] = 3;
        c[military::kCohortRegulars] = 4;
        c[military::kCohortIrregulars] = 2;
        c[military::kCohortAuxiliaries] = 1;
        c[military::kCohortMorale] = 5;
        c[0x02] = 0x50;  // x 80: cell 5
        c[0x04] = 0x60;  // y 96: cell 6
        c[0x18] = static_cast<uint8_t>(6 * 40 + 5);
        c[battle::kCohortHomeX] = 9;
        c[battle::kCohortHomeY] = 11;
        set_global_word(*st, military::kRegulars, 10);
        set_global_word(*st, military::kIrregulars, 6);
        set_global_word(*st, military::kAuxiliaries, 3);
        auto& a = st->objects[1].raw;
        a[0x06] = 1;
        a[0x07] = province::kArmyType;
        a[battle::kArmySize] = 6;
        st->empire.cells[6 * 40 + 5] |= 0x80;
        return st;
    };

    auto st = setup();
    battle::hand_over(*st, 0, 1);
    const auto w = [&](uint16_t ds) { return gaius::model::global_word(*st, ds); };
    CHECK(w(battle::kHandoverPending) == 1 && w(battle::kHandoverOutcome) == 0);
    CHECK(w(battle::kHandoverCohort) == 0 && w(battle::kHandoverArmy) == 1);
    CHECK(w(battle::kHandoverRegularsBefore) == 4 && w(battle::kHandoverRegulars) == 4);
    CHECK(w(battle::kHandoverIrregularsBefore) == 2 && w(battle::kHandoverAuxiliaries) == 1);
    CHECK(w(battle::kHandoverMorale) == 5 && w(battle::kHandoverNumber) == 3);
    CHECK(w(battle::kHandoverArmyBefore) == 6 && w(battle::kHandoverArmySize) == 6);
    CHECK(w(battle::kHandoverRace) == w(0x6BD6) && w(battle::kHandoverYear) == -7 &&
          w(battle::kHandoverMonth) == 4 && w(battle::kHandoverProvince) == 20);

    // Cohort 2 never ran: the words come back unchanged and outcome 0 counts
    // as a defeat -- morale 5 - 3, the standard at its fort, the Centuries kept.
    battle::take_back(*st);
    auto& c = st->objects[0].raw;
    CHECK(w(battle::kHandoverPending) == 0);
    CHECK(c[military::kCohortMorale] == 2 && c[0x31] == military::kCohortMobilized);
    CHECK(c[military::kCohortRegulars] == 4 && w(military::kRegulars) == 10);
    CHECK(c[0x02] == 9 * 16 && c[0x04] == 11 * 16 && c[0x12] == 9 && c[0x13] == 11);
    CHECK((st->empire.cells[6 * 40 + 5] & 0x80) == 0);
    CHECK(st->objects[1].raw[0x06] == 1);

    // Cohort 2 reports a victory with Centuries lost: the Legion loses them,
    // the Cohort stops where it stands (no patrol) and the army goes.
    st = setup();
    battle::hand_over(*st, 0, 1);
    set_global_word(*st, battle::kHandoverOutcome, battle::kCohort2Victory);
    set_global_word(*st, battle::kHandoverRegulars, 3);
    set_global_word(*st, battle::kHandoverIrregulars, 0);
    set_global_word(*st, battle::kHandoverMorale, 7);
    set_global_word(*st, battle::kHandoverArmySize, 0);
    battle::take_back(*st);
    auto& v = st->objects[0].raw;
    CHECK(v[military::kCohortRegulars] == 3 && v[military::kCohortIrregulars] == 0 && v[military::kCohortMorale] == 7);
    CHECK(gaius::model::global_word(*st, military::kRegulars) == 9);
    CHECK(gaius::model::global_word(*st, military::kIrregulars) == 4);
    CHECK(gaius::model::global_word(*st, military::kAuxiliaries) == 3);
    CHECK(v[0x31] == military::kCohortMobilized && v[0x12] == 5 && v[0x13] == 6);
    CHECK(st->objects[1].raw[0x06] == 0);

    // cohort.csr.
    const std::string bytes = battle::handover_file_bytes();
    CHECK(bytes.size() == 14 && bytes == std::string("csr0.dat\0start", 14));
    const fs::path tmp = fs::temp_directory_path() / "gaius_test_cohort.csr";
    CHECK(battle::write_handover_file(tmp.string()));
    CHECK(fs::file_size(tmp) == 14 && battle::read_handover_file(tmp.string()) == "csr0.dat");
    std::error_code ec;
    fs::remove(tmp, ec);
    CHECK(battle::read_handover_file(tmp.string()).empty());

    // The offer: a click on its lines asks, elsewhere goes on; the question's
    // Yes and No.
    namespace ui = gaius::ui;
    ui::BattleScreen b;
    b.cohort2 = ui::Cohort2Offer::Offer;
    CHECK(ui::answer_cohort2(b, 100, 0x50, false) == ui::Cohort2Answer::Waiting && b.cohort2 == ui::Cohort2Offer::Question);
    CHECK(ui::answer_cohort2(b, 100, 0x50, false) == ui::Cohort2Answer::Waiting);
    CHECK(ui::answer_cohort2(b, 12 * 16, 6 * 16, false) == ui::Cohort2Answer::Accepted && b.cohort2 == ui::Cohort2Offer::None);
    b.cohort2 = ui::Cohort2Offer::Offer;
    CHECK(ui::answer_cohort2(b, 100, 0x30, false) == ui::Cohort2Answer::Declined);
    b.cohort2 = ui::Cohort2Offer::Offer;
    CHECK(ui::answer_cohort2(b, 100, 0x50, true) == ui::Cohort2Answer::Declined);
    b.cohort2 = ui::Cohort2Offer::Question;
    CHECK(ui::answer_cohort2(b, 12 * 16, 7 * 16, false) == ui::Cohort2Answer::Declined);
}

// Every save keeps its province's race words: the tables must give them.
void test_battle_race_matches_saves() {
    std::printf("test_battle_race_matches_saves (3496:175E/1790 vs each real save's DS:0x6BCE-0x6BDA)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    using namespace gaius::systems;
    for (const char* name : kRealSaves) {
        fs::path p = fs::path(dir) / "gaius_test_saves" / name;
        if (!fs::exists(p)) {
            skip(std::string(name) + " not found");
            continue;
        }
        const auto st = std::make_unique<CityState>(load(save::load(p.string())));
        auto y = std::make_unique<CityState>(*st);
        battle::load_race(*y);
        bool same = true;
        for (uint16_t ds = 0x6BCE; ds <= 0x6BDA; ds += 2) same = same && global_word(*y, ds) == global_word(*st, ds);
        const int race = global_word(*st, 0x6BD6);
        std::printf("  %s: province %d, race %d (%s)\n", name, global_word(*st, 0x6CA6), race,
                    race >= 0 && race < 16 ? battle::kRaces[static_cast<size_t>(race)].name : "?");
        CHECK(same);
    }
}

// 0x26059 on an open province: a Cohort walks to its destination one cell
// every 16 frames, and around an obstacle.
void test_province_movement() {
    std::printf("test_province_movement (0x26059, the province walker)\n");
    using namespace gaius::systems;
    for (const bool obstacle : {false, true}) {
        auto st = std::make_unique<CityState>();
        st->global_words_128.assign(256, 0);
        st->final_state.assign(68, 0);
        st->empire.cells.fill(0x1D);
        if (obstacle) st->empire.cells[5 * 40 + 6] = 0x05;  // blocks everyone
        const int c = actors::spawn(*st, province::kCohortType, 5, 5);
        CHECK(c == 0);
        auto& r = st->objects[static_cast<size_t>(c)].raw;
        r[0x31] = province::kHalt;
        r[0x12] = 8;
        r[0x13] = 5;
        month::Random rnd;
        int arrived_at = 0;
        for (int tick = 1; tick <= 300 && arrived_at == 0; ++tick) {
            province::update_actor(*st, rnd, tick, c);
            const int x = r[0x02] | (r[0x03] << 8), y = r[0x04] | (r[0x05] << 8);
            if (x == 128 && y == 80 && r[0x0F] == 0) arrived_at = tick;
        }
        std::printf("  %s: arrived after %d frames\n", obstacle ? "around an obstacle" : "open ground", arrived_at);
        CHECK(arrived_at > 0);
        if (!obstacle) CHECK(arrived_at == 49);  // cell centres at frames 1, 17, 33, 49
        CHECK(st->empire.cells[5 * 40 + 8] == 0x9D);
        int occupied = 0;
        for (uint8_t v : st->empire.cells) occupied += (v & 0x80) ? 1 : 0;
        CHECK(occupied == 1);
        if (obstacle) CHECK(st->empire.cells[5 * 40 + 6] == 0x05);
    }
}

// Armies: the spawner, marching into the city, pillaging a town, and a
// patrolling Cohort attacking.
void test_province_armies() {
    std::printf("test_province_armies (0x2D6F4 spawner, 0x24B66 march, 0x2D891 invasion, Cohort orders)\n");
    using namespace gaius::systems;
    auto fresh = [] {
        auto st = std::make_unique<CityState>();
        st->global_words_128.assign(256, 0);
        st->final_state.assign(68, 0);
        st->empire.cells.fill(0x1D);
        return st;
    };
    month::Random rnd;

    // The spawner: difficulty 0 at rank 1 sends armies in odd years from year
    // 0 and every time from year 30; the last marker on the map wins.
    {
        auto st = fresh();
        rnd.low7 = 2;
        rnd.walk = 4;
        st->empire.cells[3 * 40 + 4] = 0x59 + 2;
        st->empire.cells[20 * 40 + 21] = province::kCityTile;
        set_global_word(*st, 0x6C30, 1);
        set_global_word(*st, 0x6C32, -1);
        CHECK(province::spawn_army(*st, rnd, 0) == -1);
        set_global_word(*st, 0x6C32, 4);
        CHECK(province::spawn_army(*st, rnd, 0) == -1);
        set_global_word(*st, 0x6C32, 5);
        const int a = province::spawn_army(*st, rnd, 0);
        CHECK(a == 0);
        const auto& r = st->objects[0].raw;
        CHECK(r[0x07] == province::kArmyType && r[0x31] == province::kMarch && r[0x30] == 5);
        CHECK(r[0x12] == 21 && r[0x13] == 20 && (r[0x18] | (r[0x19] << 8)) == 3 * 40 + 4);
        st->empire.cells[30 * 40 + 5] = 0x51 + 2;  // a sea marker later on the map
        set_global_word(*st, 0x6C32, 30);
        const int b = province::spawn_army(*st, rnd, 0);
        CHECK(b == 1 && st->objects[1].raw[0x07] == province::kSeaArmyType);
    }

    // Marching into the city: the army is freed and invaders enter.
    {
        auto st = fresh();
        st->empire.cells[10 * 40 + 12] = province::kCityTile;
        set_global_word(*st, 0x6C30, 2);
        set_global_word(*st, 0x6C3C, 20);
        set_global_word(*st, 0x6BDA, 1);
        st->city.tile[0][25] = 0x30;  // (50,0) isn't open land; (25,0) is
        const int a = actors::spawn(*st, province::kArmyType, 10, 10);
        auto& r = st->objects[static_cast<size_t>(a)].raw;
        r[0x31] = province::kMarch;
        r[0x12] = 12;
        r[0x13] = 10;
        rnd.low7 = 0;
        rnd.walk = 50;
        int invaded_at = 0;
        for (int tick = 1; tick <= 60 && invaded_at == 0; ++tick) {
            province::update_actor(*st, rnd, tick, a);
            if (r[0x07] != province::kArmyType) invaded_at = tick;
        }
        CHECK(invaded_at == 33);
        CHECK(r[0x06] == 1 && r[0x07] == 6 && r[0x31] == 3 && r[0x12] == 50 && r[0x13] == 50);
        CHECK((r[0x02] | (r[0x03] << 8)) == 25 * 16 && st->city.tile[0][25] == 0x1D);
        CHECK(global_word(*st, 0x6C3C) == 10 && global_word(*st, 0x6C84) == 1);
    }

    // Pillaging: blocked by a town, the army lowers its grade.
    {
        auto st = fresh();
        st->empire.cells[10 * 40 + 11] = 0x4C;
        const int a = actors::spawn(*st, province::kArmyType, 10, 10);
        auto& r = st->objects[static_cast<size_t>(a)].raw;
        r[0x31] = province::kMarch;
        r[0x12] = 12;
        r[0x13] = 10;
        rnd.walk = 5;
        province::update_actor(*st, rnd, 1, a);
        CHECK(st->empire.cells[10 * 40 + 11] == 0x7A && r[0x1E] == 0x10 && (r[0x17] & 8));
    }

    // 0x26A8F's jump table (findings section 52): 7 has no class, 8 (roads) is 0x20 and 9 (highways) 0x40.
    CHECK(actors::blocked_class(1) == 0 && actors::blocked_class(2) == 1 && actors::blocked_class(4) == 4);
    CHECK(actors::blocked_class(6) == 0x10 && actors::blocked_class(7) == 0 && actors::blocked_class(8) == 0x20);
    CHECK(actors::blocked_class(9) == 0x40 && actors::blocked_class(10) == 0);

    // What an army does at a wall, a road, a highway and a gate across its way, with the draws that let it.
    {
        struct Case {
            uint8_t tile;
            int low7;
            uint8_t blocked_class;
            uint8_t after;
            int messages;
        };
        const Case cases[] = {
            {0x42, 0x0C, 0x04, 0x1D, 0},  // a wall piece: wrecked at 0x0B-0x0D
            {0x42, 0x10, 0x04, 0x42, 0},  // ... and only then
            {0x36, 0x16, 0x20, 0x1D, 1},  // a road: wrecked at 0x15-0x1F, "approaching your roads" at 0x15-0x18
            {0x36, 0x1C, 0x20, 0x1D, 0},
            {0x6D, 0x1C, 0x40, 0x1D, 1},  // a highway: wrecked at 0x19-0x1F with "approaching your highway"
            {0x6D, 0x16, 0x40, 0x6D, 0},
            {0x44, 0x16, 0x00, 0x44, 0},  // a gate: class 7, which nothing wrecks
            {0x63, 0x21, 0x02, 0x1D, 0},  // a tower on a wall: only at 0x21
        };
        for (const Case& k : cases) {
            auto st = fresh();
            st->empire.cells[10 * 40 + 11] = k.tile;
            const int a = actors::spawn(*st, province::kArmyType, 10, 10);
            auto& r = st->objects[static_cast<size_t>(a)].raw;
            r[0x31] = province::kMarch;
            r[0x12] = 12;
            r[0x13] = 10;
            rnd.walk = 5;
            rnd.low7 = k.low7;
            int posted = 0;
            province::Hooks hooks;
            hooks.message = [&](const messages::Message&) { ++posted; };
            province::update_actor(*st, rnd, 1, a, &hooks);
            CHECK(r[0x1E] == k.blocked_class && (r[0x17] & 8));
            CHECK(st->empire.cells[10 * 40 + 11] == k.after);
            CHECK(posted == k.messages);
        }
    }

    // A patrolling Cohort sees an army within 64 px, attacks, and meets it.
    {
        auto st = fresh();
        const int c = actors::spawn(*st, province::kCohortType, 5, 5);
        const int a = actors::spawn(*st, province::kArmyType, 7, 8);
        auto& r = st->objects[static_cast<size_t>(c)].raw;
        r[0x31] = province::kPatrol;
        r[0x12] = 9;
        r[0x13] = 5;
        r[0x2C] = 5;
        r[0x2D] = 5;
        int battles = 0;
        province::Hooks hooks;
        hooks.battle = [&](CityState&, int cohort, int army) {
            CHECK(cohort == c && army == a);
            ++battles;
        };
        province::update_actor(*st, rnd, 1, c, &hooks);
        CHECK(r[0x31] == province::kAttack && r[0x14] == a && r[0x22] == 9 && r[0x24] == 5);
        for (int tick = 2; tick <= 80 && battles == 0; ++tick) province::update_actor(*st, rnd, tick, c, &hooks);
        CHECK(battles == 1);
        actors::release(*st, a);
        province::update_actor(*st, rnd, 200, c, &hooks);
        CHECK(r[0x31] == province::kPatrol && r[0x12] == 9 && r[0x13] == 5);
    }
}

// The saves' province actors stand where the map marks them, and a marching
// army's destination is the city.
void test_province_matches_saves() {
    std::printf("test_province_matches_saves (province actors vs each real save's map)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    using namespace gaius::systems;
    for (const char* name : kRealSaves) {
        fs::path p = fs::path(dir) / "gaius_test_saves" / name;
        if (!fs::exists(p)) {
            skip(std::string(name) + " not found");
            continue;
        }
        const auto st = std::make_unique<CityState>(load(save::load(p.string())));
        bool marked = true, heading_home = true;
        int armies = 0;
        for (const auto& a : st->objects) {
            if (!a.active() || a.type() < 11 || a.type() > 13) continue;
            marked = marked && (st->empire.cells[a.packed_xy() % 1600] & 0x80);
            if (a.type() == province::kArmyType && a.state() == province::kMarch) {
                ++armies;
                heading_home = heading_home && (st->empire.at(a.raw_y() % 40, a.raw_x() % 40) & 0x7F) == province::kCityTile;
            }
        }
        std::printf("  %s: %d marching armies%s\n", name, armies, marked ? "" : ", an actor's cell unmarked");
        // CAESARXT's army stands on cell 16, whose byte is 0x24 without bit
        // 0x80: something rewrote that terrain byte after the army marked it
        // (the monthly routines at 0x2E0xx write province cells; not read).
        if (std::string(name) != "CAESARXT.SAV") CHECK(marked);
        CHECK(heading_home);

        // The highway's entry point, its link and the monthly pass's counts.
        const int hx = global_word(*st, 0x6C90), hy = global_word(*st, 0x6C8E);
        CHECK(hx >= 0 && hx < 40 && hy >= 0 && hy < 40 && (st->empire.at(hy, hx) & 0x7F) == 0x78);
        auto y = std::make_unique<CityState>(*st);
        province::connect_highway(*y);
        int wear_counter = 0;
        set_global_word(*y, 0x6C88, -1);
        province::monthly_pass(*y, wear_counter);
        CHECK(global_word(*y, 0x6C8C) == global_word(*st, 0x6C8C));
        CHECK(global_word(*y, 0x6C8A) == global_word(*st, 0x6C8A) && global_word(*y, 0x6C86) == global_word(*st, 0x6C86));
    }
}

// 0x2E377's road trace, the towns, the highway and the monthly pass on a
// made-up province.
void test_province_towns() {
    std::printf("test_province_towns (0x2E377 trace, 0x2E249 towns, 0x2E220 highway, 0x2E0BE monthly pass)\n");
    using namespace gaius::systems;
    auto st = std::make_unique<CityState>();
    st->global_words_128.assign(256, 0);
    st->final_state.assign(68, 0);
    st->empire.cells.fill(0x1D);
    auto at = [&](int x, int y) -> uint8_t& { return st->empire.cells[static_cast<size_t>(y * 40 + x)]; };
    at(10, 10) = province::kCityTile;
    for (int x = 11; x <= 14; ++x) at(x, 10) = 0x37;  // an east-west road
    at(15, 10) = 0x61;                                // a small town on it
    at(10, 20) = 0x4C;                                // a large town on its own
    CHECK(province::connected(st->empire, 15, 10, province::kTownRoads));
    CHECK(!province::connected(st->empire, 10, 20, province::kTownRoads));

    int counter = 5;  // wraps to 0: a growing month
    const int linked = province::develop_towns(*st, counter);
    CHECK(linked == 1 && counter == 0 && at(15, 10) == 0x79 && at(10, 20) == 0x7A);
    province::develop_towns(*st, counter);  // linked towns hold, others keep shrinking
    CHECK(at(15, 10) == 0x79 && at(10, 20) == 0x79);
    at(12, 10) = 0x1D;
    CHECK(!province::connected(st->empire, 15, 10, province::kTownRoads));

    // The highway from its entry point: highway pieces only.
    at(0, 5) = 0x78;
    at(1, 5) = 0x6E;
    at(2, 5) = province::kCityTile;
    set_global_word(*st, 0x6C90, 0);
    set_global_word(*st, 0x6C8E, 5);
    province::connect_highway(*st);
    CHECK(global_word(*st, 0x6C8C) == 1);
    at(1, 5) = 0x37;  // an ordinary road doesn't carry it
    province::connect_highway(*st);
    CHECK(global_word(*st, 0x6C8C) == 0);

    // The monthly pass: roads (1,1)-(4,1), the second of them worn away.
    st->empire.cells.fill(0x1D);
    at(1, 1) = 0x37;
    at(2, 1) = 0x37;
    at(3, 1) = 0x38;
    at(4, 1) = 0x62;
    at(5, 5) = 0x9D;
    set_global_word(*st, 0x6C88, 2);
    int wear_counter = 0;
    CHECK(province::monthly_pass(*st, wear_counter));
    CHECK(at(2, 1) == 0x1D && at(5, 5) == 0x1D && wear_counter == 1);
    CHECK(global_word(*st, 0x6C8A) == 4 && global_word(*st, 0x6C86) == 1 - 4);
}

// 0x1548A Fort and the four Cohort orders.
void test_province_commands() {
    std::printf("test_province_commands (0x1548A Fort, 0x1577C-0x15BB1 Cohort orders)\n");
    using namespace gaius::systems;
    auto st = std::make_unique<CityState>();
    st->global_words_128.assign(256, 0);
    st->final_state.assign(68, 0);
    st->empire.cells.fill(0x1D);
    st->empire.cells[2 * 40 + 2] = 0x05;  // sea
    st->empire.cells[0 * 40 + 9] = 0x78;  // the highway's entry
    set_global_word(*st, 0x6C90, 9);
    set_global_word(*st, 0x6C8E, 0);

    CHECK(province::place_fort(*st, 2, 2) == -1);
    CHECK(province::place_fort(*st, 9, 0) == -1);
    const int c = province::place_fort(*st, 5, 6);
    CHECK(c == 0 && st->empire.cells[6 * 40 + 5] == 0x4D);
    const auto& r = st->objects[static_cast<size_t>(c)].raw;
    CHECK(r[0x07] == province::kCohortType && r[0x31] == province::kHalt && r[0x2B] == 5);
    CHECK(r[0x2E] == 5 && r[0x2F] == 6 && r[0x2A] == 1);  // 0 is taken by itself
    CHECK(global_word(*st, 0x6C12) == 1);
    CHECK(province::place_fort(*st, 5, 6) == -1);  // already a fort

    // Orders: a Cohort without men may halt and go home, not patrol or attack.
    const int army = actors::spawn(*st, province::kArmyType, 20, 20);
    CHECK(!province::order_patrol(*st, c, 8, 6, 12, 6));
    CHECK(!province::order_attack(*st, c, army));
    st->objects[static_cast<size_t>(c)].raw[0x20] = 1;
    CHECK(province::order_patrol(*st, c, 8, 6, 12, 6));
    CHECK(r[0x31] == province::kPatrol && r[0x12] == 8 && r[0x13] == 6 && r[0x2C] == 12 && r[0x2D] == 6);
    CHECK(province::order_attack(*st, c, army));
    CHECK(r[0x31] == province::kAttack && r[0x2C] == 0 && r[0x14] == army);
    CHECK(province::order_halt(*st, c));
    CHECK(r[0x31] == province::kHalt && r[0x12] == 5 && r[0x13] == 6);
    CHECK(province::order_go_home(*st, c));
    CHECK(r[0x31] == province::kGoHome && r[0x12] == 5 && r[0x13] == 6);
    st->objects[static_cast<size_t>(c)].raw[0x31] = province::kDemobilized;
    CHECK(!province::order_halt(*st, c) && !province::order_go_home(*st, c));

    province::disband_fort(*st, 5, 6);
    CHECK(st->objects[static_cast<size_t>(c)].raw[0x06] == 0 && global_word(*st, 0x6C12) == 0);
}

// Province construction against the city's auto-tiling, crossings, gates,
// rebuilding and clearing.
void test_province_construction() {
    std::printf("test_province_construction (0x15EF0 road, 0x1645D highway, 0x169A9 wall, 0x15C91 clear)\n");
    using namespace gaius::systems;
    using Built = province::Built;
    auto fresh = [] {
        auto st = std::make_unique<CityState>();
        st->global_words_128.assign(256, 0);
        st->final_state.assign(68, 0);
        st->empire.cells.fill(0x1D);
        set_global_word(*st, 0x6C90, 39);  // the highway's entry, out of the way
        set_global_word(*st, 0x6C8E, 39);
        return st;
    };
    auto cell = [](CityState& s, int x, int y) -> uint8_t& { return s.empire.cells[static_cast<size_t>(y * 40 + x)]; };

    // An L-shaped run with a branch, laid on the city map and on three
    // province maps: the same pieces, the highway's shifted, the wall's mapped.
    const int run[][2] = {{10, 10}, {11, 10}, {12, 10}, {13, 10}, {12, 11}, {12, 12}, {11, 12}};
    auto city = std::make_unique<CityState>();
    for (auto& row : city->city.tile) row.fill(0x1D);
    auto roads = fresh(), highways = fresh(), walls = fresh();
    construction::DragState cd, rd, hd, wd;
    for (const auto& p : run) {
        construction::place_road(city->city, cd, p[0], p[1]);
        CHECK(province::place_province_road(*roads, rd, p[0], p[1]) == Built::Charged);
        CHECK(province::place_highway(*highways, hd, p[0], p[1]) == Built::Charged);
        CHECK(province::place_great_wall(*walls, wd, p[0], p[1]) == Built::Charged);
    }
    constexpr std::array<uint8_t, 11> kWall = {0x43, 0x42, 0x46, 0x47, 0x48, 0x49, 0x68, 0x69, 0x6A, 0x6B, 0x6C};
    bool same = true, shifted = true, walled = true;
    for (const auto& p : run) {
        const uint8_t c = city->city.tile[static_cast<size_t>(p[1])][static_cast<size_t>(p[0])];
        const bool piece = c >= 0x36 && c <= 0x40;
        same = same && cell(*roads, p[0], p[1]) == c;
        shifted = shifted && cell(*highways, p[0], p[1]) == (piece ? c + 0x37 : c);
        walled = walled && cell(*walls, p[0], p[1]) == (piece ? kWall[c - 0x36] : c);
    }
    CHECK(same && shifted && walled);

    // Laying a road again over its own piece isn't charged.
    CHECK(province::place_province_road(*roads, rd, 11, 10) == Built::Free);

    // Crossings and gates.
    auto st = fresh();
    construction::DragState d;
    cell(*st, 5, 5) = 0x6D;
    CHECK(province::place_province_road(*st, d, 5, 5) == Built::Charged && cell(*st, 5, 5) == 0x7B);
    cell(*st, 6, 6) = 0x36;
    CHECK(province::place_highway(*st, d, 6, 6) == Built::Charged && cell(*st, 6, 6) == 0x7C);
    cell(*st, 8, 8) = 0x37;
    CHECK(province::place_great_wall(*st, d, 8, 8) == Built::Charged && cell(*st, 8, 8) == 0x45);
    cell(*st, 20, 20) = 0x43;
    cell(*st, 20, 19) = 0x45;
    CHECK(province::place_highway(*st, d, 20, 20) == Built::Refused && cell(*st, 20, 20) == 0x43);
    cell(*st, 20, 19) = 0x1D;
    CHECK(province::place_highway(*st, d, 20, 20) == Built::Charged && cell(*st, 20, 20) == 0x45);
    CHECK(province::place_province_road(*st, d, 39, 39) == Built::Refused);  // the entry
    cell(*st, 30, 30) = 0x05;
    CHECK(province::place_province_road(*st, d, 30, 30) == Built::Refused);

    // A road from the city to a town links it.
    auto linked = fresh();
    cell(*linked, 10, 10) = province::kCityTile;
    cell(*linked, 15, 10) = 0x61;
    construction::DragState ld;
    for (int x = 11; x <= 14; ++x) CHECK(province::place_province_road(*linked, ld, x, 10) == Built::Charged);
    CHECK(province::connected(linked->empire, 15, 10, province::kTownRoads));

    // Towers go on wall pieces only.
    cell(*st, 25, 25) = 0x42;
    CHECK(province::place_great_tower(*st, 25, 25) == Built::Charged && cell(*st, 25, 25) == 0x66);
    CHECK(province::place_great_tower(*st, 25, 25) == Built::Refused && province::place_great_tower(*st, 26, 26) == Built::Refused);

    // Clearing.
    auto cl = fresh();
    const int fort = province::place_fort(*cl, 3, 3);
    CHECK(fort >= 0);
    CHECK(province::clear_province(*cl, 3, 3) == Built::Charged && cell(*cl, 3, 3) == 0x1D);
    CHECK(cl->objects[static_cast<size_t>(fort)].raw[0x06] == 0);
    CHECK(province::clear_province(*cl, 4, 4) == Built::Refused);  // grass
    cell(*cl, 5, 5) = 0x61;
    cell(*cl, 6, 6) = 0x79;
    cell(*cl, 7, 7) = 0x37;
    CHECK(province::clear_province(*cl, 5, 5) == Built::Refused && province::clear_province(*cl, 6, 6) == Built::Refused);
    CHECK(province::clear_province(*cl, 7, 7) == Built::Charged && cell(*cl, 7, 7) == 0x1D);
}

// The pleb routines on made-up figures.
void test_plebs_duties() {
    std::printf("test_plebs_duties (0x2DC72 needs, 0x2DEC8 welfare, 0x2DD21 assignment, 0x2DE0F thresholds)\n");
    using namespace gaius::systems;
    auto fresh = [] {
        auto st = std::make_unique<CityState>();
        st->global_words_128.assign(256, 0);
        st->final_state.assign(68, 0);
        return st;
    };
    int construction_need = 0;
    auto needs = [&](CityState& s) {
        return std::array<int, 4>{global_word(s, plebs::kFireNeed), global_word(s, plebs::kBuildingNeed),
                                  global_word(s, plebs::kRoadNeed), construction_need};
    };
    auto st = fresh();
    set_global_word(*st, 0x6C30, 1);
    set_global_word(*st, 0x6BF2, 251);
    set_global_word(*st, 0x6BF0, 153);
    construction_need = plebs::set_needs(*st, 0);
    CHECK((needs(*st) == std::array<int, 4>{15, 8, 9, 1}));
    set_global_word(*st, 0x6C30, 3);  // shift 3, 16 more buildings
    set_global_word(*st, 0x6BF2, 100);
    set_global_word(*st, 0x6BF0, 40);
    set_global_word(*st, 0x6C8A, 9);
    construction_need = plebs::set_needs(*st, 0);
    CHECK((needs(*st) == std::array<int, 4>{14, 8, 7, 2}));
    set_global_word(*st, 0x6C30, 1);
    construction_need = plebs::set_needs(*st, 2);  // hard: shift 1
    CHECK((needs(*st) == std::array<int, 4>{50, 29, 20, 9}));

    // Assignment: 50 kept back, the duties in order, army duty last.
    auto duties = [](CityState& s, int plebs_count, std::array<int, 5> d) {
        set_global_word(s, plebs::kPlebs, plebs_count);
        const uint16_t w[] = {plebs::kFirePrevention, plebs::kBuildingMaintenance, plebs::kRoadMaintenance,
                              plebs::kConstruction, plebs::kArmyDuty};
        for (size_t i = 0; i < 5; ++i) set_global_word(s, w[i], d[i]);
        plebs::assign(s);
        std::array<int, 6> out{};
        for (size_t i = 0; i < 5; ++i) out[i] = global_word(s, w[i]);
        out[5] = global_word(s, plebs::kUnassigned);
        return out;
    };
    CHECK((duties(*st, 108, {20, 15, 16, 6, 1}) == std::array<int, 6>{20, 15, 16, 6, 1, 0}));
    CHECK((duties(*st, 200, {20, 15, 16, 6, 50}) == std::array<int, 6>{20, 15, 16, 6, 50, 43}));
    CHECK((duties(*st, 60, {20, 15, 16, 6, 1}) == std::array<int, 6>{10, 0, 0, 0, 0, 0}));
    CHECK((duties(*st, 150, {5, 5, 5, 5, 100}) == std::array<int, 6>{5, 5, 5, 5, 80, 0}));
    CHECK(global_word(*st, 0x6C52) == 5);  // army duty cut: auxiliaries 80 / 16
    CHECK((duties(*st, 40, {5, 5, 5, 5, 5}) == std::array<int, 6>{0, 0, 0, 0, 0, 0}) && global_word(*st, 0x6C64) == 40);

    // Thresholds: 20 of 23 on fire prevention is 86 %.
    set_global_word(*st, plebs::kFirePrevention, 20);
    set_global_word(*st, plebs::kFireNeed, 23);
    set_global_word(*st, plebs::kBuildingMaintenance, 13);
    set_global_word(*st, plebs::kBuildingNeed, 12);
    set_global_word(*st, plebs::kRoadMaintenance, 0);
    set_global_word(*st, plebs::kRoadNeed, 13);
    set_global_word(*st, plebs::kConstruction, 1);
    CHECK(plebs::set_thresholds(*st, 4) == 25);
    CHECK(global_word(*st, 0x6BE4) == 86 && global_word(*st, 0x6BE2) == 100 && global_word(*st, 0x6BE0) == 0);

    // Welfare: 112 plebs, 1 unassigned, rank 1 expect 89.
    auto welfare = [&](int paid) {
        set_global_word(*st, plebs::kPlebs, 112);
        set_global_word(*st, plebs::kUnassigned, 1);
        set_global_word(*st, plebs::kWelfare, paid);
        plebs::pay_welfare(*st);
        return global_word(*st, plebs::kPlebs);
    };
    CHECK(welfare(89) == 112 && welfare(90) == 112 && welfare(0) == 102 && welfare(200) == 117);
}

// Settings > Game > Tribune: Automatic does with the Tribune's arrows what a careful player does.
void test_tribune_assist() {
    std::printf("test_tribune_assist (the automatic Tribune: duties staffed to the need, welfare, nothing taken)\n");
    using namespace gaius::systems;
    auto st = std::make_unique<CityState>();
    st->global_words_128.assign(256, 0);
    st->final_state.assign(68, 0);
    const auto word = [&](uint16_t ds) { return global_word(*st, ds); };
    const auto set = [&](uint16_t ds, int v) { set_global_word(*st, ds, v); };
    // A new game's Tribune (the engine's reset: 120 plebs, 10 on every duty, 20 unassigned, welfare 88) over a city of
    // 500 buildings and 160 road cells: the needs are 31, 16 and 10.
    set(0x6C30, 1);
    set(plebs::kPlebs, 120);
    set(plebs::kUnassigned, 20);
    for (uint16_t d : {plebs::kFirePrevention, plebs::kBuildingMaintenance, plebs::kRoadMaintenance,
                       plebs::kConstruction, plebs::kArmyDuty})
        set(d, 10);
    set(plebs::kWelfare, 88);
    set(0x6BF2, 500);
    set(0x6BF0, 160);
    gaius::viewer::tribune_assist(*st, 0);
    CHECK(word(plebs::kFireNeed) == 31 && word(plebs::kBuildingNeed) == 16 && word(plebs::kRoadNeed) == 10);
    // Fire prevention first, up to what the unassigned plebs allow; army duty and the other duties are not touched.
    CHECK(word(plebs::kFirePrevention) == 30 && word(plebs::kUnassigned) == 0);
    CHECK(word(plebs::kBuildingMaintenance) == 10 && word(plebs::kRoadMaintenance) == 10 &&
          word(plebs::kConstruction) == 10 && word(plebs::kArmyDuty) == 10);
    // Fewer plebs than the duties need: welfare ten above what they expect, so they grow.
    CHECK(plebs::expected_welfare(*st) == 92 && word(plebs::kWelfare) == 102);

    // More plebs: every duty reaches its target (need and a fifth, and one), a duty above its need stays, and welfare
    // is one above what they expect, which keeps the count where it is.
    set(plebs::kPlebs, 300);
    set(plebs::kUnassigned, 100);
    gaius::viewer::tribune_assist(*st, 0);
    CHECK(word(plebs::kFirePrevention) == 38 && word(plebs::kBuildingMaintenance) == 20 &&
          word(plebs::kRoadMaintenance) == 13 && word(plebs::kConstruction) == 10);
    CHECK(word(plebs::kUnassigned) == 100 - 8 - 10 - 3);
    // 300 plebs are far more than these duties need: welfare ten below what they expect, so ten leave.
    CHECK(word(plebs::kWelfare) == plebs::expected_welfare(*st) - 10);
    plebs::pay_welfare(*st);
    CHECK(word(plebs::kPlebs) == 290);
    // Just enough of them: one above, which keeps the count where it is.
    set(plebs::kPlebs, 190);
    gaius::viewer::tribune_assist(*st, 0);
    CHECK(word(plebs::kWelfare) == plebs::expected_welfare(*st) + 1);
    const int paid = word(plebs::kPlebs);
    plebs::pay_welfare(*st);
    CHECK(word(plebs::kPlebs) == paid);
    // A duty far above its target after the city shrank goes back to it; one a little above stays.
    {
        const int before_unassigned = word(plebs::kUnassigned);
        set(plebs::kFirePrevention, 120);
        gaius::viewer::tribune_assist(*st, 0);
        CHECK(word(plebs::kFirePrevention) == 38 && word(plebs::kUnassigned) == before_unassigned + 120 - 38);
        set(plebs::kFirePrevention, 50);
        gaius::viewer::tribune_assist(*st, 0);
        CHECK(word(plebs::kFirePrevention) == 50);
        set(plebs::kFirePrevention, 38);
        set(plebs::kUnassigned, before_unassigned);
        gaius::viewer::tribune_assist(*st, 0);  // settled again on the restored counts
    }
    // It does not run away: a second month changes nothing.
    const int fire = word(plebs::kFirePrevention), welfare = word(plebs::kWelfare);
    gaius::viewer::tribune_assist(*st, 0);
    CHECK(word(plebs::kFirePrevention) == fire && word(plebs::kWelfare) == welfare);
    // With that staffing a month's roll finds the duties covered: thresholds of 100.
    plebs::assign(*st);
    plebs::set_thresholds(*st, 1);
    CHECK(word(0x6BE4) == 100 && word(0x6BE2) == 100 && word(0x6BE0) == 100);

    // The province's roads: the construction duty is staffed ahead of the need, for forty pieces not laid yet, because
    // a road laid this month is counted and rolled against before the assistant runs again. 80 pieces at rank 1 need
    // 10 groups; the duty goes to 10 + a fifth + 1, and 5 more.
    CHECK(gaius::viewer::tribune_roads_ahead(*st, 0) == 5 && gaius::viewer::tribune_roads_ahead(*st, 2) == 40);
    set(0x6C8A, 80);
    const int idle = word(plebs::kUnassigned);
    gaius::viewer::tribune_assist(*st, 0);
    CHECK(word(plebs::kConstruction) == 18 && word(plebs::kUnassigned) == idle - 8);
    // Forty more pieces laid in one month are covered when the month's roll comes.
    set(0x6C8A, 120);
    CHECK(plebs::set_needs(*st, 0) == 15 && word(plebs::kConstruction) >= 15);
    set(0x6C30, 2);  // a group for every four pieces from rank 2
    CHECK(gaius::viewer::tribune_roads_ahead(*st, 0) == 10);
    set(0x6C30, 5);
    CHECK(gaius::viewer::tribune_roads_ahead(*st, 0) == 20);
}

// The tutorial (apps/viewer/tutorial.hpp): the goals it reads off the city and the province, the rule it teaches about
// roads and the Highway, the button it points at, and its pages in every language.
void test_tutorial() {
    std::printf("test_tutorial (steps and goals, a road across the Highway links a town, pages fit in every language)\n");
    using namespace gaius::systems;
    namespace viewer = gaius::viewer;
    namespace ui = gaius::ui;
    using construction::CommandId;
    using viewer::TutorialGoal;
    const auto step_of = [](TutorialGoal goal) {
        for (int i = 0; i < viewer::kTutorialStepCount; ++i)
            if (viewer::kTutorialSteps[i].goal == goal) return i;
        return -1;
    };

    // The numbers the texts quote are the game's and the goals'.
    CHECK(administration::kPromotion[1].average == 35 && administration::kPromotion[1].each == 12);
    const std::string welcome = viewer::kTutorialSteps[0].text[1];
    CHECK(welcome.find(administration::kRankNames[1]) != std::string::npos &&
          welcome.find(administration::kRankNames[2]) != std::string::npos &&
          welcome.find(" 12 ") != std::string::npos && welcome.find(" 35.") != std::string::npos);
    const auto line_has = [&](TutorialGoal goal, int number) {
        return std::string(viewer::kTutorialSteps[step_of(goal)].line).find(std::to_string(number)) != std::string::npos;
    };
    CHECK(line_has(TutorialGoal::Roads, viewer::kTutorialRoadCells) &&
          line_has(TutorialGoal::Housing, viewer::kTutorialHouses) && line_has(TutorialGoal::Water, viewer::kTutorialWells) &&
          line_has(TutorialGoal::Work, viewer::kTutorialWorkshops) &&
          line_has(TutorialGoal::Settled, viewer::kTutorialSettled) &&
          line_has(TutorialGoal::People, viewer::kTutorialPeople) && line_has(TutorialGoal::Town, viewer::kTutorialTowns));
    // First and last are pages only read. A city that pays its way comes first, then the Highway while the starting
    // funds cover it, then the city's growth and the towns' roads.
    CHECK(viewer::kTutorialSteps[0].goal == TutorialGoal::Read &&
          viewer::kTutorialSteps[viewer::kTutorialFinal].goal == TutorialGoal::Read);
    CHECK(step_of(TutorialGoal::VisitForum) < step_of(TutorialGoal::Settled) &&
          step_of(TutorialGoal::Settled) < step_of(TutorialGoal::Highway) &&
          step_of(TutorialGoal::Highway) < step_of(TutorialGoal::People) &&
          step_of(TutorialGoal::People) < step_of(TutorialGoal::Oracle) &&
          step_of(TutorialGoal::Oracle) < step_of(TutorialGoal::Town) &&
          step_of(TutorialGoal::Promotion) == viewer::kTutorialFinal - 1);

    // The census of an empty site: after the welcome the tutorial waits at the Forum step.
    auto st = std::make_unique<CityState>(gaius::model::blank_state());
    for (auto& row : st->city.tile) row.fill(0x1D);
    st->empire.cells.fill(0x1D);
    set_global_word(*st, 0x6C30, 1);
    viewer::TutorialCensus c = viewer::tutorial_census(*st);
    CHECK(c.rank == 1 && c.forums == 0 && c.road_cells == 0 && c.population == 0 && !c.highway_junction && c.towns == 0);
    CHECK(viewer::tutorial_progress(0, c, false) == 0);  // a page that is only read is left by its Continue
    CHECK(viewer::tutorial_progress(1, c, false) == step_of(TutorialGoal::Forum));

    // A Forum, a road, houses and wells, built with the game's own routines: the steps they answer are passed.
    CHECK(construction::place_forum(*st, 0, 50, 50));
    construction::DragState drag;
    for (int x = 44; x < 58; ++x) construction::place_road(st->city, drag, x, 52);
    c = viewer::tutorial_census(*st);
    CHECK(c.forums == 1 && c.road_cells == 14);
    CHECK(viewer::tutorial_progress(1, c, false) == step_of(TutorialGoal::Housing));
    CHECK(viewer::tutorial_line(step_of(TutorialGoal::Roads), c) == "Lay 12 cells of road (14)");
    CHECK(viewer::tutorial_line(0, c).empty());
    for (int x = 44; x < 58; ++x) construction::place(st->city, x % 3 == 0 ? CommandId::Well : CommandId::Housing, x, 53);
    for (int x = 44; x < 50; ++x) construction::place(st->city, CommandId::Housing, x, 51);
    c = viewer::tutorial_census(*st);
    // The people are the count the advisors show (DS:0x6C0E, made at step 101), not a count of the tiles as they are:
    // houses rise and fall month by month in between.
    CHECK(c.house_cells == 15 && c.wells == 5 && c.population == 0);
    set_global_word(*st, 0x6C0E, 4 * 15);
    c = viewer::tutorial_census(*st);
    CHECK(c.population == 4 * 15);
    CHECK(viewer::tutorial_progress(1, c, false) == step_of(TutorialGoal::Work));
    // The Work step points at the Market until there is one, then at the Workshop.
    CHECK(viewer::tutorial_city_command(step_of(TutorialGoal::Work), c) == CommandId::Market);
    CHECK(construction::place(st->city, CommandId::Market, 52, 50));
    c = viewer::tutorial_census(*st);
    CHECK(c.markets == 1 && viewer::tutorial_city_command(step_of(TutorialGoal::Work), c) == CommandId::Workshop);
    CHECK(construction::place_workshop(*st, 0, 60, 53) && construction::place_workshop(*st, 4, 64, 53));
    CHECK(construction::place(st->city, CommandId::BathHouses, 58, 53));
    CHECK(construction::place(st->city, CommandId::Oracle, 40, 50));
    c = viewer::tutorial_census(*st);
    CHECK(c.workshops == 2 && c.bath_houses == 1 && c.oracles == 1);
    // The visit to the Forum is the player's to make; then the city has to grow.
    CHECK(viewer::tutorial_progress(1, c, false) == step_of(TutorialGoal::VisitForum));
    CHECK(viewer::tutorial_progress(step_of(TutorialGoal::VisitForum), c, true) == step_of(TutorialGoal::Settled));
    // Nothing is kept back before the step that asks for people; from there, with no province map, the Oracle only
    // (and this city has one).
    CHECK(viewer::tutorial_reserve(step_of(TutorialGoal::Work), c) == 0);
    CHECK(viewer::tutorial_reserve(step_of(TutorialGoal::Settled), c) == 0 &&
          viewer::tutorial_reserve_line(step_of(TutorialGoal::Settled), c).empty());

    // The province. The Imperial Highway from its junction to the city, laid as the viewer lays it.
    auto at = [&](int x, int y) -> uint8_t& { return st->empire.cells[static_cast<size_t>(y * 40 + x)]; };
    at(20, 10) = province::kCityTile;
    at(0, 10) = 0x78;
    set_global_word(*st, 0x6C90, 0);
    set_global_word(*st, 0x6C8E, 10);
    at(5, 6) = 0x61;   // a town north of where the Highway will run
    at(12, 14) = 0x61; // and one south of it
    c = viewer::tutorial_census(*st);
    CHECK(c.highway_junction && !c.highway_linked && c.towns == 2 && c.towns_linked == 0);
    // What the steps ahead cost: nineteen cells of Highway at 50 Dn, and the two towns' roads at 30 -- eight cells from
    // the first to the junction, eleven from the second to the city -- and a quarter more.
    CHECK(c.highway_cells == 20 && c.highway_cost == 950 && c.town_costs == 240 + 330);
    CHECK(viewer::tutorial_reserve(step_of(TutorialGoal::Settled), c) == 1520 + 380);
    CHECK(viewer::tutorial_reserve_line(step_of(TutorialGoal::Highway), c) == "Still to pay for - 1900 Dn");
    CHECK(viewer::tutorial_reserve(step_of(TutorialGoal::Promotion), c) == 0);
    {
        viewer::TutorialCensus bare = c;
        bare.oracles = 0;
        CHECK(viewer::tutorial_reserve(step_of(TutorialGoal::People), bare) == 1900 + viewer::kTutorialOracle);
        const gaius::ui::Page treasury = viewer::tutorial_treasury_page(430, 1810);
        CHECK(treasury.rows.size() <= static_cast<size_t>(viewer::kTutorialRows) && treasury.buttons.size() == 1);
        CHECK(treasury.rows[0].value == "430 Dn" && treasury.rows[1].value == "1810 Dn");
        for (const auto& row : treasury.rows) CHECK(row.label.size() <= viewer::kTutorialWidth);
    }
    CHECK(viewer::tutorial_province_command(step_of(TutorialGoal::Highway)) == 42 &&
          viewer::tutorial_province_command(step_of(TutorialGoal::Town)) == 36 &&
          viewer::tutorial_province_command(step_of(TutorialGoal::Forum)) == 0);
    // The Highway step points at the junction and the city, the towns' step at each town not linked.
    auto marks = viewer::tutorial_province_marks(*st, step_of(TutorialGoal::Highway));
    CHECK(marks.size() == 2 && marks[0] == std::make_pair(0, 10) && marks[1] == std::make_pair(20, 10));
    CHECK(viewer::tutorial_province_marks(*st, step_of(TutorialGoal::Town)).size() == 2);
    construction::DragState province_drag;
    for (int x = 1; x < 20; ++x) CHECK(province::place_highway(*st, province_drag, x, 10) != province::Built::Refused);
    c = viewer::tutorial_census(*st);
    CHECK(c.highway_linked);
    // What the towns' page says: a road that crosses the Highway shares it. One town's road is dragged from the town
    // onto the Highway, the other's from the Highway to the town; neither goes near the city.
    for (int y = 7; y <= 10; ++y) CHECK(province::place_province_road(*st, province_drag, 5, y) != province::Built::Refused);
    c = viewer::tutorial_census(*st);
    CHECK(c.towns_linked == 1 && c.highway_linked);
    CHECK(at(5, 10) == 0x7B || at(5, 10) == 0x7C);  // the crossing
    for (int y = 10; y <= 13; ++y) CHECK(province::place_province_road(*st, province_drag, 12, y) != province::Built::Refused);
    c = viewer::tutorial_census(*st);
    CHECK(c.towns_linked == 2 && c.highway_linked);
    CHECK(viewer::tutorial_reserve(step_of(TutorialGoal::Town), c) == 0);
    CHECK(viewer::tutorial_province_marks(*st, step_of(TutorialGoal::Town)).empty());
    // A gap in the Highway unlinks the towns that share it, and the Highway itself.
    const uint8_t piece = at(15, 10);
    at(15, 10) = 0x1D;
    c = viewer::tutorial_census(*st);
    CHECK(!c.highway_linked && c.towns_linked == 0);
    at(15, 10) = piece;

    // The goals, on counts alone.
    viewer::TutorialCensus done;
    done.rank = 1;
    done.forums = 1;
    done.road_cells = done.house_cells = 20;
    done.wells = 3;
    done.markets = done.bath_houses = done.oracles = 1;
    done.workshops = 2;
    done.population = 2400;
    done.highway_junction = done.highway_linked = true;
    done.towns = 4;
    done.towns_linked = 2;
    CHECK(viewer::tutorial_progress(step_of(TutorialGoal::VisitForum), done, true) == step_of(TutorialGoal::Promotion));
    done.towns_linked = 1;
    CHECK(viewer::tutorial_progress(step_of(TutorialGoal::People), done, false) == step_of(TutorialGoal::Town));
    done.population = 1999;
    CHECK(viewer::tutorial_progress(step_of(TutorialGoal::People), done, false) == step_of(TutorialGoal::People));
    done.population = 2400;
    done.towns_linked = 2;
    done.rank = 2;  // promoted: the last page
    CHECK(viewer::tutorial_progress(step_of(TutorialGoal::Promotion), done, false) == viewer::kTutorialFinal);
    CHECK(viewer::tutorial_progress(viewer::kTutorialFinal, done, false) == viewer::kTutorialFinal);
    // A fountain is water too; a province with one town, or without a junction, does not hold the tutorial up.
    viewer::TutorialCensus odd;
    odd.fountains = 1;
    odd.towns = odd.towns_linked = 1;
    CHECK(viewer::tutorial_goal_met(TutorialGoal::Water, odd, false) && viewer::tutorial_goal_met(TutorialGoal::Town, odd, false) &&
          viewer::tutorial_goal_met(TutorialGoal::Highway, odd, false));
    odd.towns_linked = 0;
    CHECK(!viewer::tutorial_goal_met(TutorialGoal::Town, odd, false));

    // The button to press on the original's paged bar: the tool's own when its page shows, else the way to it.
    const CommandId ring[] = {CommandId::Road, CommandId::Forum, CommandId::Housing};
    ui::Toolbar bar(ring, 3, ui::metrics_for_scale(1), 320, 200, true);
    CHECK(bar.original_bar());
    int button = viewer::tutorial_bar_button(bar, CommandId::Forum);  // on the Infrastructure page
    CHECK(button >= 0 && bar.entry(button).kind == ui::BarKind::Page && bar.entry(button).page == 1);
    bar.set_bar_page(1);
    button = viewer::tutorial_bar_button(bar, CommandId::Forum);
    CHECK(button >= 0 && bar.entry(button).kind == ui::BarKind::Tool && bar.entry(button).command == CommandId::Forum);
    bar.set_bar_page(2);
    button = viewer::tutorial_bar_button(bar, CommandId::Forum);
    CHECK(button >= 0 && bar.entry(button).kind == ui::BarKind::Back);
    button = viewer::tutorial_bar_button(bar, CommandId::Oracle);  // this page's own
    CHECK(button >= 0 && bar.entry(button).command == CommandId::Oracle);
    bar.set_bar_page(0);
    button = viewer::tutorial_bar_button(bar, CommandId::GoToProvince);
    CHECK(button >= 0 && bar.entry(button).kind == ui::BarKind::Go && bar.entry(button).command == CommandId::GoToProvince);
    CHECK(viewer::tutorial_bar_button(bar, CommandId::Housing) >= 0 && viewer::tutorial_bar_button(bar, CommandId::NoAction) == -1);
    // The flat list: the tool's button, and none for a command the list does not hold.
    const ui::Toolbar flat(ring, 3, ui::metrics_for_scale(1), 320, 200, false);
    CHECK(viewer::tutorial_bar_button(flat, CommandId::Housing) == 2 && viewer::tutorial_bar_button(flat, CommandId::Oracle) == -1);

    // Every page fits the screen -- its rows, their width, and the goal line with a count as long as it gets -- in
    // English and in each language built in. The ratings are at their widest for the promotion page.
    for (uint16_t rating : {administration::kPeace, administration::kCulture, administration::kProsperity,
                            administration::kEmpire, administration::kAverage})
        set_global_word(*st, rating, 100);
    const auto pages_fit = [&](const char* language) {
        bool ok = true;
        viewer::TutorialCensus big;
        big.road_cells = big.house_cells = big.wells = 999;
        big.population = 99999;
        big.towns_linked = 4;
        for (int step = 0; step < viewer::kTutorialStepCount; ++step) {
            for (int variant = 0; variant < 4; ++variant) {
                const ui::Page page = viewer::tutorial_page(step, *st, (variant & 1) != 0, (variant & 2) == 0);
                size_t widest = page.title.size();
                for (const ui::PanelRow& row : page.rows)
                    widest = std::max(widest, row.label.size() + (row.value.empty() ? 0 : row.value.size() + 1));
                if (static_cast<int>(page.rows.size()) > viewer::kTutorialRows || widest > viewer::kTutorialWidth) {
                    std::printf("  %s, step %d (variant %d): %zu rows, widest %zu\n", language, step, variant,
                                page.rows.size(), widest);
                    ok = false;
                }
                ok = ok && page.buttons.size() == (step == viewer::kTutorialFinal ? 1u : 2u);
            }
            if (viewer::tutorial_line(step, big).size() > 37) {
                std::printf("  %s, step %d: the goal line is %zu long\n", language, step, viewer::tutorial_line(step, big).size());
                ok = false;
            }
        }
        // The treasury's page and its line above the goal, with the largest numbers they can hold.
        const ui::Page treasury = viewer::tutorial_treasury_page(32767, 9999);
        size_t widest = treasury.title.size();
        for (const ui::PanelRow& row : treasury.rows)
            widest = std::max(widest, row.label.size() + (row.value.empty() ? 0 : row.value.size() + 1));
        big.highway_junction = true;
        big.highway_cells = 80;
        big.highway_cost = 8000;
        big.towns = 4;
        big.towns_linked = 0;
        const std::string keep = viewer::tutorial_reserve_line(viewer::kTutorialFinal - 2, big);
        if (static_cast<int>(treasury.rows.size()) > viewer::kTutorialRows || widest > viewer::kTutorialWidth ||
            keep.empty() || keep.size() > 37) {
            std::printf("  %s, the treasury: %zu rows, widest %zu, line %zu\n", language, treasury.rows.size(), widest,
                        keep.size());
            ok = false;
        }
        return ok;
    };
    CHECK(pages_fit("en"));
    CHECK(viewer::tutorial_page(1, *st).title == "1. A Forum" && viewer::tutorial_page(0, *st).title == "Welcome, governor");
    // On a touch screen, and with the Tribune left to the player, the step's last paragraph is another.
    const auto last_row = [&](int step, bool touch, bool tribune_auto) {
        return viewer::tutorial_page(step, *st, touch, tribune_auto).rows.back().label;
    };
    CHECK(last_row(1, true, true) != last_row(1, false, true) && last_row(3, true, true) == last_row(3, false, true));
    CHECK(last_row(step_of(TutorialGoal::VisitForum), false, true) != last_row(step_of(TutorialGoal::VisitForum), false, false));
    // The promotion page leads with the ratings, each with what the next rank asks.
    const ui::Page promotion = viewer::tutorial_page(step_of(TutorialGoal::Promotion), *st);
    CHECK(promotion.rows.size() > 5 && promotion.rows[0].label == "Peace 100 (12)" && promotion.rows[4].label == "Average 100 (35)");
    for (const char* code : {"de", "fr"}) {
        ui::set_catalog(ui::parse_catalog(code, ui::embedded_language_file(std::string(code) + ".txt")));
        CHECK(pages_fit(code));
        CHECK(viewer::tutorial_page(1, *st).title != "1. A Forum");
        CHECK(viewer::tutorial_line(step_of(TutorialGoal::Forum), c) != "Build a Forum");
    }
    ui::set_catalog(ui::Catalog{"en", "English", {}});

    // The tutorial's own rule for the first promotion: the average is enough, whatever the single ratings; not
    // while the player has asked Rome to wait, and not past the first rank.
    {
        const auto promo = std::make_unique<gaius::model::CityState>(*st);
        set_global_word(*promo, administration::kRank, 1);
        set_global_word(*promo, 0x6C24, 0);
        set_global_word(*promo, administration::kProsperity, 6);
        set_global_word(*promo, administration::kAverage, 34);
        CHECK(!viewer::tutorial_promotion_due(*promo));
        set_global_word(*promo, administration::kAverage, 40);
        CHECK(viewer::tutorial_promotion_due(*promo));
        set_global_word(*promo, 0x6C24, 9);
        CHECK(!viewer::tutorial_promotion_due(*promo));
        set_global_word(*promo, 0x6C24, 0);
        set_global_word(*promo, administration::kRank, 2);
        CHECK(!viewer::tutorial_promotion_due(*promo));
        viewer::TutorialCensus census;
        census.average = 31;
        CHECK(viewer::tutorial_line(step_of(TutorialGoal::Promotion), census) == "Earn Rome's promotion (31 of 35)");
    }
    // The goods a province suits: province 31 (the first session's) is best at Wheat, then Pottery; the Work page
    // names them.
    {
        const auto goods = std::make_unique<gaius::model::CityState>(*st);
        set_global_word(*goods, 0x6CA6, 31);
        CHECK(viewer::tutorial_best_goods(*goods) == "Wheat, Pottery");
        const ui::Page work = viewer::tutorial_page(step_of(TutorialGoal::Work), *goods);
        CHECK(work.rows[0].label == "Best goods here" && work.rows[0].value == "Wheat, Pottery");
    }
    // The warnings: the first that applies and has not been given; each fits the page.
    {
        using viewer::TutorialAdvice;
        bool given[viewer::kTutorialAdviceCount] = {};
        viewer::TutorialCensus census;
        census.people_tax = 6;
        census.industry_tax = 5;
        CHECK(viewer::tutorial_advice_due(census, 1000, 500, 0, given) == TutorialAdvice::None);
        CHECK(viewer::tutorial_advice_due(census, 400, 500, 0, given) == TutorialAdvice::Treasury);
        census.industry_tax = 6;
        CHECK(viewer::tutorial_advice_due(census, 400, 500, 0, given) == TutorialAdvice::IndustryTax);
        census.people_tax = 7;
        CHECK(viewer::tutorial_advice_due(census, 400, 500, 0, given) == TutorialAdvice::PeopleTax);
        given[static_cast<size_t>(TutorialAdvice::PeopleTax)] = given[static_cast<size_t>(TutorialAdvice::IndustryTax)] =
            given[static_cast<size_t>(TutorialAdvice::Treasury)] = true;
        CHECK(viewer::tutorial_advice_due(census, 400, 500, 2, given) == TutorialAdvice::None);
        CHECK(viewer::tutorial_advice_due(census, 400, 500, 3, given) == TutorialAdvice::Losses);
        given[static_cast<size_t>(TutorialAdvice::Losses)] = true;
        census.workshops = 3;
        census.population = 2000;
        CHECK(viewer::tutorial_advice_due(census, 400, 500, 3, given) == TutorialAdvice::Workshops);
        census.best_workshop = 2;
        CHECK(viewer::tutorial_advice_due(census, 400, 500, 3, given) == TutorialAdvice::None);
        // Barbarians come before everything else.
        census.armies = 1;
        census.people_tax = 7;
        given[static_cast<size_t>(TutorialAdvice::PeopleTax)] = false;
        CHECK(viewer::tutorial_advice_due(census, 400, 500, 0, given) == TutorialAdvice::Barbarians);
        given[static_cast<size_t>(TutorialAdvice::Barbarians)] = true;
        CHECK(viewer::tutorial_advice_due(census, 400, 500, 0, given) == TutorialAdvice::PeopleTax);
        // Tents folding for poor land: the remedy, once.
        given[static_cast<size_t>(TutorialAdvice::PeopleTax)] = true;
        CHECK(viewer::tutorial_advice_due(census, 1000, 500, 0, given) == TutorialAdvice::None);
        CHECK(viewer::tutorial_advice_due(census, 1000, 500, 0, given, true) == TutorialAdvice::PoorLand);
        given[static_cast<size_t>(TutorialAdvice::PoorLand)] = true;
        CHECK(viewer::tutorial_advice_due(census, 1000, 500, 0, given, true) == TutorialAdvice::None);
        // At the promotion step the line above the goal says what a city that lost ground needs.
        const int last_goal = step_of(TutorialGoal::Promotion);
        census.rubble = 29;
        census.population = 1132;
        CHECK(viewer::tutorial_reserve_line(last_goal, census) == "Clear the rubble and build again");
        census.rubble = 0;
        CHECK(viewer::tutorial_reserve_line(last_goal, census) == "More people raise your ratings");
        census.population = 2000;
        CHECK(viewer::tutorial_reserve_line(last_goal, census).empty());
        for (const char* code : {"en", "de", "fr"}) {
            if (std::string(code) != "en")
                ui::set_catalog(ui::parse_catalog(code, ui::embedded_language_file(std::string(code) + ".txt")));
            for (TutorialAdvice a : {TutorialAdvice::PeopleTax, TutorialAdvice::IndustryTax, TutorialAdvice::Losses,
                                     TutorialAdvice::Workshops, TutorialAdvice::Barbarians, TutorialAdvice::PoorLand}) {
                const ui::Page page = viewer::tutorial_advice_page(a, *st, 0, 0);
                size_t widest = page.title.size();
                for (const ui::PanelRow& row : page.rows)
                    widest = std::max(widest, row.label.size() + (row.value.empty() ? 0 : row.value.size() + 1));
                CHECK(!page.title.empty() && page.rows.size() >= 4 &&
                      static_cast<int>(page.rows.size()) <= viewer::kTutorialRows && widest <= viewer::kTutorialWidth);
            }
        }
        ui::set_catalog(ui::Catalog{"en", "English", {}});
    }

    // The switch and the step reached are kept in gaius.cfg; the start screen and Settings > Game turn it on again,
    // from the start.
    ui::Settings settings;
    CHECK(settings.tutorial && settings.tutorial_step == 0);
    settings.tutorial = false;
    settings.tutorial_step = 7;
    const ui::Settings read = ui::parse_settings(ui::settings_text(settings));
    CHECK(!read.tutorial && read.tutorial_step == 7 && read.unknown.empty());
    CHECK(ui::parse_settings("tutorial_step = -3\n").tutorial_step == 0 && ui::parse_settings("ui_scale = 2\n").tutorial);
    ui::GameOptions options = ui::default_options();
    bool messages = true;
    viewer::adjust_setting(viewer::kActionSettingDown + 2 * viewer::row_id(viewer::SettingRow::Tutorial), settings, options,
                           messages, {});
    CHECK(settings.tutorial && settings.tutorial_step == 0);
    const ui::Page start = viewer::start_page(0, 0, "  Octavian  ", 1);
    CHECK(start.rows.size() == viewer::start_page(0, 0).rows.size() + 1 &&
          start.rows.back().up_action == viewer::kActionTutorialToggle && start.rows.back().value == "On");
    CHECK(viewer::start_page(0, 0, "  Octavian  ", 0).rows.back().value == "Off");
}

// Every save's pleb figures are what the routines give from its own counts.
void test_plebs_match_saves() {
    std::printf("test_plebs_match_saves (the pleb routines vs each real save)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    using namespace gaius::systems;
    for (const char* name : kRealSaves) {
        fs::path p = fs::path(dir) / "gaius_test_saves" / name;
        if (!fs::exists(p)) {
            skip(std::string(name) + " not found");
            continue;
        }
        const auto st = std::make_unique<CityState>(load(save::load(p.string())));
        auto y = std::make_unique<CityState>(*st);
        const int construction_need = plebs::set_needs(*y, 0);
        plebs::pay_welfare(*y);
        plebs::assign(*y);
        plebs::set_thresholds(*y, construction_need);
        bool same = true;
        for (uint16_t ds : {plebs::kFireNeed, plebs::kBuildingNeed, plebs::kRoadNeed, plebs::kPlebs, plebs::kUnassigned,
                            plebs::kFirePrevention, plebs::kBuildingMaintenance, plebs::kRoadMaintenance,
                            plebs::kConstruction, plebs::kArmyDuty, uint16_t{0x6C52}, uint16_t{0x6BE4},
                            uint16_t{0x6BE2}, uint16_t{0x6BE0}}) {
            if (global_word(*y, ds) != global_word(*st, ds)) {
                std::printf("  %s: DS:0x%04X %d, saved %d\n", name, ds, global_word(*y, ds), global_word(*st, ds));
                same = false;
            }
        }
        CHECK(same);
    }
}

// The province terrain's cost shift and the build routine's pleb gate.
void test_economy_province_costs() {
    std::printf("test_economy_province_costs (0x11CD4 terrain shift, 0x11C72 pleb gate)\n");
    using namespace gaius::systems;
    CHECK(economy::province_cost_shift(35, 0x25) == 2 && economy::province_cost_shift(35, 0x2C) == 2);
    CHECK(economy::province_cost_shift(35, 0x2D) == 1 && economy::province_cost_shift(35, 0x35) == 1);
    CHECK(economy::province_cost_shift(35, 0x1D) == 0 && economy::province_cost_shift(29, 0x25) == 0);
    CHECK((15 << economy::province_cost_shift(35, 0x28)) == 60);  // the manual's clearing costs
    auto st = std::make_unique<CityState>();
    st->global_words_128.assign(256, 0);
    st->final_state.assign(68, 0);
    set_global_word(*st, 0x6C56, 49);
    CHECK(!economy::enough_plebs(*st, 36) && economy::enough_plebs(*st, 31) && economy::enough_plebs(*st, 34));
    CHECK(!economy::enough_plebs(*st, 30));
    set_global_word(*st, 0x6C56, 50);
    CHECK(economy::enough_plebs(*st, 36));
}

// The four ratings on made-up cities.
void test_administration_ratings() {
    std::printf("test_administration_ratings (0x28C43: peace, culture, prosperity, empire, 0x28FEF cap)\n");
    using namespace gaius::systems;
    CHECK(administration::population_cap(72, 1, 146) == 6);  // 150 > 146 at b = 3
    CHECK(administration::population_cap(4, 1, 146) == 4);
    CHECK(administration::population_cap(50, 2, 509) == 12);  // 600 > 509 at b = 6
    CHECK(administration::population_cap(50, 1, 0) == 2);

    auto st = std::make_unique<CityState>();
    st->global_words_128.assign(256, 0);
    st->final_state.assign(68, 0);
    set_global_word(*st, administration::kPeace, 99);
    administration::peace_year(*st);
    CHECK(global_word(*st, administration::kPeace) == 100);

    // Culture: CAESARUX's city in figures -- 19 temple cells, 54 entertainment
    // points, 2 schools, 146 units: raw 38 and 54, capped by population to 6.
    for (int i = 0; i < 19; ++i) st->city.tile[1][static_cast<size_t>(i)] = 0xD8;
    for (int i = 0; i < 18; ++i) st->city.tile[2][static_cast<size_t>(i)] = 0xF1;  // 3 each
    set_global_word(*st, 0x6BEC, 2);
    set_global_word(*st, 0x6C10, 146);
    administration::culture_year(*st);
    CHECK(global_word(*st, 0x6C82) == 38 && global_word(*st, 0x6C80) == 54 && global_word(*st, administration::kCulture) == 6);
    set_global_word(*st, 0x6C10, 5000);  // spread over many more: 19 x 34 / 421 + 27 x 34 / 421 + 2 x 34 / 421
    administration::culture_year(*st);
    CHECK(global_word(*st, administration::kCulture) == 1 + 2 + 0);

    // Prosperity: tax per head 0.11 (index 3), 496 units (index 9), a loss.
    set_global_word(*st, administration::kRank, 1);
    set_global_word(*st, administration::kProsperity, 8);
    set_global_word(*st, 0x6BCA, 0);
    set_global_word(*st, 0x6BC8, 11);
    set_global_word(*st, 0x6C10, 496);
    set_global_word(*st, 0x6BB6, -40);
    administration::prosperity_year(*st);
    CHECK(global_word(*st, administration::kProsperity) == 7);
    set_global_word(*st, 0x6BB6, 10);  // a profit at rank 1: +4, but 496 units allow at most 10
    administration::prosperity_year(*st);
    CHECK(global_word(*st, administration::kProsperity) == 10);

    // Empire: a large town, a middling one, a small one, a long straight road
    // and the highway linked.
    st->empire.cells.fill(0x1D);
    st->empire.cells[10] = 0x4C;
    st->empire.cells[11] = 0x7A;
    st->empire.cells[12] = 0xF9;  // 0x79 with a walker on it
    set_global_word(*st, 0x6C86, 11);
    set_global_word(*st, 0x6C8C, 1);
    administration::empire_year(*st);
    CHECK(global_word(*st, administration::kEmpire) == 20 + 10 + 5 + 5 + 10 + 20);
    set_global_word(*st, 0x6C86, -3);
    set_global_word(*st, 0x6C8C, 0);
    st->empire.cells.fill(0x1D);
    administration::empire_year(*st);
    CHECK(global_word(*st, administration::kEmpire) == 0);

    set_global_word(*st, administration::kPeace, 42);
    set_global_word(*st, administration::kCulture, 16);
    set_global_word(*st, administration::kProsperity, 7);
    set_global_word(*st, administration::kEmpire, 0);
    administration::set_average(*st);
    CHECK(global_word(*st, administration::kAverage) == 16);
}

// Promotion, waiting, the last rank, and the yearly notice.
void test_administration_promotion() {
    std::printf("test_administration_promotion (0x29023, 0x29280 accept, 0x292EA wait, 0x2933B notice)\n");
    using namespace gaius::systems;
    auto st = std::make_unique<CityState>();
    st->global_words_128.assign(256, 0);
    st->final_state.assign(68, 0);
    st->table_50.assign(50, 0);
    month::Random rnd;
    auto ratings = [&](int each, int average) {
        for (uint16_t r : {administration::kPeace, administration::kCulture, administration::kProsperity,
                           administration::kEmpire})
            set_global_word(*st, r, each);
        set_global_word(*st, administration::kAverage, average);
    };
    set_global_word(*st, administration::kRank, 1);  // needs 35 average, 12 each
    ratings(40, 34);
    CHECK(administration::check_promotion(*st, rnd) == administration::Offer::None);
    ratings(11, 40);
    CHECK(administration::check_promotion(*st, rnd) == administration::Offer::None);
    ratings(12, 35);
    CHECK(administration::check_promotion(*st, rnd) == administration::Offer::Promotion);
    const int picked = global_word(*st, 0x6CA4);
    CHECK(picked >= 0 && picked < 50 && picked == rnd.walk >> 1);

    set_global_word(*st, 0x6C2E, 5000);
    set_global_word(*st, 0x6C2A, 1);
    int difficulty = 0;
    administration::accept_promotion(*st, difficulty);
    CHECK(global_word(*st, administration::kRank) == 2 && global_word(*st, 0x6C2E) == 2500);
    CHECK(global_word(*st, 0x6C2A) == 6 && global_word(*st, 0x6CA6) == picked && st->table_50[static_cast<size_t>(picked)] == 1);
    CHECK(difficulty == 1 && global_word(*st, 0x6C26) == 1);

    administration::defer_promotion(*st, 9);
    ratings(90, 90);
    CHECK(administration::check_promotion(*st, rnd) == administration::Offer::Deferred && global_word(*st, 0x6C24) == 8);
    CHECK(global_word(*st, 0x6C26) == 0);

    set_global_word(*st, 0x6C24, 0);
    set_global_word(*st, administration::kRank, 19);
    ratings(79, 89);
    CHECK(administration::check_promotion(*st, rnd) == administration::Offer::Caesar);
    administration::become_caesar(*st);
    CHECK(global_word(*st, administration::kRank) == 20);
    CHECK(std::string(administration::kRankNames[20]) == "Caesar");

    // The yearly notice: only in its year, then some years later.
    set_global_word(*st, 0x6C32, 5);
    set_global_word(*st, 0x6C98, 6);
    CHECK(administration::yearly_notice(*st, rnd, 100, 0).kind == administration::Notice::Kind::None);
    set_global_word(*st, 0x6C98, 5);
    rnd.walk = 3;
    rnd.draw = 1;  // advice
    set_global_word(*st, 0x6C94, 3);
    set_global_word(*st, 0x6C86, 0);
    const auto n = administration::yearly_notice(*st, rnd, 100, 0);
    CHECK(n.kind == administration::Notice::Kind::Advice && n.topic == 1 && global_word(*st, 0x6C98) == 9);
    rnd.draw = 2;  // news
    rnd.low7 = 4;
    set_global_word(*st, 0x6C32, 9);
    set_global_word(*st, 0x6C96, 12);
    const auto m = administration::yearly_notice(*st, rnd, 100, 0);
    CHECK(m.kind == administration::Notice::Kind::News && m.topic == 0);
}

// The ratings against the saves.
void test_administration_matches_saves() {
    std::printf("test_administration_matches_saves (ratings vs each real save)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    using namespace gaius::systems;
    std::unique_ptr<CityState> xs, xr;
    for (const char* name : kRealSaves) {
        fs::path p = fs::path(dir) / "gaius_test_saves" / name;
        if (!fs::exists(p)) {
            skip(std::string(name) + " not found");
            continue;
        }
        auto st = std::make_unique<CityState>(load(save::load(p.string())));
        const std::string n(name);

        auto avg = std::make_unique<CityState>(*st);
        administration::set_average(*avg);
        CHECK(global_word(*avg, administration::kAverage) == global_word(*st, administration::kAverage));

        // Culture's raw scores from the city and the year-end population units.
        const size_t o = static_cast<size_t>(global_word(*st, 0x6B30)) * 4;
        const int units = static_cast<int16_t>(st->table_60_d[o + 2] | (st->table_60_d[o + 3] << 8));
        auto cul = std::make_unique<CityState>(*st);
        set_global_word(*cul, 0x6C10, units);
        administration::culture_year(*cul);
        const bool same = global_word(*cul, 0x6C82) == global_word(*st, 0x6C82) &&
                          global_word(*cul, 0x6C80) == global_word(*st, 0x6C80);
        std::printf("  %s: culture raw %d/%d (saved %d/%d)\n", name, global_word(*cul, 0x6C82), global_word(*cul, 0x6C80),
                    global_word(*st, 0x6C82), global_word(*st, 0x6C80));
        // Built or demolished since the year turned: CAESARXX a temple, CAESARXS
        // entertainment, CAESARXR two temple cells.
        if (n != "CAESARXX.SAV" && n != "CAESARXS.SAV" && n != "CAESARXR.SAV") CHECK(same);
        month::Random rnd;  // no save's ratings earn a promotion (rank 1 needs 35 average)
        CHECK(administration::check_promotion(*avg, rnd) == administration::Offer::None);
        if (n == "CAESARXS.SAV") xs = std::move(st);
        else if (n == "CAESARXR.SAV") xr = std::move(st);
    }
    if (xs && xr) {
        // Year 7 -> year 8: Peace +2; Prosperity from XR's year-end figures.
        const size_t o = static_cast<size_t>(global_word(*xr, 0x6B30)) * 4;
        const int units = static_cast<int16_t>(xr->table_60_d[o + 2] | (xr->table_60_d[o + 3] << 8));
        for (uint16_t ds : {uint16_t{0x6BCA}, uint16_t{0x6BC8}, uint16_t{0x6BB6}}) set_global_word(*xs, ds, global_word(*xr, ds));
        set_global_word(*xs, 0x6C10, units);
        administration::peace_year(*xs);
        administration::prosperity_year(*xs);
        CHECK(global_word(*xs, administration::kPeace) == global_word(*xr, administration::kPeace));
        CHECK(global_word(*xs, administration::kProsperity) == global_word(*xr, administration::kProsperity));
    }
}

// The shore rule (0x07228) as a check over any map: every shore tile is the
// first fitting pattern's tile, or its alternate.
int shore_mismatches(const gaius::model::CityMap& city) {
    static const int kPat[12][10] = {
        {0, 2, 1, 2, 1, 2, 1, 2, 7, 0},  {1, 2, 1, 2, 0, 2, 1, 2, 1, 0},  {1, 2, 0, 2, 1, 2, 1, 2, 10, 0},
        {1, 2, 1, 2, 1, 2, 0, 2, 4, 0},  {0, 2, 1, 2, 1, 2, 0, 2, 27, 1}, {1, 2, 1, 2, 0, 2, 0, 2, 25, 1},
        {0, 2, 0, 2, 1, 2, 1, 2, 28, 1}, {1, 2, 0, 2, 0, 2, 1, 2, 26, 1}, {1, 2, 2, 2, 2, 2, 1, 0, 22, 0},
        {1, 0, 1, 2, 2, 2, 2, 2, 16, 0}, {2, 2, 1, 0, 1, 2, 2, 2, 19, 0}, {2, 2, 2, 2, 1, 0, 1, 2, 13, 0}};
    static const int kOff[8][2] = {{-1, 0}, {-1, 1}, {0, 1}, {1, 1}, {1, 0}, {1, -1}, {0, -1}, {-1, -1}};
    int bad = 0;
    for (int y = 0; y < 100; ++y) {
        for (int x = 0; x < 100; ++x) {
            const int v = city.tile[static_cast<size_t>(y)][static_cast<size_t>(x)];
            if (v < 1 || v > 0x1C) continue;
            int f[8];
            for (int k = 0; k < 8; ++k) {
                const int ny = y + kOff[k][0], nx = x + kOff[k][1];
                f[k] = (ny < 0 || ny > 99 || nx < 0 || nx > 99) ? 1
                       : city.tile[static_cast<size_t>(ny)][static_cast<size_t>(nx)] == 0 ? 0 : 1;
            }
            const int* match = nullptr;
            for (const auto& p : kPat) {
                bool fits = true;
                for (int k = 0; k < 8 && fits; ++k) fits = p[k] == 2 || p[k] == f[k];
                if (fits) {
                    match = p;
                    break;
                }
            }
            if (!match || !(v == match[8] || (match[9] == 0 && v == match[8] + 1))) ++bad;
        }
    }
    return bad;
}

// 0x06F05 on a fresh generator.
void test_campaign_terrain() {
    std::printf("test_campaign_terrain (0x6F05: lakes, erosion, shores, grass, river)\n");
    using namespace gaius::systems;
    auto a = std::make_unique<CityState>(), b = std::make_unique<CityState>();
    month::Random ra, rb;
    int va = 0, vb = 0;
    campaign::generate_city(a->city, ra, va);
    campaign::generate_city(b->city, rb, vb);
    CHECK(a->city.tile == b->city.tile);  // deterministic from the generator's state

    int water = 0, shore = 0, grass = 0, river = 0, other = 0;
    for (const auto& row : a->city.tile) {
        for (uint8_t t : row) {
            if (t == 0) ++water;
            else if (t <= 0x1C) ++shore;
            else if (t >= 0x1E && t <= 0x35) ++grass;
            else if (t == 0x4A || t == 0x56 || t == 0x62 || t == 0x66 || t == 0x6A || t == 0x6E) ++river;
            else ++other;
        }
    }
    std::printf("  water %d, shore %d, grass %d, river %d, other %d\n", water, shore, grass, river, other);
    CHECK(other == 0 && grass > 5000 && river >= 20);
    bool source = false;
    for (int x = 24; x <= 87; ++x) source = source || a->city.tile[0][static_cast<size_t>(x)] == 0x4A;
    CHECK(source);
    CHECK(shore_mismatches(a->city) == 0);

    // Another map from where the generator stands now differs.
    campaign::generate_city(b->city, rb, vb);
    CHECK(!(a->city.tile == b->city.tile) && shore_mismatches(b->city) == 0);
}

// Every save's map was made by the original generator: its shores obey the rule.
void test_campaign_terrain_matches_saves() {
    std::printf("test_campaign_terrain_matches_saves (shore patterns 3496:15D8 vs each real save)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    for (const char* name : kRealSaves) {
        fs::path p = fs::path(dir) / "gaius_test_saves" / name;
        if (!fs::exists(p)) {
            skip(std::string(name) + " not found");
            continue;
        }
        const auto st = std::make_unique<CityState>(load(save::load(p.string())));
        CHECK(shore_mismatches(st->city) == 0);
    }
}

// 0x05730 and friends on a city in the middle of a game.
void test_forum_figures() {
    std::printf("test_forum_figures (0x0DF9B statue, 0x09D22 industry report, 0x0ACA7 histories, 0x0CF12 advice)\n");
    using namespace gaius::systems;
    auto st = std::make_unique<CityState>(gaius::model::blank_state());

    // The statue: rank 1-19, and difficulty 0 <-> 1 around rank 1.
    set_global_word(*st, forum::kRank, 1);
    set_global_word(*st, forum::kDifficulty, 0);
    forum::lower_rank(*st);
    CHECK(global_word(*st, forum::kRank) == 1 && global_word(*st, forum::kDifficulty) == 0);
    forum::raise_rank(*st);
    CHECK(global_word(*st, forum::kRank) == 2 && global_word(*st, forum::kDifficulty) == 1);
    forum::lower_rank(*st);
    CHECK(global_word(*st, forum::kRank) == 1 && global_word(*st, forum::kDifficulty) == 0);
    set_global_word(*st, forum::kDifficulty, 3);
    set_global_word(*st, forum::kRank, 19);
    forum::raise_rank(*st);
    CHECK(global_word(*st, forum::kRank) == 19 && global_word(*st, forum::kDifficulty) == 3);

    // Histories: the scale doubles until every bar fits.
    std::vector<uint8_t> table(60, 0);
    const auto put = [&](int i, int v) {
        table[static_cast<size_t>(i) * 4 + 2] = static_cast<uint8_t>(v & 0xFF);
        table[static_cast<size_t>(i) * 4 + 3] = static_cast<uint8_t>((v >> 8) & 0xFF);
    };
    for (int i = 0; i < 15; ++i) put(i, 100);
    put(3, 1000);  // 1000 / 25 = 40 > 36, so one doubling
    put(4, -50);
    auto bars = forum::history_bars(table, 4, 25, 36);
    CHECK(bars.doublings == 1 && bars.height[0] == -1 && bars.height[1] == 20 && bars.height[2] == 2);
    put(2, 3000);  // 3000 / 100 = 30 fits after two doublings
    bars = forum::history_bars(table, 4, 25, 36);
    CHECK(bars.doublings == 2 && bars.height[2] == 30);
    // Record 4 is the newest, so bar 13 is record 6 and record 5 isn't shown.
    put(5, 9999);
    CHECK(forum::history_bars(table, 4, 25, 36).doublings == 2);
    CHECK(forum::history_years(14) == "B.C. 1 - 13" && forum::history_years(20) == "A.D. 5 - 19" &&
          forum::history_years(-5) == "B.C. 20 - 6");

    // Advice by column, rating and cycle.
    set_global_word(*st, administration::kPeace, 40);
    set_global_word(*st, 0x6C84, 2);
    CHECK(forum::rating_hint(*st, 40, 0, 0, 0) == 3 && forum::rating_hint(*st, 40, 1, 0, 0) == 2);
    CHECK(forum::rating_hint(*st, 80, 1, 0, 0) == 14);  // the boundary
    set_global_word(*st, administration::kCulture, 50);
    set_global_word(*st, 0x6C80, 40);
    CHECK(forum::rating_hint(*st, 120, 0, 0, 49) == 6 && forum::rating_hint(*st, 120, 0, 0, 50) == 7);
    set_global_word(*st, administration::kProsperity, 99);
    set_global_word(*st, 0x6C10, 1199);
    CHECK(forum::rating_hint(*st, 200, 0, 0, 0) == 8 && forum::rating_hint(*st, 200, 1, 0, 0) == 10);
    set_global_word(*st, administration::kEmpire, 100);
    CHECK(forum::rating_hint(*st, 280, 0, 0, 0) == 14);
    set_global_word(*st, administration::kEmpire, 10);
    set_global_word(*st, 0x6C8C, 1);
    CHECK(forum::rating_hint(*st, 280, 1, 3, 0) == 12 && forum::rating_hint(*st, 280, 1, 4, 0) == 13);
    CHECK(forum::next_hint_cycle(0) == 1 && forum::next_hint_cycle(2) == 0);

    // The industry report on the real saves: suitability from 3496:1880, the
    // factories DS:0x5816, and the average the yearly accounts saved.
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    int matched = 0, loaded = 0;
    for (const char* name : kRealSaves) {
        fs::path p = fs::path(dir) / "gaius_test_saves" / name;
        if (!fs::exists(p)) {
            skip(std::string(name) + " not found");
            continue;
        }
        const auto save = std::make_unique<CityState>(load(save::load(p.string())));
        const forum::IndustryReport r = forum::industry_report(*save);
        ++loaded;
        if (r.average_level == global_word(*save, 0x6BE8)) ++matched;
        int factories = 0;
        for (const auto& row : r.rows) {
            factories += row.factories;
            CHECK(row.grade == -1 || std::string(forum::kGradeNames[static_cast<size_t>(row.grade)]).size() > 0);
        }
        std::printf("  %s: province %d, average %d (saved %d), overall %s, prospects %s, factories %d\n", name,
                    r.province, r.average_level, global_word(*save, 0x6BE8), forum::kGradeNames[static_cast<size_t>(r.overall)],
                    forum::kGradeNames[static_cast<size_t>(r.prospects)], factories);
    }
    std::printf("  average matches the saved DS:0x6BE8 in %d of %d saves\n", matched, loaded);
    CHECK(matched == loaded);
}

void test_forum_controls() {
    std::printf("test_forum_controls (0xE637-0xEB2C arrows, 0xEB45-0xEC8D duties, 0xE54C-0xE60E Cohorts)\n");
    using namespace gaius::systems;
    auto st = std::make_unique<CityState>();
    st->global_words_128.assign(256, 0);
    st->final_state.assign(68, 0);
    // Rates stop at their limits.
    set_global_word(*st, 0x6C04, 24);
    CHECK(forum::adjust(*st, forum::Control::PopulationTax, 1) == 25);
    CHECK(forum::adjust(*st, forum::Control::PopulationTax, 1) == 25);
    CHECK(forum::adjust(*st, forum::Control::IndustrialTax, -1) == 0);
    set_global_word(*st, military::kConscription, 50);
    CHECK(forum::adjust(*st, forum::Control::Conscription, 1) == 50);
    set_global_word(*st, 0x6C2E, 2);  // savings
    forum::adjust(*st, forum::Control::Donation, 1);
    forum::adjust(*st, forum::Control::Donation, 1);
    CHECK(forum::adjust(*st, forum::Control::Donation, 1) == 2);

    // Duties: from the unassigned first, then from the last duty after this one.
    set_global_word(*st, plebs::kUnassigned, 1);
    set_global_word(*st, plebs::kFirePrevention, 0);
    set_global_word(*st, plebs::kRoadMaintenance, 3);
    set_global_word(*st, plebs::kArmyDuty, 32);
    CHECK(forum::raise_duty(*st, forum::Duty::FirePrevention) && global_word(*st, plebs::kUnassigned) == 0);
    CHECK(global_word(*st, military::kAuxiliaries) == 2);
    CHECK(forum::raise_duty(*st, forum::Duty::FirePrevention) && global_word(*st, plebs::kArmyDuty) == 31);
    CHECK(global_word(*st, military::kAuxiliaries) == 1 && global_word(*st, plebs::kFirePrevention) == 2);
    CHECK(!forum::raise_duty(*st, forum::Duty::ArmyDuty));  // army duty takes only unassigned plebs
    CHECK(forum::raise_duty(*st, forum::Duty::Construction) && global_word(*st, plebs::kArmyDuty) == 30);
    CHECK(forum::lower_duty(*st, forum::Duty::RoadMaintenance) && global_word(*st, plebs::kUnassigned) == 1 &&
          global_word(*st, plebs::kRoadMaintenance) == 2);

    // Cohorts numbered 0 and 3.
    for (int number : {0, 3}) {
        const int slot = actors::spawn(*st, military::kCohortType, 5, 5);
        st->objects[static_cast<size_t>(slot)].raw[0x2A] = static_cast<uint8_t>(number);
        st->objects[static_cast<size_t>(slot)].raw[0x31] = military::kCohortMobilized;
    }
    set_global_word(*st, 0x6C12, 2);
    set_global_word(*st, forum::kSelectedCohort, 0);
    forum::next_cohort(*st);
    CHECK(global_word(*st, forum::kSelectedCohort) == 3);  // steps past the empty numbers
    forum::next_cohort(*st);
    CHECK(global_word(*st, forum::kSelectedCohort) == 3);  // 3 is not below the count of 2: no step
    forum::previous_cohort(*st);
    CHECK(global_word(*st, forum::kSelectedCohort) == 0);
    set_global_word(*st, forum::kSelectedCohort, 3);
    const int slot = forum::selected_cohort_slot(*st);
    CHECK(slot >= 0 && forum::toggle_mobilized(*st) &&
          st->objects[static_cast<size_t>(slot)].raw[0x31] == military::kCohortDemobilized);
    CHECK(forum::toggle_mobilized(*st) && st->objects[static_cast<size_t>(slot)].raw[0x31] == military::kCohortMobilized);
}

void test_ui_panel_pages() {
    std::printf("test_ui_panel_pages (Forum, promotion and battle pages: layout inside the screen, hit-test round trip)\n");
    using namespace gaius::systems;
    auto st = std::make_unique<CityState>();
    st->global_words_128.assign(256, 0);
    st->final_state.assign(68, 0);
    const int slot = actors::spawn(*st, military::kCohortType, 5, 5);
    st->objects[static_cast<size_t>(slot)].raw[0x31] = military::kCohortMobilized;
    const int army = actors::spawn(*st, province::kArmyType, 6, 5);
    const gaius::ui::Metrics m = gaius::ui::metrics_for(gaius::ui::Breakpoint::Desktop);
    std::vector<gaius::ui::Page> pages;
    for (int t = 0; t < gaius::viewer::kForumTabCount; ++t)
        pages.push_back(gaius::viewer::forum_page(*st, static_cast<gaius::viewer::ForumTab>(t)));
    pages.push_back(gaius::viewer::promotion_page(*st, false));
    gaius::viewer::BattleView bv;
    bv.cohort = slot;
    bv.army = army;
    pages.push_back(gaius::viewer::battle_page(*st, bv));
    pages.push_back(gaius::viewer::start_page(9, 2));
    std::vector<gaius::ui::PanelButton> slots;
    for (int i = 0; i < gaius::viewer::kSaveSlots; ++i)
        slots.push_back({std::to_string(i + 1) + "  Britannia Sup., BC 13", gaius::viewer::kActionSlot + i});
    slots.push_back({"Back", gaius::viewer::kActionBack});
    pages.push_back(gaius::viewer::files_page(true, slots));
    pages.push_back(gaius::viewer::ending_page(*st, false));
    pages.push_back(gaius::viewer::ending_page(*st, true));
    bool inside = true, round_trip = true;
    const auto in_screen = [](gaius::ui::Rect r) { return r.w == 0 || (r.x >= 0 && r.y >= 0 && r.x + r.w <= 320 && r.y + r.h <= 200); };
    for (const gaius::ui::Page& page : pages) {
        const gaius::ui::PanelLayout lay = gaius::ui::layout(page, m, 320, 200);
        for (const auto& r : lay.tabs) inside = inside && in_screen(r);
        for (size_t i = 0; i < lay.rows.size(); ++i)
            inside = inside && in_screen(lay.rows[i]) && in_screen(lay.up[i]) && in_screen(lay.down[i]);
        for (const auto& r : lay.buttons) inside = inside && in_screen(r);
        for (size_t i = 0; i < lay.buttons.size(); ++i)
            round_trip = round_trip && gaius::ui::hit_test(page, lay, lay.buttons[i].x + 1, lay.buttons[i].y + 1) ==
                                           page.buttons[i].action;
        for (size_t i = 0; i < lay.rows.size(); ++i) {
            if (page.rows[i].up_action < 0) continue;
            round_trip = round_trip &&
                         gaius::ui::hit_test(page, lay, lay.up[i].x + 1, lay.up[i].y + 1) == page.rows[i].up_action &&
                         gaius::ui::hit_test(page, lay, lay.down[i].x + 1, lay.down[i].y + 1) == page.rows[i].down_action;
        }
        // Nothing but the frame between the title and the first row.
        CHECK(gaius::ui::hit_test(page, lay, lay.title.x + 1, lay.title.y + 1) == -1);
    }
    CHECK(inside);
    CHECK(round_trip);

    // A Forum action through the page reaches the state: the population tax's up arrow.
    gaius::viewer::ForumTab tab = gaius::viewer::kTreasurer;
    const int up = gaius::viewer::kActionControl + 2 * static_cast<int>(forum::Control::PopulationTax) + 1;
    CHECK(gaius::viewer::apply_forum_action(*st, up, tab) && global_word(*st, 0x6C04) == 1);
    CHECK(gaius::viewer::apply_forum_action(*st, gaius::viewer::kActionTab + gaius::viewer::kLegion, tab) &&
          tab == gaius::viewer::kLegion);
    CHECK(!gaius::viewer::apply_forum_action(*st, gaius::viewer::kActionClose, tab));
}

void test_province_render_corpus() {
    std::printf("test_province_render_corpus (FIXT3.PL8 frames cover every province tile in every save)\n");
    const char* assets = std::getenv("GAIUS_TEST_ASSETS");
    if (!assets) {
        skip("GAIUS_TEST_ASSETS not set");
        return;
    }
    gaius::render::ProvinceSprites sprites;
    try {
        sprites = gaius::render::load_province_sprites(assets);
    } catch (const gaius::formats::FormatError&) {
        skip("FIXT3.PL8 / SPRITE2.PL8 not found");
        return;
    }
    CHECK(sprites.terrain.frames.size() == 125);
    int saves = 0;
    bool covered = true, actors_drawn = true;
    for (const char* name : kRealSaves) {
        const std::string path = std::string(assets) + "/gaius_test_saves/" + name;
        if (!std::filesystem::exists(path)) continue;
        auto st = std::make_unique<CityState>(load(gaius::formats::save::load(path)));
        ++saves;
        for (uint8_t cell : st->empire.cells)
            covered = covered && gaius::render::province_frame(cell) < static_cast<int>(sprites.terrain.frames.size());
        for (const auto& a : st->objects)
            if (a.active() && a.type() >= 11) actors_drawn = actors_drawn && a.frame() < sprites.units.frames.size();
        gaius::formats::IndexedImage img;
        gaius::render::render_province(st->empire, sprites, st->objects, img);
        // The top-left cell draws the frame of its tile.
        const auto& f = sprites.terrain.frames[static_cast<size_t>(gaius::render::province_frame(st->empire.at(0, 0)))];
        CHECK(img.width == 640 && img.height == 640 && img.pixels[0] == f.pixels[0]);
    }
    CHECK(saves > 0 && covered && actors_drawn);
}

void test_save_write_round_trip() {
    std::printf("test_save_write_round_trip (every real save written back and read again, byte-identical)\n");
    const char* assets = std::getenv("GAIUS_TEST_ASSETS");
    if (!assets) {
        skip("GAIUS_TEST_ASSETS not set");
        return;
    }
    const std::string out = (std::filesystem::temp_directory_path() / "gaius_write_round_trip.sav").string();
    int saves = 0;
    bool identical = true;
    for (const char* name : kRealSaves) {
        const std::string path = std::string(assets) + "/gaius_test_saves/" + name;
        if (!std::filesystem::exists(path)) continue;
        const gaius::formats::save::SaveFile original = gaius::formats::save::load(path);
        auto st = std::make_unique<CityState>(load(original));
        gaius::formats::save::write(serialize(*st), out);
        identical = identical && gaius::formats::save::load(out).raw == original.raw;
        ++saves;
    }
    std::filesystem::remove(out);
    CHECK(saves > 0 && identical);
    // A short buffer is refused rather than written.
    gaius::formats::save::SaveFile bad;
    bad.raw.assign(10, 0);
    bool threw = false;
    try {
        gaius::formats::save::write(bad, out);
    } catch (const gaius::formats::FormatError&) {
        threw = true;
    }
    CHECK(threw && !std::filesystem::exists(out));
}

void test_campaign_new_game() {
    std::printf("test_campaign_new_game (0x0F74F-0x0F7C5: start screen, first province, start_province)\n");
    using namespace gaius::systems;
    auto st = std::make_unique<CityState>(gaius::model::blank_state());
    CHECK(st->global_words_128.size() == 256 && st->final_state.size() == 68 && st->table_50.size() == 50);
    month::Random rnd;
    const int province = campaign::begin_new_game(*st, rnd, 3, 2);
    CHECK(province >= 0 && province < 50 && global_word(*st, 0x6CA6) == province);
    CHECK(st->table_50[static_cast<size_t>(province)] == 1);
    CHECK(global_word(*st, 0x6C0C) == 4000 && global_word(*st, 0x6CBA) == 3 && global_word(*st, 0x6CB8) == 2);
    CHECK(global_word(*st, 0x6C30) == 1 && global_word(*st, 0x6C32) == -13);
    gaius::formats::empire2::EmpireMap map{};
    map.cells.fill(0x1D);
    map.cells[20 * 40 + 20] = 0x4A;
    int variant = 0;
    campaign::start_province(*st, map, rnd, 2, variant);
    CHECK(global_word(*st, 0x6CA2) == 4000);  // rank 1: the starting funding, as 0x0F7C5 sets it
    CHECK(month::sim_state_from_save(*st).difficulty == 2);
}

void test_vas_animations() {
    std::printf("test_vas_animations (2EF9:111F XOR plane blocks; every frame of both files)\n");
    const char* assets = std::getenv("GAIUS_TEST_ASSETS");
    if (!assets) {
        skip("GAIUS_TEST_ASSETS not set");
        return;
    }
    // A synthetic frame: skip 2 bytes, XOR 3, skip the rest, in each plane.
    {
        std::vector<uint8_t> d(0x14 + 4, 0);
        d[2] = 2;  // one frame fewer than this word
        const uint32_t first = 0x18;
        d[0x14] = static_cast<uint8_t>(first);
        for (int p = 0; p < 4; ++p) {
            const std::vector<uint8_t> runs = {0x01, 0x00, 0x02, 0x80, 0xAA, 0xBB, 0xCC, 0x7A, 0x3E};
            const size_t length = 8 + runs.size();
            d.push_back(static_cast<uint8_t>(length));
            d.push_back(0);
            d.push_back(0x80);
            d.push_back(0x3E);
            d.insert(d.end(), 4, 0);
            d.insert(d.end(), runs.begin(), runs.end());
        }
        const gaius::formats::vas::Animation a = gaius::formats::vas::parse(d);
        gaius::formats::vas::Planes planes;
        for (auto& p : planes) p.assign(gaius::formats::vas::kPlaneSize, 0x0F);
        gaius::formats::vas::apply_frame(a, 0, planes);
        CHECK(planes[3][1] == 0x0F && planes[3][2] == (0xAA ^ 0x0F) && planes[3][4] == (0xCC ^ 0x0F) &&
              planes[3][5] == 0x0F);
    }
    int files = 0;
    for (const char* name : {"LOSE0001.VAS", "WINS0001.VAS"}) {
        const std::string path = std::string(assets) + "/" + name;
        if (!std::filesystem::exists(path)) continue;
        ++files;
        bool applied = true;
        size_t frames = 0;
        try {
            const gaius::formats::vas::Animation a = gaius::formats::vas::load(path);
            frames = a.frame_offsets.size();
            gaius::formats::vas::Planes planes;
            for (auto& p : planes) p.assign(gaius::formats::vas::kPlaneSize, 0);
            for (size_t f = 0; f < frames; ++f) gaius::formats::vas::apply_frame(a, f, planes);
        } catch (const gaius::formats::FormatError& e) {
            std::printf("    %s: %s\n", name, e.what());
            applied = false;
        }
        CHECK(applied && frames == (std::string(name) == "LOSE0001.VAS" ? 21u : 20u));
    }
    if (files == 0) skip("no .VAS files");
}

void test_voc_sounds() {
    std::printf("test_voc_sounds (every Creative Voice effect decodes to 8-bit PCM)\n");
    const char* assets = std::getenv("GAIUS_TEST_ASSETS");
    if (!assets) {
        skip("GAIUS_TEST_ASSETS not set");
        return;
    }
    int files = 0;
    bool ok = true;
    for (const auto& entry : std::filesystem::directory_iterator(assets)) {
        std::string ext = entry.path().extension().string();
        for (char& c : ext) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (ext != ".VOC") continue;
        ++files;
        try {
            const gaius::formats::voc::Sound s = gaius::formats::voc::load(entry.path().string());
            ok = ok && s.sample_rate >= 4000 && s.sample_rate <= 44100 && !s.samples.empty();
        } catch (const gaius::formats::FormatError& e) {
            std::printf("    %s: %s\n", entry.path().filename().string().c_str(), e.what());
            ok = false;
        }
    }
    CHECK(files == 23 && ok);
}

namespace {

// The note-on times of a Standard MIDI File, in quarter notes, sorted.
std::vector<double> smf_onsets(const std::vector<uint8_t>& d) {
    std::vector<double> out;
    auto be = [&](size_t i, int n) {
        size_t v = 0;
        for (int k = 0; k < n; ++k) v = (v << 8) | d.at(i + static_cast<size_t>(k));
        return v;
    };
    const double division = static_cast<double>(be(12, 2));
    const size_t tracks = be(10, 2);
    size_t pos = 14;
    for (size_t t = 0; t < tracks; ++t) {
        const size_t length = be(pos + 4, 4);
        size_t i = pos + 8, end = i + length, now = 0;
        uint8_t status = 0;
        auto vlq = [&]() {
            size_t v = 0;
            uint8_t b = 0;
            do {
                b = d.at(i++);
                v = (v << 7) | (b & 0x7F);
            } while (b & 0x80);
            return v;
        };
        while (i < end) {
            now += vlq();
            uint8_t b = d.at(i);
            if (b & 0x80) {
                ++i;
                if (b < 0xF0) status = b;
            } else {
                b = status;
            }
            if (b == 0xFF) {
                ++i;
                i += vlq();
            } else if (b == 0xF0 || b == 0xF7) {
                i += vlq();
            } else {
                const uint8_t kind = b & 0xF0;
                if (kind == 0x90 && d.at(i + 1) != 0) out.push_back(static_cast<double>(now) / division);
                i += (kind == 0xC0 || kind == 0xD0) ? 1u : 2u;
            }
        }
        pos = end;
    }
    std::sort(out.begin(), out.end());
    return out;
}

}  // namespace

void test_xmi_matches_mdi() {
    std::printf("test_xmi_matches_mdi (XMIDI -> SMF: every file converts; its timing matches the international .MDI)\n");
    const char* assets = std::getenv("GAIUS_TEST_ASSETS");
    if (!assets) {
        skip("GAIUS_TEST_ASSETS not set");
        return;
    }
    const std::filesystem::path us = assets;
    const std::filesystem::path intl = us.parent_path();
    const auto upper_ext = [](const std::filesystem::path& p) {
        std::string ext = p.extension().string();
        for (char& c : ext) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        return ext;
    };
    std::vector<std::pair<std::string, std::vector<double>>> mdis;
    for (const auto& entry : std::filesystem::directory_iterator(intl))
        if (upper_ext(entry.path()) == ".MDI")
            mdis.push_back({entry.path().filename().string(),
                            smf_onsets(gaius::formats::xmi::read_file(entry.path().string()))});
    int converted = 0;
    bool all_convert = true;
    std::vector<std::string> pairs;
    for (const auto& entry : std::filesystem::directory_iterator(us)) {
        const std::string ext = upper_ext(entry.path());
        if (ext != ".XMI" && ext != ".XM2") continue;
        std::vector<double> ours;
        try {
            const std::vector<uint8_t> xmi = gaius::formats::xmi::read_file(entry.path().string());
            all_convert = all_convert && gaius::formats::xmi::sequence_count(xmi) >= 1;
            ours = smf_onsets(gaius::formats::xmi::to_midi(xmi));
            ++converted;
        } catch (const std::exception& e) {
            std::printf("    %s: %s\n", entry.path().filename().string().c_str(), e.what());
            all_convert = false;
            continue;
        }
        if (ext != ".XMI") continue;
        // The .MDI files are re-orchestrated for General MIDI (drums moved to
        // other channels and pitches, velocities changed) and some renumbered,
        // but a cue keeps its note count and, at 120 ticks a second, its timing.
        for (const auto& [name, theirs] : mdis) {
            if (theirs.size() != ours.size() || ours.empty()) continue;
            double deviation = 0;
            for (size_t i = 0; i < ours.size(); ++i) deviation = std::max(deviation, std::abs(ours[i] - theirs[i]));
            if (deviation <= 0.05) pairs.push_back(entry.path().stem().string() + "=" + name);
        }
    }
    CHECK(converted == 28 && all_convert);
    if (mdis.empty()) {
        skip("no international .MDI files beside the US folder");
        return;
    }
    std::sort(pairs.begin(), pairs.end());
    for (const auto& p : pairs) std::printf("    %s\n", p.c_str());
    CHECK(pairs == std::vector<std::string>({"CZARJIN1=CZARJIN2.MDI", "CZARJIN6=CZARJIN6.MDI", "CZARJINA=CZARJINA.MDI",
                                             "CZARJINB=CZARJINB.MDI"}));
}

void test_name_entry() {
    std::printf("test_name_entry (0x0C41D name dialog: 0x0CB68/0x0CBD3 arrows, 0x11069 keys, DS:0x6B9E in saves)\n");
    using gaius::ui::NameKey;
    gaius::ui::NameEntry e = gaius::ui::begin_name_entry("  Octavian  ");
    CHECK(e.cursor == 0 && gaius::ui::name_text(e) == "  Octavian  ");

    // The arrows: space -> '@' -> 'A', 'Z' -> 'a', and 'z' stays.
    gaius::ui::name_letter_up(e, 0);
    CHECK(e.name[0] == '@');
    gaius::ui::name_letter_up(e, 0);
    CHECK(e.name[0] == 'A');
    e.name[1] = 'Z';
    gaius::ui::name_letter_up(e, 1);
    CHECK(e.name[1] == 'a');
    e.name[1] = 'z';
    gaius::ui::name_letter_up(e, 1);
    CHECK(e.name[1] == 'z');
    gaius::ui::name_letter_down(e, 0);
    CHECK(e.name[0] == '@');
    gaius::ui::name_letter_down(e, 0);
    CHECK(e.name[0] == '@');  // not below '@'
    // The down arrow's wrap tests the first character plus the index: with
    // name[0] = '`' (0x60), index 1 wraps whatever letter is there.
    e.name[0] = '`';
    e.name[1] = 'q';
    gaius::ui::name_letter_down(e, 1);
    CHECK(e.name[1] == 'Z');
    e.name[0] = 'A';
    e.name[1] = 'a';
    gaius::ui::name_letter_down(e, 1);
    CHECK(e.name[1] == '`');  // a real 'a' just steps down

    // Keys: overwrite and advance, stop on the last; backspace, delete.
    e = gaius::ui::begin_name_entry("            ");
    for (char c : std::string("Marcus")) gaius::ui::name_key(e, NameKey::Character, c);
    CHECK(gaius::ui::name_text(e) == "Marcus      " && e.cursor == 6);
    gaius::ui::name_key(e, NameKey::Character, '!');
    CHECK(e.cursor == 6);
    gaius::ui::name_key(e, NameKey::Backspace);
    CHECK(gaius::ui::name_text(e) == "Marcu       " && e.cursor == 5);
    gaius::ui::name_key(e, NameKey::Left);
    gaius::ui::name_key(e, NameKey::Delete);
    CHECK(gaius::ui::name_text(e) == "Marc        " && e.cursor == 4);
    // Gaius's own: a space is a character; a dialog opened `fresh` is emptied by the first one typed, and any other
    // key first keeps what is there; a name is set in the middle of its twelve characters.
    {
        gaius::ui::NameEntry f = gaius::ui::begin_name_entry("Octavian");
        f.fresh = true;
        for (char c : std::string("Li via")) gaius::ui::name_key(f, NameKey::Character, c);
        CHECK(gaius::ui::name_text(f) == "Li via      " && f.cursor == 6 && !f.fresh);
        f = gaius::ui::begin_name_entry("Octavian");
        f.fresh = true;
        gaius::ui::name_key(f, NameKey::Right);
        gaius::ui::name_key(f, NameKey::Character, 'x');
        CHECK(gaius::ui::name_text(f) == "Oxtavian    ");
        CHECK(gaius::ui::centered_name("Livia") == "   Livia    " && gaius::ui::centered_name("  Octavian  ") == "  Octavian  ");
        CHECK(gaius::ui::trimmed_name("  a b  ") == "a b" && gaius::ui::trimmed_name("    ").empty());
        CHECK(gaius::ui::centered_name("ABCDEFGHIJKLMNOP") == "ABCDEFGHIJKL");
    }
    for (int i = 0; i < 20; ++i) gaius::ui::name_key(e, NameKey::Character, '_');
    CHECK(e.cursor == 11 && gaius::ui::name_text(e) == "Marc________");
    gaius::ui::name_key(e, NameKey::Delete);
    CHECK(e.cursor == 10 && e.name[11] == ' ');
    CHECK(gaius::ui::name_key(e, NameKey::Escape) == 1 && gaius::ui::name_key(e, NameKey::Enter) == 2);

    // Clicks: the arrows by cell, the name by column.
    e = gaius::ui::begin_name_entry("            ");
    CHECK(gaius::ui::name_click(e, 4 * 16 + 3, 5 * 16 + 3) && e.name[0] == '@');
    CHECK(gaius::ui::name_click(e, 15 * 16 + 3, 7 * 16 + 3) && e.name[11] == '@');
    CHECK(gaius::ui::name_click(e, 0x40 + 3 * 16 + 5, 0x68) && e.cursor == 3);
    CHECK(!gaius::ui::name_click(e, 2 * 16, 5 * 16));
    // Gaius's OK panel: above the dialog's right end, clear of the arrows, the name and the dialog itself.
    CHECK(gaius::ui::name_ok_hit(0xD0 + 4, 0x20 + 4) && gaius::ui::name_ok_hit(0xC0, 0x10));
    CHECK(!gaius::ui::name_ok_hit(0xC0 + 5 * 16, 0x20) && !gaius::ui::name_ok_hit(0xD0, 0x40));
    bool ok_over_dialog = false;
    for (int x = 0; x < 320; x += 4)
        for (int y = 0x40; y < 0x90; y += 4) ok_over_dialog = ok_over_dialog || gaius::ui::name_ok_hit(x, y);
    CHECK(!ok_over_dialog);

    // The saved name.
    auto st = std::make_unique<CityState>(gaius::model::blank_state());
    CHECK(gaius::ui::governor_name(*st) == "  Octavian  ");
    gaius::ui::set_governor_name(*st, "Marcus");
    CHECK(gaius::ui::governor_name(*st) == "Marcus      ");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    for (const char* name : kRealSaves) {
        fs::path path = fs::path(dir) / "gaius_test_saves" / name;
        if (!fs::exists(path)) {
            skip(std::string(name) + " not found");
            continue;
        }
        const auto save = std::make_unique<CityState>(load(gaius::formats::save::load(path.string())));
        CHECK(gaius::ui::governor_name(*save) == "  Octavian  ");
    }
}

// Compares a composed interface screen with a capture at 6-bit DAC level,
// skipping the rectangles `skip` lists; prints and returns the differences.
size_t compare_with_capture(const gaius::formats::IndexedImage& img, const Palette& pal, const fs::path& shot_path,
                            const std::vector<std::array<int, 4>>& skip) {
    int sw, sh, sc;
    unsigned char* shot = stbi_load(shot_path.string().c_str(), &sw, &sh, &sc, 3);
    CHECK(shot != nullptr && sw == 320 && sh == 200);
    if (!shot) return SIZE_MAX;
    size_t bad = 0, total = 0;
    for (int y = 0; y < 200; ++y) {
        for (int x = 0; x < 320; ++x) {
            bool skipped = false;
            for (const auto& r : skip) skipped = skipped || (x >= r[0] && x < r[0] + r[2] && y >= r[1] && y < r[1] + r[3]);
            if (skipped) continue;
            const RGB c = pal.colors[img.pixels[static_cast<size_t>(y) * 320 + x]];
            const unsigned char* q = shot + (y * 320 + x) * 3;
            ++total;
            if ((c.r >> 2) != (q[0] >> 2) || (c.g >> 2) != (q[1] >> 2) || (c.b >> 2) != (q[2] >> 2)) {
                ++bad;
                if (std::getenv("GAIUS_CAPTURE_DEBUG")) std::printf("    diff %d,%d\n", x, y);
            }
        }
    }
    stbi_image_free(shot);
    std::printf("  %s: %zu / %zu pixels differ\n", shot_path.filename().string().c_str(), bad, total);
    return bad;
}

void test_buttons() {
    std::printf("test_buttons (0x0D41D / 0x0D521: momentary, toggle, radio, release)\n");
    namespace ui = gaius::ui;
    ui::Button b;
    b.cx = 2;
    b.cy = 3;
    b.frame = 0x12;
    b.pressed = 0x1B;
    std::vector<ui::Button> buttons = {b};
    ui::ButtonTracker t;
    const ui::Pointer held{2 * 16 + 4, 3 * 16 + 4, true, false};
    const ui::Pointer away{0, 0, false, false};
    // Held: acts at once, then not until 12 held frames have passed and the
    // timer (10, counted down once a frame here) is below 2.
    std::vector<int> fires;
    for (int frame = 0; frame < 40; ++frame)
        if (ui::process_buttons(buttons, t, held) == 0) fires.push_back(frame);
    CHECK(!fires.empty() && fires[0] == 0);
    CHECK(fires.size() >= 2 && fires[1] >= 12);
    CHECK(ui::process_buttons(buttons, t, away) == -1 && t.held_frames == 0);
    // Drawn: pressed while its timer runs, then at rest.
    buttons[0].state = 1;
    auto img = ui::blank_canvas();
    gaius::formats::PL8Sheet sheet;  // no frames: draw_block draws nothing, but the timer still runs
    ui::draw_buttons(img, sheet, buttons, t, away);
    CHECK(buttons[0].state == 0);

    // A toggle flips once a press.
    buttons[0].mode = ui::ButtonMode::Toggle;
    buttons[0].state = 0;
    CHECK(ui::process_buttons(buttons, t, held) == 0 && buttons[0].state == 1);
    CHECK(ui::process_buttons(buttons, t, held) == -1 && buttons[0].state == 1);
    ui::process_buttons(buttons, t, away);
    CHECK(ui::process_buttons(buttons, t, held) == 0 && buttons[0].state == 0);

    // A release button acts when the button is let go over it.
    buttons[0].mode = ui::ButtonMode::Release;
    ui::process_buttons(buttons, t, away);
    CHECK(ui::process_buttons(buttons, t, held) == -1);
    ui::Pointer released = held;
    released.left_held = false;
    released.left_released = true;
    CHECK(ui::process_buttons(buttons, t, released) == 0 && buttons[0].state == 5);

    // A radio button acts every held frame and becomes the chosen one.
    ui::Button r = b;
    r.cx = 5;
    r.mode = ui::ButtonMode::Radio;
    buttons = {b, r};
    buttons[0].mode = ui::ButtonMode::Radio;
    ui::Pointer on_r{5 * 16, 3 * 16, true, false};
    CHECK(ui::process_buttons(buttons, t, on_r) == 1 && t.radio == 1);
    CHECK(ui::process_buttons(buttons, t, on_r) == 1);
    CHECK(ui::button_at(buttons, 5 * 16 + 15, 3 * 16 + 15) == 1 && ui::button_at(buttons, 6 * 16, 3 * 16) == -1);
}

void test_options_screen() {
    std::printf("test_options_screen (0x0B47D options, CAESAR.INF, 0x0F0D3 / 0x0F257 / 0x0EF28 dialogs)\n");
    namespace ui = gaius::ui;
    ui::GameOptions o = ui::default_options();
    CHECK(o.speed() == 100 && o.scroll_speed() == 100 && o.effects() && o.tunes() && !o.city_sounds_off());
    // The dialogs' handlers.
    bool messages = true;
    auto speed = ui::options_buttons(ui::OptionsDialog::Speed, o, messages);
    CHECK(speed.size() == 5);
    CHECK(!ui::options_dialog_button(ui::OptionsDialog::Speed, 0, speed, o, messages) && o.speed() == 100);
    CHECK(!ui::options_dialog_button(ui::OptionsDialog::Speed, 1, speed, o, messages) && o.speed() == 90);
    CHECK(!ui::options_dialog_button(ui::OptionsDialog::Speed, 3, speed, o, messages) && o.scroll_speed() == 90);
    CHECK(ui::options_dialog_button(ui::OptionsDialog::Speed, 4, speed, o, messages));
    for (int i = 0; i < 12; ++i) ui::options_dialog_button(ui::OptionsDialog::Speed, 1, speed, o, messages);
    CHECK(o.speed() == 0);
    auto sound = ui::options_buttons(ui::OptionsDialog::Sound, o, messages);
    ui::options_dialog_button(ui::OptionsDialog::Sound, 1, sound, o, messages);
    ui::options_dialog_button(ui::OptionsDialog::Sound, 2, sound, o, messages);
    CHECK(!o.tunes() && o.city_sounds_off() && o.effects());
    auto display = ui::options_buttons(ui::OptionsDialog::Display, o, messages);
    CHECK(display.size() == 4 && display[2].mode == ui::ButtonMode::Toggle && display[2].state == 0);
    display[2].state = 1;  // "Cancel messages" pressed in
    display[1].state = 1;
    ui::options_dialog_button(ui::OptionsDialog::Display, 2, display, o, messages);
    ui::options_dialog_button(ui::OptionsDialog::Display, 1, display, o, messages);
    CHECK(!messages && o.icon_name_off() && !o.position_indicator_off());
    CHECK(ui::options_buttons(ui::OptionsDialog::None, o, messages).size() == 9);

    // CAESAR.INF round trip.
    const fs::path tmp = fs::temp_directory_path() / "gaius_test_caesar.inf";
    CHECK(ui::save_options(tmp.string(), o));
    ui::GameOptions back;
    CHECK(ui::load_options(tmp.string(), back) && back.words == o.words);
    std::error_code ec;
    fs::remove(tmp, ec);

    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    ui::GameOptions shipped;
    if (ui::load_options((fs::path(dir) / "CAESAR.INF").string(), shipped))
        CHECK(shipped.words == ui::default_options().words);
    ui::InterfaceArt art;
    try {
        art = ui::load_interface_art(dir);
    } catch (const gaius::formats::FormatError& e) {
        skip(std::string("interface files: ") + e.what());
        return;
    }
    o = ui::default_options();
    const auto menu = ui::compose_options_screen(art, ui::OptionsDialog::None, o, true);
    // The speed, sound, display and leaving dialogs clear the screen first:
    // nothing outside their panel at (0x20, 0x30).
    for (auto d : {ui::OptionsDialog::Speed, ui::OptionsDialog::Sound, ui::OptionsDialog::Display,
                   ui::OptionsDialog::Exit}) {
        const auto img = ui::compose_options_screen(art, d, o, true);
        const int rows = d == ui::OptionsDialog::Speed || d == ui::OptionsDialog::Exit ? 5 : 6;
        int outside = 0;
        for (int y = 0; y < 200; ++y)
            for (int x = 0; x < 320; ++x) {
                const bool in = x >= 0x20 && x < 0x20 + 16 * 16 && y >= 0x30 && y < 0x30 + rows * 16;
                if (!in && img.pixels[static_cast<size_t>(y) * 320 + x] != 0) ++outside;
            }
        CHECK(outside == 0);
    }
    // The restart question sits over the menu, inside its 14 x 5 panel at (0x30, 0x70).
    const auto restart = ui::compose_options_screen(art, ui::OptionsDialog::Restart, o, true);
    int changed = 0, stray = 0;
    for (int y = 0; y < 200; ++y)
        for (int x = 0; x < 320; ++x) {
            const size_t i = static_cast<size_t>(y) * 320 + x;
            if (restart.pixels[i] == menu.pixels[i]) continue;
            ++changed;
            const bool in = x >= 0x30 && x < 0x30 + 14 * 16 && y >= 0x70 && y < 0x70 + 5 * 16;
            // The menu's buttons are drawn again over the panel at (15, 9) and (15, 10).
            if (!in) ++stray;
        }
    CHECK(changed > 0 && stray == 0);

    // The advisor screens' button tables are the buttons they draw: drawn at
    // rest over the composed screen, nothing changes.
    auto st = std::make_unique<CityState>(gaius::model::blank_state());
    const auto at_rest = [&](gaius::formats::IndexedImage img, std::vector<ui::Button> buttons) {
        const auto before = img.pixels;
        ui::ButtonTracker t;
        ui::draw_buttons(img, art.blocks, buttons, t, ui::Pointer{});
        return img.pixels == before;
    };
    CHECK(at_rest(ui::compose_treasurer_screen(*st, art), ui::treasurer_buttons()));
    CHECK(at_rest(ui::compose_tribune_screen(*st, art), ui::tribune_buttons()));
    const auto picture = ui::blank_canvas();
    CHECK(at_rest(ui::compose_governor_screen(*st, art, picture), ui::governor_buttons()));
    CHECK(at_rest(ui::compose_governor_dialog(*st, art, picture, ui::GovernorDialog::Salary),
                  ui::governor_dialog_buttons(ui::GovernorDialog::Salary)));
    // Held down, a button shows its pressed frame.
    auto treasurer = ui::compose_treasurer_screen(*st, art);
    auto buttons = ui::treasurer_buttons();
    ui::ButtonTracker t;
    const ui::Pointer down{12 * 16 + 3, 16 + 3, true, false};
    CHECK(ui::process_buttons(buttons, t, down) == 0);
    const auto rest = treasurer.pixels;
    ui::draw_buttons(treasurer, art.blocks, buttons, t, down);
    CHECK(treasurer.pixels != rest);
}

void test_start_screen() {
    std::printf("test_start_screen (0x27DDF start screen, DS:0x1472 buttons, vs capture)\n");
    namespace ui = gaius::ui;
    // The arrows' handlers (0x27F54-0x27F83): down is less money, the ends hold.
    int level = 0, skill = 0;
    ui::start_arrow(ui::kStartFundingUp, level, skill);
    CHECK(level == 0);
    for (int i = 0; i < 12; ++i) ui::start_arrow(ui::kStartFundingDown, level, skill);
    CHECK(level == 9);
    ui::start_arrow(ui::kStartFundingUp, level, skill);
    CHECK(level == 8);
    ui::start_arrow(ui::kStartDifficultyDown, level, skill);
    CHECK(skill == 0);
    for (int i = 0; i < 4; ++i) ui::start_arrow(ui::kStartDifficultyUp, level, skill);
    CHECK(skill == 2);
    ui::start_arrow(ui::kStartOk, level, skill);
    CHECK(level == 8 && skill == 2);
    // The table: seven records, Choose name and Load act on release, OK at once.
    auto buttons = ui::start_buttons(false);
    CHECK(buttons.size() == 7 && ui::start_buttons(true).size() == 9);
    CHECK(buttons[ui::kStartChooseName].mode == ui::ButtonMode::Release &&
          buttons[ui::kStartOk].mode == ui::ButtonMode::Momentary);
    CHECK(ui::button_at(buttons, 12 * 16 + 4, 10 * 16 + 4) == ui::kStartOk);
    CHECK(ui::button_at(buttons, 13 * 16 + 4, 4 * 16 + 4) == ui::kStartFundingUp);
    {
        // A click on OK fires it on the press, and its pressed frame lasts the start screen's 25.
        ui::ButtonTracker t;
        t.timer = ui::kStartButtonTimer;
        ui::Pointer p{12 * 16 + 4, 10 * 16 + 4, true, false};
        CHECK(ui::process_buttons(buttons, t, p) == ui::kStartOk);
        CHECK(buttons[ui::kStartOk].state == ui::kStartButtonTimer);
    }

    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    ui::InterfaceArt art;
    try {
        art = ui::load_interface_art(dir);
    } catch (const gaius::formats::FormatError& e) {
        skip(std::string("interface files: ") + e.what());
        return;
    }
    const auto img = ui::compose_start_screen(art, 0, 0);
    // Gaius's extras stay in the black band above the panel.
    ui::StartExtras extras{"Tutorial Off", "Settings", false};
    const auto with = ui::compose_start_screen(art, 0, 0, &extras);
    size_t changed = 0, outside = 0;
    for (size_t i = 0; i < img.pixels.size(); ++i)
        if (img.pixels[i] != with.pixels[i]) {
            ++changed;
            if (i / 320 >= 32) ++outside;
        }
    CHECK(changed > 0 && outside == 0);
    // Another level and difficulty change only the values' stones.
    const auto other = ui::compose_start_screen(art, 9, 2);
    size_t moved = 0;
    for (size_t i = 0; i < img.pixels.size(); ++i) {
        if (img.pixels[i] == other.pixels[i]) continue;
        const int x = static_cast<int>(i % 320), y = static_cast<int>(i / 320);
        const bool in_values = (y >= 0x40 && y < 0x50 && x >= 0xF0 && x < 0x120) ||
                               (y >= 0x60 && y < 0x70 && x >= 0xF0 && x < 0x120) ||
                               (y >= 0x40 && y < 0x60 && x >= 0x20 && x < 0xA0);
        if (!in_values) ++moved;
    }
    CHECK(moved == 0);
    const fs::path shot = fs::path(dir) / "gaius_test_screens" / "7489533-caesar-dos-creating-a-new-mission.png";
    if (!fs::exists(shot)) { skip("start screen capture missing"); return; }
    // Trivial, Easy: the capture is pixel for pixel the screen, but for the pointer over Load (x 205-224, y 146-166).
    CHECK(compare_with_capture(img, art.palette, shot, {{204, 144, 22, 24}}) == 0);
}

void test_governor_dialogs() {
    std::printf("test_governor_dialogs (0x0BE7C requirements, 0x0C06A salary, 0x0C17D donation)\n");
    namespace ui = gaius::ui;
    // The arrows, cells (12, 6) and (13, 6), in the salary and donation dialogs only.
    CHECK(ui::governor_dialog_arrow(ui::GovernorDialog::Salary, 12 * 16, 6 * 16) == 1);
    CHECK(ui::governor_dialog_arrow(ui::GovernorDialog::Donation, 13 * 16 + 15, 6 * 16 + 15) == -1);
    CHECK(ui::governor_dialog_arrow(ui::GovernorDialog::Salary, 14 * 16, 6 * 16) == 0);
    CHECK(ui::governor_dialog_arrow(ui::GovernorDialog::Requirements, 12 * 16, 6 * 16) == 0);

    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    ui::InterfaceArt art;
    try {
        art = ui::load_interface_art(dir);
    } catch (const gaius::formats::FormatError& e) {
        skip(std::string("interface files: ") + e.what());
        return;
    }
    auto st = std::make_unique<CityState>(gaius::model::blank_state());
    const gaius::formats::IndexedImage picture = ui::blank_canvas();
    const auto outside = [](const gaius::formats::IndexedImage& a, const gaius::formats::IndexedImage& b, int x0,
                            int y0, int w, int h) {
        int n = 0;
        for (int y = 0; y < static_cast<int>(a.height); ++y)
            for (int x = 0; x < static_cast<int>(a.width); ++x) {
                const bool inside = x >= x0 && x < x0 + w && y >= y0 && y < y0 + h;
                const size_t i = static_cast<size_t>(y) * a.width + static_cast<size_t>(x);
                if (!inside && a.pixels[i] != b.pixels[i]) ++n;
            }
        return n;
    };
    const gaius::formats::IndexedImage base = ui::compose_governor_screen(*st, art, picture);
    CHECK(ui::compose_governor_dialog(*st, art, picture, ui::GovernorDialog::None).pixels == base.pixels);
    // Each dialog draws only inside its panel: 14 x 5 at (0x30, 0x40), 10 x 3 at (0x50, 0x50).
    for (int rank : {0, 1, 20}) {
        set_global_word(*st, 0x6C30, static_cast<int16_t>(rank));
        const auto governor = ui::compose_governor_screen(*st, art, picture);
        const auto req = ui::compose_governor_dialog(*st, art, picture, ui::GovernorDialog::Requirements);
        CHECK(outside(req, governor, 0x30, 0x40, 14 * 16, 5 * 16) == 0);
        CHECK(req.pixels != governor.pixels);
    }
    set_global_word(*st, 0x6C30, 1);
    set_global_word(*st, 0x6C2C, 120);
    const auto salary = ui::compose_governor_dialog(*st, art, picture, ui::GovernorDialog::Salary);
    CHECK(outside(salary, ui::compose_governor_screen(*st, art, picture), 0x50, 0x50, 10 * 16, 3 * 16) == 0);
    // 0x0A1F4, the welcome a province begins with: a 14 x 6 panel at (0x30, 0x20) and nothing outside it; the rank
    // and the province change it, and each only its own line (y 0x50 and y 0x6E, 16 characters from x 0x60).
    {
        const gaius::formats::IndexedImage blank = ui::blank_canvas();
        const auto welcome = ui::compose_welcome_screen(*st, art);
        CHECK(welcome.width == 320 && welcome.height == 200 && welcome.pixels != blank.pixels);
        CHECK(outside(welcome, blank, 0x30, 0x20, 14 * 16, 6 * 16) == 0);
        const int16_t rank_was = static_cast<int16_t>(global_word(*st, 0x6C30));
        const int16_t province_was = static_cast<int16_t>(global_word(*st, 0x6CA6));
        set_global_word(*st, 0x6C30, static_cast<int16_t>(rank_was == 2 ? 3 : 2));
        const auto ranked = ui::compose_welcome_screen(*st, art);
        CHECK(ranked.pixels != welcome.pixels && outside(ranked, welcome, 0x60, 0x50, 16 * 8, 12) == 0);
        set_global_word(*st, 0x6C30, rank_was);
        set_global_word(*st, 0x6CA6, static_cast<int16_t>(province_was == 5 ? 6 : 5));
        const auto moved_province = ui::compose_welcome_screen(*st, art);
        CHECK(moved_province.pixels != welcome.pixels && outside(moved_province, welcome, 0x60, 0x6E, 16 * 8, 12) == 0);
        set_global_word(*st, 0x6CA6, province_was);
    }
    // Inside the panel, the figure changes only its own place, (0x68, 0x64), 5 characters.
    set_global_word(*st, 0x6C2C, 9999);
    const auto salary2 = ui::compose_governor_dialog(*st, art, picture, ui::GovernorDialog::Salary);
    const auto moved = [&](const gaius::formats::IndexedImage& a, const gaius::formats::IndexedImage& b) {
        int inside_panel = 0, in_figure = 0;
        for (int y = 0x50; y < 0x80; ++y)
            for (int x = 0x50; x < 0xF0; ++x) {
                const size_t i = static_cast<size_t>(y) * a.width + static_cast<size_t>(x);
                if (a.pixels[i] == b.pixels[i]) continue;
                ++inside_panel;
                if (x >= 0x68 && x < 0x68 + 5 * 8 && y >= 0x64 && y < 0x6C) ++in_figure;
            }
        return inside_panel > 0 && inside_panel == in_figure;
    };
    CHECK(moved(salary, salary2));
    const auto donation = ui::compose_governor_dialog(*st, art, picture, ui::GovernorDialog::Donation);
    CHECK(outside(donation, ui::compose_governor_screen(*st, art, picture), 0x50, 0x50, 10 * 16, 3 * 16) == 0);
}

void test_forum_screens_art() {
    std::printf("test_forum_screens_art (0x0ACA7 histories, 0x09D22 industry report vs captures)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    gaius::ui::InterfaceArt art;
    try {
        art = gaius::ui::load_interface_art(dir);
    } catch (const gaius::formats::FormatError& e) {
        skip(std::string("interface files: ") + e.what());
        return;
    }
    CHECK(gaius::ui::number_text(5, 2, 1) == " 5" && gaius::ui::number_text(0, 3, 1) == "  0" &&
          gaius::ui::number_text(7, 3, 0) == "007" && gaius::ui::number_text(12345, 2, 1) == "45");

    auto st = std::make_unique<CityState>(gaius::model::blank_state());
    set_global_word(*st, 0x6C32, -9);  // the capture's "B.C. 24 - 10"
    const gaius::formats::IndexedImage history = gaius::ui::compose_history_screen(*st, art);
    const fs::path screens = fs::path(dir) / "gaius_test_screens";
    if (fs::exists(screens / "7907835-caesar-dos-city-stats.png")) {
        // The bars (the capture's city isn't one of the saves) and the pointer.
        std::vector<std::array<int, 4>> skip;
        for (const auto& graph : gaius::systems::forum::kHistoryGraphs)
            skip.push_back({graph.right_x - 13 * 8, graph.base_y - graph.max_height + 1, 14 * 8, graph.max_height});
        skip.push_back({72, 160, 24, 24});
        CHECK(compare_with_capture(history, art.palette, screens / "7907835-caesar-dos-city-stats.png", skip) == 0);

        // The bars: for each of the 56 slots, the height whose bar
        // (1F6F:236C's frame 0x36 or 0x37, its top rows standing on the base)
        // matches the capture exactly -- there must be one.
        int sw, sh, sc;
        unsigned char* shot =
            stbi_load((screens / "7907835-caesar-dos-city-stats.png").string().c_str(), &sw, &sh, &sc, 3);
        CHECK(shot != nullptr);
        if (shot) {
            int unmatched = 0, drawn = 0;
            for (const auto& graph : gaius::systems::forum::kHistoryGraphs) {
                for (int k = 0; k < 14; ++k) {
                    const int x = graph.right_x - 8 * k;
                    int best = -1;
                    for (int h = 0; h <= graph.max_height && best < 0; ++h) {
                        gaius::formats::IndexedImage patch = history;
                        if (h > 0) gaius::ui::draw_sprite_rows(patch, art.pointers, (x & 0xF) ? 0x36 : 0x37, x, graph.base_y, h);
                        bool same = true;
                        for (int yy = graph.base_y - graph.max_height + 1; yy <= graph.base_y && same; ++yy)
                            for (int xx = x; xx < x + 8 && same; ++xx) {
                                if (xx >= 72 && xx < 96 && yy >= 160 && yy < 184) continue;  // the pointer
                                const RGB c = art.palette.colors[patch.pixels[static_cast<size_t>(yy) * 320 + xx]];
                                const unsigned char* q = shot + (yy * 320 + xx) * 3;
                                same = (c.r >> 2) == (q[0] >> 2) && (c.g >> 2) == (q[1] >> 2) && (c.b >> 2) == (q[2] >> 2);
                            }
                        if (same) best = h;
                    }
                    if (best < 0) ++unmatched;
                    if (best > 0) ++drawn;
                }
            }
            stbi_image_free(shot);
            std::printf("  history bars: %d of 56 slots hold a bar, %d match no height\n", drawn, unmatched);
            CHECK(unmatched == 0 && drawn > 0);
        }
    }

    // The Treasurer against its capture: the capture's figures, and its funds
    // history's years BC 6 (newest) to BC 13. Each row's loss bar is fitted:
    // some width must match the capture exactly.
    const fs::path treasurer_shot = screens / "2053523-caesar-dos-managing-your-economy.png";
    if (fs::exists(treasurer_shot)) {
        auto t = std::make_unique<CityState>(gaius::model::blank_state());
        set_global_word(*t, 0x6C04, 5);
        set_global_word(*t, 0x6C02, 5);
        set_global_word(*t, 0x6C0E, 104);
        set_global_word(*t, 0x6BAE, 33);
        set_global_word(*t, 0x6BAC, 118);
        set_global_word(*t, 0x6BAA, 58);
        set_global_word(*t, 0x6BB4, -209);
        set_global_word(*t, 0x6BB6, -209);
        t->table_72.assign(68, 0);
        set_global_word(*t, 0x6B38, 7);
        for (int k = 0; k < 8; ++k) {
            const int year = -6 - k;
            t->table_72[static_cast<size_t>(7 - k) * 4] = static_cast<uint8_t>(year & 0xFF);
            t->table_72[static_cast<size_t>(7 - k) * 4 + 1] = static_cast<uint8_t>((year >> 8) & 0xFF);
        }
        const gaius::formats::IndexedImage bare = gaius::ui::compose_treasurer_screen(*t, art);
        const std::vector<std::array<int, 4>> skip = {{0x50 - 27, 0x1C, 28, 8 * 17}, {144, 96, 24, 24}};
        CHECK(compare_with_capture(bare, art.palette, treasurer_shot, skip) == 0);
        int sw, sh, sc;
        unsigned char* shot = stbi_load(treasurer_shot.string().c_str(), &sw, &sh, &sc, 3);
        if (shot) {
            int unmatched = 0, drawn = 0;
            for (int k = 0; k < 17; ++k) {
                int best = -1;
                for (int n = 0; n <= 28 && best < 0; ++n) {
                    gaius::formats::IndexedImage patch = bare;
                    gaius::ui::fill_rect(patch, 0x50 - n + 1, 0x1C + 8 * k, n, 6, 8);
                    bool same = true;
                    for (int yy = 0x1C + 8 * k; yy < 0x1C + 8 * k + 8 && same; ++yy)
                        for (int xx = 0x50 - 27; xx <= 0x50 && same; ++xx) {
                            const RGB c = art.palette.colors[patch.pixels[static_cast<size_t>(yy) * 320 + xx]];
                            const unsigned char* q = shot + (yy * 320 + xx) * 3;
                            same = (c.r >> 2) == (q[0] >> 2) && (c.g >> 2) == (q[1] >> 2) && (c.b >> 2) == (q[2] >> 2);
                        }
                    if (same) best = n;
                }
                if (best < 0) ++unmatched;
                if (best > 0) ++drawn;
            }
            stbi_image_free(shot);
            std::printf("  funds history: %d rows hold a loss bar, %d match no width\n", drawn, unmatched);
            CHECK(unmatched == 0 && drawn > 0);
        }
    }

    // The Military Advisor against its capture: "legion 2", the Prima Cohors
    // (the Eagle) waiting with morale 5 and 2 regular Centuries, wages 20,
    // conscription 10. The standard's animation frame is whichever matches.
    const fs::path legion_shot = screens / "2053333-caesar-dos-your-military-might.png";
    const fs::path sprite2 = fs::path(dir) / "SPRITE2.PL8";
    if (fs::exists(legion_shot) && fs::exists(sprite2)) {
        const gaius::formats::PL8Sheet cohort_sprites = gaius::formats::pl8::load(sprite2.string());
        auto l = std::make_unique<CityState>(gaius::model::blank_state());
        set_global_word(*l, 0x6CA6, 2);
        set_global_word(*l, gaius::systems::military::kRegulars, 2);
        set_global_word(*l, gaius::systems::military::kRegularsLastYear, 2);
        set_global_word(*l, gaius::systems::military::kArmyWages, 20);
        set_global_word(*l, gaius::systems::military::kConscription, 10);
        auto& c = l->objects[0].raw;
        c[0x06] = 1;
        c[0x07] = gaius::systems::military::kCohortType;
        c[0x31] = 10;
        c[gaius::systems::military::kCohortMorale] = 5;
        c[gaius::systems::military::kCohortRegulars] = 2;
        size_t best = SIZE_MAX;
        for (int counter = 0; counter < 16; counter += 4) {
            const gaius::formats::IndexedImage legion = gaius::ui::compose_legion_screen(*l, art, cohort_sprites, counter);
            best = std::min(best, compare_with_capture(legion, art.palette, legion_shot, {{72, 92, 24, 24}}));
        }
        CHECK(best == 0);
    }

    const fs::path warning_shot = screens / "7907838-caesar-dos-time-to-increase-taxes.png";
    if (fs::exists(warning_shot))
        CHECK(compare_with_capture(gaius::ui::compose_funds_warning_screen(art), art.palette, warning_shot,
                                   {{280, 120, 40, 40}}) == 0);
}

// The maps screen against the DOSBox capture of it (road layout, the city
// shown): everything but the map itself, whose city isn't one of the saves,
// and the mouse pointer.
void test_maps_screen() {
    std::printf("test_maps_screen (0x0B717 maps screen, 1F6F:0009 map colours vs the capture)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    const fs::path shot_path = fs::path(dir) / "gaius_test_screens" / "2053402-caesar-dos-evaluating-your-infrastructure.png";
    gaius::ui::MapsArt art;
    try {
        art = gaius::ui::load_maps_art(dir);
    } catch (const gaius::formats::FormatError& e) {
        skip(std::string("maps screen files: ") + e.what());
        return;
    }
    auto st = std::make_unique<CityState>(gaius::model::blank_state());
    // Colours by mode on a few cells.
    auto& city = st->city;
    city.tile[0][0] = 0x40;  // a road
    city.tile[0][1] = 0xD0;  // a house
    city.tile[0][2] = 0x10;  // low ground
    city.service_flags[0][1] = 0x21;
    city.unrest[0][1] = 17;
    city.land_value[0][2] = static_cast<uint8_t>(-3);
    using gaius::ui::MapMode;
    CHECK(gaius::ui::map_colour(city, MapMode::Roads, false, 0, 0) == 0xA);
    CHECK(gaius::ui::map_colour(city, MapMode::Roads, true, 1, 0) == 0);
    CHECK(gaius::ui::map_colour(city, MapMode::Water, false, 1, 0) == 0xF &&
          gaius::ui::map_colour(city, MapMode::Water, true, 1, 0) == 0xE);
    CHECK(gaius::ui::map_colour(city, MapMode::Administration, true, 1, 0) == 8);
    CHECK(gaius::ui::map_colour(city, MapMode::Trouble, false, 1, 0) == 0x18);
    CHECK(gaius::ui::map_colour(city, MapMode::LandValue, false, 2, 0) == 0x1D);
    CHECK(gaius::ui::map_colour(city, MapMode::None, false, 2, 0) == 0xC);
    bool toggle = false;
    MapMode mode = MapMode::None;
    CHECK(gaius::ui::maps_button_at(18 * 16 + 3, 5 * 16 + 3, toggle, mode) && mode == MapMode::Roads && !toggle);
    CHECK(gaius::ui::maps_button_at(18 * 16 + 3, 2 * 16 + 3, toggle, mode) && toggle);
    CHECK(!gaius::ui::maps_button_at(17 * 16, 2 * 16, toggle, mode));
    int cx = 0, cy = 0;
    CHECK(gaius::ui::maps_cell_at(0x16 + 5, 0x26 + 7, cx, cy) && cx == 5 && cy == 7 && !gaius::ui::maps_cell_at(0x7A, 0x30, cx, cy));

    if (!fs::exists(shot_path)) {
        skip("maps capture not found");
        return;
    }
    std::vector<uint8_t> rgb;
    gaius::ui::compose_maps_screen(city, MapMode::Roads, true, art, rgb);
    int sw, sh, sc;
    unsigned char* shot = stbi_load(shot_path.string().c_str(), &sw, &sh, &sc, 3);
    CHECK(shot != nullptr && sw == 320 && sh == 200);
    if (!shot) return;
    size_t total = 0, bad = 0;
    std::array<size_t, 8> by_row{};
    for (int y = 0; y < 200; ++y) {
        for (int x = 0; x < 320; ++x) {
            if (x >= 0x16 && x < 0x7A && y >= 0x26 && y < 0x8A) continue;  // the map
            if (x >= 280 && x < 308 && y >= 60 && y < 84) continue;        // the pointer
            const size_t i = static_cast<size_t>(y) * 320 + x;
            const unsigned char* q = shot + i * 3;
            const bool same = (rgb[i * 3] >> 2) == (q[0] >> 2) && (rgb[i * 3 + 1] >> 2) == (q[1] >> 2) &&
                              (rgb[i * 3 + 2] >> 2) == (q[2] >> 2);
            ++total;
            if (!same) {
                ++bad;
                ++by_row[static_cast<size_t>(y / 25)];
            }
        }
    }
    stbi_image_free(shot);
    std::printf("  around the map: %zu / %zu pixels differ (by 25-row band: %zu %zu %zu %zu %zu %zu %zu %zu)\n", bad,
                total, by_row[0], by_row[1], by_row[2], by_row[3], by_row[4], by_row[5], by_row[6], by_row[7]);
    CHECK(bad == 0);
}

// The map of the Empire against the DOSBox capture of it: EMAP2.VPX with the
// markers 0x0D21E draws, compared at 6-bit DAC level everywhere but the
// status line.
void test_empire_map_screen() {
    std::printf("test_empire_map_screen (0x09276 EMAP2.VPX, 0x0D21E markers vs the map capture)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    const fs::path shot_path = fs::path(dir) / "gaius_test_screens" / "7489888-caesar-dos-map.png";
    if (!fs::exists(shot_path) || !fs::exists(fs::path(dir) / "POINTERS.PL8")) {
        skip("map capture or POINTERS.PL8 not found");
        return;
    }
    const vpx::DecodeResult map = vpx::decode((fs::path(dir) / "EMAP2.VPX").string());
    const Palette pal = p32::load((fs::path(dir) / "EMAP2.P32").string());
    const gaius::formats::PL8Sheet pointers = gaius::formats::pl8::load((fs::path(dir) / "POINTERS.PL8").string());
    const auto markers = gaius::formats::screen_data::load_province_markers((fs::path(dir) / "EDATA.CSR").string());
    int sw, sh, sc;
    unsigned char* shot = stbi_load(shot_path.string().c_str(), &sw, &sh, &sc, 3);
    CHECK(shot != nullptr && sw == 320 && sh == 200);
    if (!shot) return;
    const auto mismatches = [&](const gaius::formats::IndexedImage& img) {
        size_t bad = 0;
        for (int y = 0; y < gaius::render::kGeneratingY - 2; ++y) {
            for (int x = 0; x < 320; ++x) {
                const RGB c = pal.colors[img.pixels[static_cast<size_t>(y) * 320 + x]];
                const unsigned char* q = shot + (y * 320 + x) * 3;
                bad += !((c.r >> 2) == (q[0] >> 2) && (c.g >> 2) == (q[1] >> 2) && (c.b >> 2) == (q[2] >> 2));
            }
        }
        return bad;
    };
    gaius::formats::IndexedImage out;
    std::vector<uint8_t> given(50, 0);
    gaius::render::render_empire_map(map.image, pointers, markers, given, -1, out);
    const size_t bare = mismatches(out);
    std::printf("  no markers: %zu mismatches above the status line\n", bare);
    // The capture is the new-province screen for Pamphylia (35), the only
    // province given: every pixel above the status line matches with its
    // marker, and not with the other provinces' frame.
    CHECK(bare > 0);
    given[35] = 1;
    gaius::render::render_empire_map(map.image, pointers, markers, given, 35, out);
    const size_t with_marker = mismatches(out);
    gaius::render::render_empire_map(map.image, pointers, markers, given, -1, out);
    const size_t other_frame = mismatches(out);
    std::printf("  Pamphylia's marker: %zu mismatches (%zu with frame 0x31)\n", with_marker, other_frame);
    CHECK(with_marker == 0 && other_frame > 0);
    stbi_image_free(shot);
}

void test_screen_data() {
    std::printf("test_screen_data (CONTFRM.GD8 Forum click map, EDATA.CSR province markers)\n");
    const char* assets = std::getenv("GAIUS_TEST_ASSETS");
    if (!assets) {
        skip("GAIUS_TEST_ASSETS not set");
        return;
    }
    const gaius::formats::screen_data::ClickMap map =
        gaius::formats::screen_data::load_click_map(std::string(assets) + "/CONTFRM.GD8");
    // The statue (1) at the top, the legionary (3), the Treasurer (5), and nothing in the corner.
    CHECK(map.region_at(84, 4) == 1 && map.region_at(32, 44) == 3 && map.region_at(150, 80) == 5);
    CHECK(map.region_at(316, 4) == 0 && map.region_at(-1, 0) == 0);
    const auto markers = gaius::formats::screen_data::load_province_markers(std::string(assets) + "/EDATA.CSR");
    CHECK(markers[0].x == 0x85 - 8 && markers[0].y == 0x93 - 32);
    bool on_screen = true;
    for (const auto& m : markers) on_screen = on_screen && m.x >= -8 && m.x < 320 && m.y >= -32 && m.y < 200;
    CHECK(on_screen);
}

void test_messages_and_speed() {
    std::printf("test_messages_and_speed (0x27A54-0x27D58 posters, 0x279AC timer, 0x27BA1, 0x0FAA2 speed gate, 0x0FA13 frame)\n");
    using namespace gaius::systems;
    using messages::Id;
    auto st = std::make_unique<CityState>(gaius::model::blank_state());

    // One message at a time, for 80 frames.
    messages::Board board;
    CHECK(board.post(messages::plain(Id::Unrest)) && board.timer == 80);
    CHECK(!board.post(messages::plain(Id::FirePrevention)) && board.current.id == Id::Unrest);
    for (int i = 0; i < 80; ++i) board.tick();
    CHECK(!board.showing() && board.post(messages::plain(Id::FirePrevention)));

    // The limited posters: one in five.
    messages::Board limited;
    int posted = 0;
    for (int i = 0; i < 5; ++i) {
        limited.timer = 0;
        if (messages::post_limited(*st, limited, messages::kFireCounter, messages::plain(Id::FirePrevention))) ++posted;
    }
    CHECK(posted == 1 && global_word(*st, messages::kFireCounter) == 1);
    limited.timer = 0;
    CHECK(messages::post_limited(*st, limited, messages::kFireCounter, messages::plain(Id::FirePrevention)) &&
          global_word(*st, messages::kFireCounter) == 5);

    // "Barbarians sighted" names the province in its first line.
    const messages::Message sighted = messages::sighted(0, 3, 4);
    CHECK(sighted.text.substr(7, 16) == "    Sicilia     " && sighted.place == messages::Place::Province &&
          sighted.text.size() == 54 && sighted.x == 3 && sighted.y == 4);

    // Milestones set their flags even when the message can't show.
    set_global_word(*st, 0x6C0E, 1500);
    messages::Board milestones;
    messages::check_milestones(*st, milestones);
    CHECK(st->table_10[0] == 1 && st->table_10[1] == 1 && st->table_10[2] == 0 &&
          milestones.current.id == Id::Population200);

    set_global_word(*st, 0x6BB8, 2);
    messages::Board tribute;
    messages::tribute_missed(*st, tribute);
    CHECK(tribute.current.id == Id::TributeAgain);

    set_global_word(*st, 0x6CA2, 900);
    CHECK(messages::funds_warning(*st) && !messages::funds_warning(*st));

    // The speed gate: speed s passes s / 10 of phases 0-9; phase 10 reads the
    // next row's first byte, so even speed 0 steps once in eleven frames.
    bool rows = true;
    for (int speed = 0; speed <= 100; speed += 10) {
        int n = 0;
        for (int p = 0; p < 10; ++p) n += month::speed_gate(speed, p) ? 1 : 0;
        rows = rows && n == speed / 10;
    }
    CHECK(rows && month::speed_gate(0, 10) && month::speed_gate(100, 10));

    // Eleven frames at speed 50 run six steps and draw eleven times.
    auto city = std::make_unique<CityState>(gaius::model::blank_state());
    month::SimState sim = month::sim_state_from_save(*city);
    sim.speed = 50;
    month::Random expected = sim.random;
    int steps = 0;
    for (int f = 0; f < 11; ++f) steps += month::run_frame(*city, sim) ? 1 : 0;
    for (int f = 0; f < 11; ++f) expected.advance();
    CHECK(steps == 6 && sim.step == 6 && sim.random.walk == expected.walk && sim.random.lfsr == expected.lfsr);
}

void test_campaign_start_province() {
    std::printf("test_campaign_start_province (0x5730 reset, 0x621F Prima Cohors, 0x6307 highway, 0x56B8 new game)\n");
    using namespace gaius::systems;
    auto st = std::make_unique<CityState>();
    st->global_words_128.assign(256, 0);
    st->final_state.assign(68, 0);
    st->table_480.assign(480, 7);
    st->table_60_c.assign(60, 9);
    month::Random rnd;
    campaign::new_game(*st, rnd);
    CHECK(global_word(*st, 0x6C32) == -13 && global_word(*st, 0x6C30) == 1 && global_word(*st, 0x6C2E) == 100);
    CHECK(global_word(*st, 0x6C98) == -12 && st->table_50.size() == 50);

    set_global_word(*st, 0x6C0C, 8000);
    set_global_word(*st, 0x6CA6, 20);
    st->city.land_value[3][3] = 9;
    actors::spawn(*st, 5, 10, 10);  // an invader still in the old city
    gaius::formats::empire2::EmpireMap map{};
    map.cells.fill(0x1D);
    map.cells[23 * 40 + 21] = 0x4A;
    map.cells[17 * 40 + 0] = 0x41;
    int variant = 0;
    campaign::start_province(*st, map, rnd, 0, variant);
    CHECK(global_word(*st, 0x6CA2) == 8000 && global_word(*st, plebs::kPlebs) == 120);
    CHECK(global_word(*st, 0x6BBA) == 50 && global_word(*st, military::kRegulars) == 2 && global_word(*st, 0x6C98) == -11);
    CHECK(st->city.land_value[3][3] == 0 && st->table_480[0] == 0 && st->table_60_c[0] == 0);
    CHECK(global_word(*st, 0x6C90) == 0 && global_word(*st, 0x6C8E) == 17 && st->empire.cells[17 * 40] == 0x78);
    CHECK(global_word(*st, 0x6BD6) == 9);  // province 20's Picts
    CHECK(global_word(*st, 0x6BE4) == 100 && global_word(*st, plebs::kFireNeed) == 1);
    int cohorts = 0, others = 0;
    for (const auto& a : st->objects) {
        if (!a.active()) continue;
        if (a.type() == military::kCohortType) {
            ++cohorts;
            CHECK(a.raw[0x2E] == 21 && a.raw[0x2F] == 23 && a.raw[0x2A] == 0 && a.raw[military::kCohortRegulars] == 2);
            CHECK(a.raw[0x31] == military::kCohortMobilized && a.raw[military::kCohortMorale] == 5);
        } else {
            ++others;
        }
    }
    CHECK(cohorts == 1 && others == 0 && global_word(*st, 0x6C12) == 1);
    bool no_plain_grass = true;
    for (const auto& row : st->city.tile)
        for (uint8_t t : row) no_plain_grass = no_plain_grass && t != 0x1D;
    CHECK(no_plain_grass);

    // Funds by rank.
    auto funds_at = [&](int rank) {
        set_global_word(*st, 0x6C30, rank);
        campaign::start_province(*st, map, rnd, 0, variant);
        return global_word(*st, 0x6CA2);
    };
    CHECK(funds_at(3) == 6000 && funds_at(6) == 4600 && funds_at(10) == 4000);
}

// The year turning inside run_step: the accounts run before the histories are
// written, so the funds history records the funds after the tribute.
void test_month_year_accounts() {
    std::printf("test_month_year_accounts (the yearly routine 0x28238 from run_step)\n");
    using namespace gaius::systems;
    auto st = std::make_unique<CityState>();
    st->global_words_128.assign(256, 0);
    st->final_state.assign(68, 0);
    st->table_720.assign(720, 0);
    set_global_word(*st, 0x6C1C, 11);
    set_global_word(*st, 0x6C32, -3);
    set_global_word(*st, 0x6C00, 72);  // a population tax rate of 6 all year
    set_global_word(*st, 0x6C04, 6);
    set_global_word(*st, 0x6C02, 5);
    set_global_word(*st, economy::kFunds, 100);
    set_global_word(*st, 0x6BBA, 50);
    st->city.tile[10][10] = 0xD7;  // 25 tax units
    st->city.service_flags[10][10] = 0x20;
    auto sim = month::sim_state_from_save(*st);
    CHECK(sim.industrial_rate_sum == 55);  // the loader's rate x month
    sim.step = 105;
    month::run_step(*st, sim);
    CHECK(sim.month == 0 && sim.year == -2);
    // 25 x 6 / 20 = 7 in tax; 100 + 7 - the tribute of 51 = 56; profit 7 - 51.
    CHECK(global_word(*st, 0x6BC6) == 7 && global_word(*st, economy::kFunds) == 56);
    CHECK(global_word(*st, 0x6BB6) == -44 && global_word(*st, 0x6C00) == 0 && sim.industrial_rate_sum == 0);
    CHECK(st->table_60_c.size() >= 8 && static_cast<int16_t>(st->table_60_c[4] | (st->table_60_c[5] << 8)) == -3 &&
          static_cast<int16_t>(st->table_60_c[6] | (st->table_60_c[7] << 8)) == 56);
}

void test_month_economy_matches_saves() {
    std::printf("test_month_economy_matches_saves (0x28621/0x28694/0x28800/0x28826 vs the real saves)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    for (const char* name : kRealSaves) {
        fs::path p = fs::path(dir) / "gaius_test_saves" / name;
        if (!fs::exists(p)) {
            skip(std::string(name) + " not found");
            continue;
        }
        auto st = std::make_unique<CityState>(load(save::load(p.string())));
        const uint16_t outputs[] = {0x6BF4, 0x6BCC, 0x6BFA, 0x6BF8, 0x6BF6};
        int saved[5];
        for (int i = 0; i < 5; ++i) saved[i] = global_word(*st, outputs[i], -9999);
        gaius::systems::month::run_economy(*st);
        int same = 0;
        for (int i = 0; i < 5; ++i) same += global_word(*st, outputs[i]) == saved[i];
        std::printf("  %s: %d/5 outputs reproduced (land value base %d, growth base %d)\n", name, same, saved[3], saved[4]);
        CHECK(same == 5);
    }
}

// Six saves of one session, each a month or less after the last (2026-09-14):
// CAESARUX.SAV continued as BAESARUX, AAESARUX, DAESARUX, EAESARUX, FAESARUX and
// GAESARUX. Neither the step counter nor the generator is saved, but the
// forum, workshop and barracks timers count down on fixed steps, so
// tools/month_check finds where each save sits in its month (findings section
// 24). Started from that step, run_step reproduces the next save's tiles,
// records, month, population words and every unrest cell. The walkers
// depend on the generator and aren't compared.
void test_month_consecutive_saves() {
    std::printf("test_month_consecutive_saves (run_step between six saves a month or less apart)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    using namespace gaius::systems;
    struct Leg {
        const char* from;
        const char* to;
        int start, steps;
    };
    // Each leg ends at the step the next one starts from: (start + steps) % 106.
    const Leg legs[] = {{"CAESARUX.SAV", "BAESARUX.SAV", 1, 181}, {"BAESARUX.SAV", "AAESARUX.SAV", 76, 87},
                        {"AAESARUX.SAV", "DAESARUX.SAV", 57, 53}, {"DAESARUX.SAV", "EAESARUX.SAV", 4, 72},
                        {"EAESARUX.SAV", "FAESARUX.SAV", 76, 61}, {"FAESARUX.SAV", "GAESARUX.SAV", 31, 27}};
    for (size_t i = 0; i < std::size(legs); ++i) {
        const Leg& leg = legs[i];
        if (i + 1 < std::size(legs)) CHECK((leg.start + leg.steps) % month::kStepsPerMonth == legs[i + 1].start);
        fs::path a = fs::path(dir) / "gaius_test_saves" / leg.from;
        fs::path b = fs::path(dir) / "gaius_test_saves" / leg.to;
        if (!fs::exists(a) || !fs::exists(b)) {
            skip(std::string(leg.to) + " not found");
            continue;
        }
        auto st = std::make_unique<CityState>(load(save::load(a.string())));
        const auto later = std::make_unique<CityState>(load(save::load(b.string())));
        auto differences = [&]() {
            int tiles = 0, land = 0;
            for (int y = 0; y < gaius::model::kCityH; ++y) {
                for (int x = 0; x < gaius::model::kCityW; ++x) {
                    tiles += st->city.tile[y][x] != later->city.tile[y][x];
                    land += st->city.unrest[y][x] != later->city.unrest[y][x];
                }
            }
            int records = (st->table_480 != later->table_480) + (st->table_120 != later->table_120) +
                          (st->table_720 != later->table_720);
            int globals = 0;
            for (uint16_t ds : {uint16_t{0x6C1C}, uint16_t{0x6C10}, uint16_t{0x6C0E}, uint16_t{0x6C00}})
                globals += global_word(*st, ds) != global_word(*later, ds);
            return std::array<int, 4>{tiles, records, globals, land};
        };
        const auto before = differences();
        auto sim = month::sim_state_from_save(*st);
        sim.step = leg.start;
        for (int k = 0; k < leg.steps; ++k) month::run_step(*st, sim);
        const auto after = differences();
        std::printf("  %s -> %s: before tiles %d, record tables %d, globals %d, unrest %d; after %d, %d, %d, %d\n",
                    leg.from, leg.to, before[0], before[1], before[2], before[3], after[0], after[1], after[2], after[3]);
        CHECK(before[1] + before[3] > 0);  // the pair really differs
        CHECK(after[0] == 0 && after[1] == 0 && after[2] == 0 && after[3] == 0);
    }
}

void test_month_state_from_saves() {
    std::printf("test_month_state_from_saves (calendar globals from the real saves)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    struct Case {
        const char* name;
        int month, year;
    };
    const Case cases[] = {{"CAESARXX.SAV", 9, -11}, {"CAESARWX.SAV", 1, -7}, {"CAESARVX.SAV", 4, -2}, {"CAESARUX.SAV", 6, -1},
                          {"CAESARXW.SAV", 4, -8},  {"CAESARXV.SAV", 1, -1}, {"CAESARXU.SAV", 9, 0},
                          {"CAESARXT.SAV", 7, 4},   {"CAESARXS.SAV", 7, 7},  {"CAESARXR.SAV", 10, 8},
                          {"CAESARXQ.SAV", 6, 14},  {"BAESARUX.SAV", 7, -1}, {"AAESARUX.SAV", 8, -1},
                          {"DAESARUX.SAV", 9, -1},  {"EAESARUX.SAV", 9, -1}, {"FAESARUX.SAV", 10, -1},
                          {"GAESARUX.SAV", 10, -1}};
    for (const Case& c : cases) {
        fs::path p = fs::path(dir) / "gaius_test_saves" / c.name;
        if (!fs::exists(p)) {
            skip(std::string(c.name) + " not found");
            continue;
        }
        const CityState st = load(save::load(p.string()));
        auto sim = gaius::systems::month::sim_state_from_save(st);
        std::printf("  %s: month %d, year %d, population units %d\n", c.name, sim.month, sim.year, sim.population_units);
        CHECK(sim.month == c.month && sim.year == c.year);
        CHECK(sim.population_units == gaius::systems::housing::population_units(st.city) ||
              std::string(c.name) == "CAESARVX.SAV" || std::string(c.name) == "CAESARXW.SAV" ||
              std::string(c.name) == "CAESARXQ.SAV" || std::string(c.name) == "BAESARUX.SAV" ||
              std::string(c.name) == "AAESARUX.SAV");  // houses that changed after the count
    }
}

// Walkers (0x6733/0x6946): an active actor's MOREMEN frame lands with its
// bottom edge at y + 8, an inactive one isn't drawn, and a building in the
// next row is drawn over it -- including the rows it rises above its
// footprint.
// 0x20204's animated and record-driven building frames, drawn from synthetic
// sheets whose frames are each filled with their own number: HOUSES frame i
// with 100 + i, HOUSES2 frame i with i + 1. No game assets needed.
void test_render_building_animation() {
    std::printf("test_render_building_animation (0x20204 animated frames and workshop records)\n");
    using namespace gaius::render;
    CitySprites s;
    auto solid = [](int v) {
        gaius::formats::PL8Frame fr;
        fr.width = 64;
        fr.height = 80;
        fr.pixels.assign(64 * 80, static_cast<uint8_t>(v));
        return fr;
    };
    for (int i = 0; i < 50; ++i) s.buildings.frames.push_back(solid(100 + i));
    for (int i = 0; i < 0x30; ++i) s.variants.frames.push_back(solid(i + 1));

    auto f = fresh();
    auto square = [&](uint8_t tile, int x, int y, int w, int h) {
        for (int dy = 0; dy < h; ++dy)
            for (int dx = 0; dx < w; ++dx) {
                f->city.tile[y + dy][x + dx] = tile;
                f->city.operational_state[y + dy][x + dx] = static_cast<uint8_t>(4 * dy + dx);
            }
    };
    square(0xEC, 2, 2, 2, 2);  // school
    f->city.land_value[2][2] = 13;
    square(0xEE, 10, 10, 1, 1);  // prefecture with four houses around
    for (const auto& [x, y] : std::initializer_list<std::pair<int, int>>{{9, 9}, {10, 9}, {11, 9}, {9, 10}})
        square(0xC8, x, y, 1, 1);
    square(0xF4, 20, 20, 2, 2);  // market
    square(0xF1, 30, 30, 3, 2);  // coliseum
    square(0xE8, 50, 10, 1, 1);  // bath house, watered
    f->city.operational_state[10][50] |= 0x10;
    square(0xF5, 40, 40, 3, 3);  // workshop with a record
    square(0xF6, 60, 40, 3, 3);  // workshop without one
    std::vector<uint8_t> workshops(720, 0), barracks(120, 0);
    workshops[0] = 40;
    workshops[2] = 40;
    workshops[4] = 3;   // goods
    workshops[8] = 1;   // active
    workshops[16] = 5;  // production level
    barracks[4] = 2;    // read as record 30's goods
    barracks[16] = 4;   // read as record 30's level

    auto draw = [&](int ticks) {
        RenderPhase p;
        p.ticks = ticks;
        p.population_units = 250;
        p.housing_land_value_base = 1;
        p.workshop_records = &workshops;
        p.barracks_records = &barracks;
        gaius::formats::IndexedImage img;
        render_city(f->city, s, 0, 0, 100, 100, img, p);
        return img;
    };
    auto at = [](const gaius::formats::IndexedImage& img, int col, int row) {
        return static_cast<int>(img.pixels[static_cast<size_t>(row * kCellPx + 8) * img.width + col * kCellPx + 8]);
    };

    const auto still = draw(0);
    CHECK(at(still, 2, 2) == 100 + 0x24);    // school: its HOUSES frame
    CHECK(at(still, 10, 10) == 100 + 0x26);  // prefecture
    CHECK(at(still, 20, 20) == 5 + 1);       // market at rest
    CHECK(at(still, 30, 30) == 100 + 0x29);  // coliseum
    CHECK(at(still, 50, 10) == 0 + 1);       // watered bath house
    CHECK(at(still, 40, 40) == 6 + 1);       // workshop top, at rest
    CHECK(at(still, 40, 42) == 8 + 5 + 1);   // level 5
    CHECK(at(still, 42, 42) == 0x10 + 3 + 1);  // goods 3
    CHECK(at(still, 60, 42) == 8 + 4 + 1);   // no record: the barracks bytes
    CHECK(at(still, 62, 42) == 0x10 + 2 + 1);

    const auto moving = draw(2);  // DS:0x6D3E & 6 = 2: stride 1
    CHECK(at(moving, 2, 2) == 0x1E + 1 + 1);
    CHECK(at(moving, 10, 10) == 0x1B + 1 + 1);
    CHECK(at(moving, 40, 40) == 0x21 + 1 + 1);  // level 5, above 2
    CHECK(at(moving, 60, 40) == 0x24 + 1 + 1);  // no record: the barracks byte reads as level 4
    CHECK(at(draw(8), 50, 10) == 100 + 0x20);   // bit 8: the HOUSES frame
    CHECK(at(draw(16), 20, 20) == 0x19 + 1);    // DS:0x6D3C & 0x30 = 0x10
    CHECK(at(draw(100), 30, 30) == 0x2B + 1);   // DS:0x6D3A = 100
}

void test_render_walkers() {
    std::printf("test_render_walkers (actor list and draw order, 0x6733 / 0x6946)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    gaius::render::CitySprites sprites;
    try {
        sprites = gaius::render::load_city_sprites(dir);
    } catch (const FormatError& e) {
        skip(std::string("city sprites not loadable: ") + e.what());
        return;
    }
    const int frame = 2;
    if (static_cast<int>(sprites.people.frames.size()) <= frame || sprites.people.frames[frame].pixels.empty()) {
        skip("MOREMEN.PL8 frame 2 missing");
        return;
    }
    const PL8Frame& sprite = sprites.people.frames[frame];

    auto f = fresh();
    for (auto& row : f->city.tile) row.fill(0xFF);  // draws nothing
    std::array<Actor, kActorCount> actors{};
    auto set = [](Actor& a, int fr, int x, int y, int active, int type) {
        a.raw[0] = static_cast<uint8_t>(fr);
        a.raw[2] = static_cast<uint8_t>(x & 0xFF);
        a.raw[3] = static_cast<uint8_t>(x >> 8);
        a.raw[4] = static_cast<uint8_t>(y & 0xFF);
        a.raw[5] = static_cast<uint8_t>(y >> 8);
        a.raw[6] = static_cast<uint8_t>(active);
        a.raw[7] = static_cast<uint8_t>(type);
    };
    const int ax = 80, ay = 64;  // feet at y 72: row 4
    set(actors[3], frame, ax, ay, 1, 8);

    IndexedImage walker;
    gaius::render::render_city(f->city, sprites, 0, 0, 20, 11, walker, {}, &actors);
    int drawn = 0, wrong = 0;
    for (int y = 0; y < sprite.height; ++y) {
        for (int x = 0; x < sprite.width; ++x) {
            const uint8_t p = sprite.pixels[static_cast<size_t>(y) * sprite.width + x];
            if (p == 0) continue;
            ++drawn;
            const int oy = ay + 8 - sprite.height + y, ox = ax + x;
            wrong += walker.pixels[static_cast<size_t>(oy) * walker.width + ox] != p;
        }
    }
    CHECK(drawn > 0);
    CHECK(wrong == 0);

    actors[3].raw[6] = 0;  // inactive
    IndexedImage none;
    gaius::render::render_city(f->city, sprites, 0, 0, 20, 11, none, {}, &actors);
    CHECK(std::all_of(none.pixels.begin(), none.pixels.end(), [](uint8_t p) { return p == 0; }));
    actors[3].raw[6] = 1;

    // A house (0xCF: 16x16, rising 12 rows) in row 5, below the walker's row.
    f->city.tile[5][5] = 0xCF;
    f->city.operational_state[5][5] = 0;
    IndexedImage both, building;
    gaius::render::render_city(f->city, sprites, 0, 0, 20, 11, both, {}, &actors);
    gaius::render::render_city(f->city, sprites, 0, 0, 20, 11, building);
    int covered = 0, mismatches = 0;
    for (size_t i = 0; i < both.pixels.size(); ++i) {
        const uint8_t expect = building.pixels[i] ? building.pixels[i] : walker.pixels[i];
        mismatches += both.pixels[i] != expect;
        covered += building.pixels[i] != 0 && walker.pixels[i] != 0;
    }
    std::printf("  walker pixels %d; covered by the house in front %d; composite mismatches %d\n", drawn, covered,
                mismatches);
    CHECK(covered > 0);
    CHECK(mismatches == 0);
}

// The building metrics table (3496:14B2) against HOUSES.PL8: frame i is
// width x (height + extra) of tile 0xC8 + i, for tiles 0xC8-0xF2. (Frame 43,
// an 8x16 sprite, isn't one: tile 0xF3 draws from HOUSES2.PL8.)
void test_render_building_metrics() {
    std::printf("test_render_building_metrics (3496:14B2 table vs HOUSES.PL8 frame sizes)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    fs::path p = fs::path(dir) / "HOUSES.PL8";
    if (!fs::exists(p)) { skip("HOUSES.PL8 not found under " + dir); return; }
    const PL8Sheet sheet = pl8::load(p.string());
    int checked = 0, matched = 0;
    for (size_t i = 0; i < 43 && i < sheet.frames.size(); ++i) {
        if (sheet.frames[i].pixels.empty()) continue;
        const auto& m = gaius::render::kBuildingMetrics[i];
        ++checked;
        matched += sheet.frames[i].width == m.width && sheet.frames[i].height == m.height + m.extra;
    }
    std::printf("  %d/%d frames match\n", matched, checked);
    CHECK(checked == 43);
    CHECK(matched == checked);
}

// render_city against DOSBox captures of the running game. The screenshots'
// own cities aren't available as saves, so each case rebuilds just one
// building at the cell where the capture shows it, renders the view, and
// compares that building's pixels at 6-bit DAC level. Footprints are copied
// opaque and must match exactly; the rows a sprite rises above its footprint
// are transparent, so only the pixels the render actually draws there are
// compared.
void test_render_city_matches_screenshots() {
    std::printf("test_render_city_matches_screenshots (render_city vs DOSBox captures)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    const fs::path screens = fs::path(dir) / "gaius_test_screens";
    if (!fs::exists(screens)) { skip("gaius_test_screens/ not found under " + dir); return; }
    gaius::render::CitySprites sprites;
    try {
        sprites = gaius::render::load_city_sprites(dir);
    } catch (const FormatError& e) {
        skip(std::string("city sprites not loadable: ") + e.what());
        return;
    }

    struct Case {
        const char* screenshot;
        int tile;
        int col, row, w_cells, h_cells;
        int extra;  // rows above the footprint to compare
    };
    const Case cases[] = {
        {"2049596-caesar-dos-main-game-screen.png", 0xF5, 14, 6, 3, 3, 2},  // top rows + actor-less bottom row
        {"2049596-caesar-dos-main-game-screen.png", 0xED, 15, 3, 2, 2, 0},
        {"2049596-caesar-dos-main-game-screen.png", 0xC9, 9, 3, 1, 1, 0},
        {"2049596-caesar-dos-main-game-screen.png", 0xF4, 10, 3, 2, 2, 0},  // market, HOUSES2 frame 5
        {"7910232-caesar-dos-forum-romanum.png", 0xCD, 7, 3, 2, 1, 8},      // house pair rising 8 rows
    };
    for (const Case& c : cases) {
        const fs::path shot_path = screens / c.screenshot;
        if (!fs::exists(shot_path)) {
            skip(std::string(c.screenshot) + " not found");
            continue;
        }
        auto f = fresh();
        // Everything else is tile 0xFF, which draws nothing, so the rows a
        // sprite rises into stay index 0 wherever it's transparent.
        for (auto& row : f->city.tile) row.fill(0xFF);
        for (int dy = 0; dy < c.h_cells; ++dy) {
            for (int dx = 0; dx < c.w_cells; ++dx) {
                f->city.tile[c.row + dy][c.col + dx] = static_cast<uint8_t>(c.tile);
                f->city.operational_state[c.row + dy][c.col + dx] = static_cast<uint8_t>(4 * dy + dx);
            }
        }
        IndexedImage view;
        gaius::render::render_city(f->city, sprites, 0, 0, 20, 11, view);

        int w, h, channels;
        unsigned char* shot = stbi_load(shot_path.string().c_str(), &w, &h, &channels, 3);
        CHECK(shot != nullptr && w == 320 && h == 200);
        if (!shot) continue;
        int compared = 0, mismatches = 0;
        const int x0 = c.col * 16, y_foot = c.row * 16;
        for (int y = y_foot - c.extra; y < y_foot + c.h_cells * 16; ++y) {
            for (int x = x0; x < x0 + c.w_cells * 16; ++x) {
                const uint8_t idx = view.pixels[static_cast<size_t>(y) * view.width + x];
                if (y < y_foot && idx == 0) continue;  // transparent above the footprint
                const RGB col = sprites.palette.colors[idx];
                const unsigned char* s = shot + (y * w + x) * 3;
                ++compared;
                if ((col.r >> 2) != (s[0] >> 2) || (col.g >> 2) != (s[1] >> 2) || (col.b >> 2) != (s[2] >> 2)) ++mismatches;
            }
        }
        stbi_image_free(shot);
        std::printf("  tile 0x%02X at cell (%d,%d): %d/%d pixels match\n", c.tile, c.col, c.row, compared - mismatches,
                    compared);
        CHECK(compared > 0);
        CHECK(mismatches == 0);
    }
}

// The control panel's icon table against a DOSBox capture of the city view,
// which shows panel page 1: each command's POINTERS.PL8 frame, drawn at
// (8 + 24 * slot, 180), matches the capture pixel for pixel.
void test_ui_command_icons_match_screenshot() {
    std::printf("test_ui_command_icons_match_screenshot (panel tables DS:0x11BA vs DOSBox capture)\n");
    using C = gaius::systems::construction::CommandId;
    // Page 1's slots in the order the capture shows them: the back arrow, then each command with the icon the click
    // code pairs it with (the handler in record j belongs to slot j + 1; see command_icon_frame).
    const C page1[] = {C::MainToolbar, C::Road, C::Plaza, C::ReservoirPipe, C::Well, C::Fountain, C::Wall, C::Tower,
                       C::Barracks, C::Prefecture, C::Forum};
    const int frames[] = {28, 7, 19, 8, 11, 12, 10, 16, 14, 17, 18};
    for (size_t i = 0; i < std::size(page1); ++i) CHECK(gaius::ui::command_icon_frame(page1[i]) == frames[i]);
    // Page 2 (culture) and the main bar, from the same tables: a Temple is a cross, a Hospital a plus, a School 1+1=2,
    // an Oracle an eye, a Hippodrome a horse.
    CHECK(gaius::ui::command_icon_frame(C::Temple) == 23);
    CHECK(gaius::ui::command_icon_frame(C::Hospital) == 30);
    CHECK(gaius::ui::command_icon_frame(C::School) == 32);
    CHECK(gaius::ui::command_icon_frame(C::Oracle) == 31);
    CHECK(gaius::ui::command_icon_frame(C::Hippodrome) == 26);
    CHECK(gaius::ui::command_icon_frame(C::Housing) == 9);
    CHECK(gaius::ui::command_icon_frame(C::ClearArea) == 5);

    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    const fs::path shot_path = fs::path(dir) / "gaius_test_screens" / "2049596-caesar-dos-main-game-screen.png";
    const fs::path icons_path = fs::path(dir) / "POINTERS.PL8";
    const fs::path shade = fs::path(dir) / "SHADE.256";
    if (!fs::exists(shot_path) || !fs::exists(icons_path) || !fs::exists(shade)) {
        skip("main-game screenshot, POINTERS.PL8 or SHADE.256 not found under " + dir);
        return;
    }
    const PL8Sheet icons = pl8::load(icons_path.string());
    const Palette pal = pal256::load(shade.string());
    int w, h, channels;
    unsigned char* shot = stbi_load(shot_path.string().c_str(), &w, &h, &channels, 3);
    CHECK(shot != nullptr && w == 320 && h == 200);
    if (!shot) return;
    int compared = 0, mismatches = 0;
    for (size_t slot = 0; slot < std::size(page1); ++slot) {
        const PL8Frame& icon = icons.frames[static_cast<size_t>(gaius::ui::command_icon_frame(page1[slot]))];
        const int x0 = 8 + 24 * static_cast<int>(slot), y0 = 180;
        for (int y = 0; y < icon.height; ++y) {
            for (int x = 0; x < icon.width; ++x) {
                const RGB c = pal.colors[icon.pixels[static_cast<size_t>(y) * icon.width + x]];
                const unsigned char* s = shot + ((y0 + y) * w + (x0 + x)) * 3;
                ++compared;
                if ((c.r >> 2) != (s[0] >> 2) || (c.g >> 2) != (s[1] >> 2) || (c.b >> 2) != (s[2] >> 2)) ++mismatches;
            }
        }
    }
    stbi_image_free(shot);
    std::printf("  11 icons: %d/%d pixels match\n", compared - mismatches, compared);
    CHECK(mismatches == 0);
}

// DS:0F64, the engine's character -> FONT1.PL8 frame table.
void test_ui_game_font_table() {
    std::printf("test_ui_game_font_table (DS:0F64 char -> frame)\n");
    CHECK(gaius::ui::game_glyph_frame('a') == 0);
    CHECK(gaius::ui::game_glyph_frame('z') == 25);
    CHECK(gaius::ui::game_glyph_frame('A') == 26);
    CHECK(gaius::ui::game_glyph_frame('Z') == 51);
    CHECK(gaius::ui::game_glyph_frame('1') == 52);
    CHECK(gaius::ui::game_glyph_frame('0') == 61);
    CHECK(gaius::ui::game_glyph_frame('.') == 68);
    CHECK(gaius::ui::game_glyph_frame(' ') == -1);
    CHECK(gaius::ui::game_glyph_frame('\x01') == -1);
    CHECK(gaius::ui::game_text_width("Housing", 1) == 56);
}

// The game's font against a DOSBox capture of the building menu, whose title
// reads "Housing" at (204,12) in FONT1.PL8. Drawn over a sentinel colour so
// only the pixels the glyphs cover are compared, at 6-bit DAC level.
void test_ui_game_font_matches_screenshot() {
    std::printf("test_ui_game_font_matches_screenshot (FONT1.PL8 via DS:0F64 vs DOSBox capture)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    const fs::path shot_path = fs::path(dir) / "gaius_test_screens" / "2053010-caesar-dos-building-your-city.png";
    const fs::path shade = fs::path(dir) / "SHADE.256";
    if (!fs::exists(shot_path) || !fs::exists(shade)) {
        skip("building-menu screenshot or SHADE.256 not found under " + dir);
        return;
    }
    gaius::ui::GameFont font;
    try {
        font = gaius::ui::load_game_font(dir, pal256::load(shade.string()));
    } catch (const FormatError& e) {
        skip(std::string("FONT1.PL8 not loadable: ") + e.what());
        return;
    }

    const int w = 320, h = 200;
    std::vector<uint8_t> rgb(static_cast<size_t>(w) * h * 3);
    for (size_t i = 0; i < rgb.size(); i += 3) {
        rgb[i] = 1;
        rgb[i + 1] = 2;
        rgb[i + 2] = 3;
    }
    gaius::ui::draw_game_text(rgb, w, h, 204, 12, "Housing", 1, font);

    int sw, sh, sc;
    unsigned char* shot = stbi_load(shot_path.string().c_str(), &sw, &sh, &sc, 3);
    CHECK(shot != nullptr && sw == w && sh == h);
    if (!shot) return;
    int drawn = 0, mismatches = 0;
    for (int y = 12; y < 12 + gaius::ui::kGameGlyphPx; ++y) {
        for (int x = 204; x < 204 + 7 * gaius::ui::kGameGlyphPx; ++x) {
            const uint8_t* p = &rgb[(static_cast<size_t>(y) * w + x) * 3];
            if (p[0] == 1 && p[1] == 2 && p[2] == 3) continue;
            const unsigned char* s = shot + (y * w + x) * 3;
            ++drawn;
            if ((p[0] >> 2) != (s[0] >> 2) || (p[1] >> 2) != (s[1] >> 2) || (p[2] >> 2) != (s[2] >> 2)) ++mismatches;
        }
    }
    stbi_image_free(shot);
    std::printf("  \"Housing\": %d/%d glyph pixels match\n", drawn - mismatches, drawn);
    CHECK(drawn > 50);
    CHECK(mismatches == 0);
}

void test_save_corpus_real() {
    std::printf("test_save_corpus_real (the real saves from three play sessions)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    fs::path saves = fs::path(dir) / "gaius_test_saves";
    const auto& names = kRealSaves;
    for (const char* n : names) {
        if (!fs::exists(saves / n)) {
            skip("real save fixture missing: " + (saves / n).string());
            return;
        }
    }

    for (const char* n : names) {
        save::SaveFile sf = save::load((saves / n).string());
        CHECK(sf.raw.size() == save::kSaveSize);
        CityState st = gaius::model::load(sf);
        save::SaveFile out = gaius::model::serialize(st);
        CHECK(out.raw == sf.raw);
    }

    save::SaveFile ux = save::load((saves / "CAESARUX.SAV").string());
    CityState st = gaius::model::load(ux);

    struct Component { int cells, w, h, r0, c0; };
    auto components = [&](uint8_t tid) {
        std::vector<Component> out;
        std::vector<uint8_t> seen(10000, 0);
        for (int r = 0; r < 100; ++r) {
            for (int c = 0; c < 100; ++c) {
                if (seen[r * 100 + c] || st.city.tile[r][c] != tid) continue;
                std::vector<std::pair<int, int>> stack{{r, c}};
                seen[r * 100 + c] = 1;
                int n = 0, r0 = r, r1 = r, c0 = c, c1 = c;
                while (!stack.empty()) {
                    auto [y, x] = stack.back();
                    stack.pop_back();
                    ++n;
                    r0 = y < r0 ? y : r0;
                    r1 = y > r1 ? y : r1;
                    c0 = x < c0 ? x : c0;
                    c1 = x > c1 ? x : c1;
                    const int dy[] = {1, -1, 0, 0};
                    const int dx[] = {0, 0, 1, -1};
                    for (int k = 0; k < 4; ++k) {
                        int ny = y + dy[k], nx = x + dx[k];
                        if (ny < 0 || ny >= 100 || nx < 0 || nx >= 100) continue;
                        if (seen[ny * 100 + nx] || st.city.tile[ny][nx] != tid) continue;
                        seen[ny * 100 + nx] = 1;
                        stack.push_back({ny, nx});
                    }
                }
                out.push_back({n, c1 - c0 + 1, r1 - r0 + 1, r0, c0});
            }
        }
        return out;
    };

    // Every placing command whose seed tile the player actually built in this
    // session. (Temple is absent on purpose: its 0xD8 seed had already grown
    // into its 0xE0 stage by this save.)
    const CommandId built[] = {CommandId::BathHouses, CommandId::Oracle,   CommandId::School,
                               CommandId::Hospital,   CommandId::Prefecture, CommandId::Barracks,
                               CommandId::Theater,    CommandId::Coliseum, CommandId::Hippodrome,
                               CommandId::HeavyIndustry, CommandId::Market};
    for (CommandId id : built) {
        PlacementSpec spec = placement_spec(id);
        int w = spec.kind == PlacementKind::SingleCell ? 1 : spec.width;
        int h = spec.kind == PlacementKind::SingleCell ? 1 : spec.height;
        auto comps = components(spec.seed_tile);
        CHECK(!comps.empty());
        for (const auto& cp : comps) {
            CHECK(cp.w == w);
            CHECK(cp.h == h);
            CHECK(cp.cells == w * h);
            // ...and the engine wrote each cell's part index, 4*dy + dx.
            for (int dy = 0; dy < cp.h; ++dy)
                for (int dx = 0; dx < cp.w; ++dx)
                    CHECK((st.city.operational_state[cp.r0 + dy][cp.c0 + dx] & 0x0F) == 4 * dy + dx);
        }
    }
}

// formats/save's kGlobalWordDsAddress (the save writer's address order),
// checked against real saves three ways that don't depend on each other.
void test_save_corpus_globals() {
    std::printf("test_save_corpus_globals (writer-order DS table vs real saves)\n");
    using save::kGlobalWordDsAddress;
    CHECK(kGlobalWordDsAddress[0] == 0x6CE2);
    CHECK(kGlobalWordDsAddress[0x3E / 2] == 0x6CA2);  // the treasury
    CHECK(kGlobalWordDsAddress[0xC2 / 2] == 0x6C0E);  // one variable written twice...
    CHECK(kGlobalWordDsAddress[0xDC / 2] == 0x6C0E);  // ...here too
    bool has_6cb8 = false;
    for (uint16_t a : kGlobalWordDsAddress) has_6cb8 = has_6cb8 || a == 0x6CB8;
    CHECK(!has_6cb8);  // never saved

    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    fs::path saves = fs::path(dir) / "gaius_test_saves";
    const auto& names = kRealSaves;
    for (const char* n : names) {
        if (!fs::exists(saves / n)) {
            skip("real save fixture missing: " + (saves / n).string());
            return;
        }
    }

    auto word_at_ds = [](const save::SaveFile& sf, uint16_t ds, int copy) -> int {
        const uint8_t* blk = sf.block("global_words_128").first;
        int seen = 0;
        for (size_t i = 0; i < 128; ++i) {
            if (kGlobalWordDsAddress[i] != ds) continue;
            if (seen++ != copy) continue;
            return blk[2 * i] | (blk[2 * i + 1] << 8);
        }
        return -1;
    };

    const int funds[] = {7182, 4692, 3210, 3144};
    for (int k = 0; k < 4; ++k) {
        save::SaveFile sf = save::load((saves / names[k]).string());
        const uint8_t* tiles = sf.block("city_tiles_100x100").first;

        // 1. The treasury, falling as the player built.
        CHECK(word_at_ds(sf, 0x6CA2, 0) == funds[k]);
        // 2. The variable saved twice holds one value in both copies.
        CHECK(word_at_ds(sf, 0x6C0E, 0) == word_at_ds(sf, 0x6C0E, 1));
        // 3. Two statistics the tick publishes equal the grid's own counts, using
        //    the tile sets read off the handlers that feed each counter.
        int buildings = 0, roads = 0;
        for (int i = 0; i < 10000; ++i) {
            const uint8_t t = tiles[i];
            if ((t >= 0xC8 && t <= 0xE8) || (t >= 0xEA && t <= 0xF3) || t == 0xF5 || t == 0xF6) ++buildings;
            if (t >= 0x36 && t <= 0x40) ++roads;
        }
        CHECK(word_at_ds(sf, 0x6BF2, 0) == buildings);
        CHECK(word_at_ds(sf, 0x6BF0, 0) == roads);
    }
}

// The strongest check in this suite. The engine rebuilds A2C4 land value and
// C9D4's service bits from scratch every tick (routine 0x2C8D3 resets them,
// then every dispatched tile adds to them), so one reset_tick plus one full
// dispatch pass over a real save's own tile grid must reproduce the layers the
// ORIGINAL ENGINE saved -- every cell, every service bit. It does, in all four
// saves: systems::service checked against the game itself, not against
// transcribed parameters. tools/sim_check prints the same comparison with
// per-quarter and per-tile breakdowns when something doesn't match.
// The scan counters and the events they trigger (0x2BC26 and its siblings,
// 0x2C4EA, 0x2C525, 0x2C54E), and a burning tile (0x29624).
void test_service_events() {
    std::printf("test_service_events (scan counters, road wear, collapse, fire)\n");
    using namespace gaius::systems;
    using gaius::systems::service::CityEvent;
    auto f = fresh();
    for (int x = 10; x <= 12; ++x) f->city.tile[10][x] = 0x36;
    f->svc.road_wear_target = 2;
    for (int x = 10; x <= 12; ++x) service::dispatch_tile(f->city, f->svc, x, 10);
    CHECK(f->city.tile[10][11] == 0x1D && f->city.tile[10][12] == 0x36);
    CHECK(f->svc.road_count == 3 && f->svc.road_wear_target == -1);

    std::vector<std::array<int, 3>> events;
    f->svc.on_event = [&](CityEvent e, int x, int y) { events.push_back({static_cast<int>(e), x, y}); };
    for (int x = 20; x <= 22; ++x) f->city.tile[20][x] = 0xC8;
    f->city.tile[20][23] = 0xF4;  // a market isn't a counted building
    f->svc.collapse_target = 1;
    f->svc.fire_target = 3;
    for (int x = 20; x <= 23; ++x) service::dispatch_tile(f->city, f->svc, x, 20);
    CHECK(events.size() == 2);
    if (events.size() == 2) {
        CHECK(events[0] == (std::array<int, 3>{static_cast<int>(CityEvent::Collapse), 20, 20}));
        CHECK(events[1] == (std::array<int, 3>{static_cast<int>(CityEvent::Fire), 22, 20}));
    }
    CHECK(f->svc.building_count == 3 && f->svc.market_count == 1);
    CHECK(f->svc.collapse_target == -1 && f->svc.fire_target == -1);
    f->svc.on_event = nullptr;

    // 0x126BA: the building one cell north of (21,21) catches fire.
    month::Random random;
    construction::burn(f->city, random, 21, 21, 0);
    const int burnt = f->city.tile[20][21];
    CHECK(burnt == 0xA8 || burnt == 0xAB || burnt == 0xAE || burnt == 0xB1);

    // 0x29624: a burning tile burns out when 028A is above 90...
    f->city.tile[30][30] = 0xA8;
    f->city.tile[30][31] = 0xC8;
    month::Random r;
    r.prev_low7 = 95;
    int spreads = 0, spread_dir = -1, spread_x = -1, spread_y = -1;
    housing::DevelopmentContext ctx;
    ctx.random = &r;
    ctx.spread_fire = [&](int x, int y, int d) {
        ++spreads;
        spread_dir = d;
        spread_x = x;
        spread_y = y;
    };
    housing::develop_row(f->city, 30, ctx);
    CHECK(f->city.tile[30][30] == 0xA7 && r.prev_low7 == 127 && spreads == 0);
    // ...and otherwise spreads to the neighbour the walk picks, if it's a building.
    f->city.tile[30][30] = 0xA8;
    r.prev_low7 = 10;
    r.walk = 58;  // & 7 = 2: east
    housing::develop_row(f->city, 30, ctx);
    CHECK(f->city.tile[30][30] == 0xA8 && r.prev_low7 == 42);
    CHECK(spreads == 1 && spread_dir == 2 && spread_x == 30 && spread_y == 30);
}

// 0x2DF7D at step 105: four draws, and a target picked by halving the draw
// until it fits the count.
void test_month_event_roll() {
    std::printf("test_month_event_roll (0x2DF7D at step 105)\n");
    using namespace gaius::systems::month;
    auto f = fresh();
    for (int x = 0; x < 100; ++x) f->city.tile[80][x] = 0xC8;
    SimState sim;
    sim.step = 105;
    sim.collapse_threshold = 0;
    Random expect = sim.random;
    expect.advance();  // the frame's draw
    expect.advance();  // road wear: threshold 99, never
    expect.advance();  // collapse
    int target = -1;
    if (expect.walk > 0) {
        int v = static_cast<int16_t>(static_cast<uint16_t>(expect.draw));
        for (int i = 0; i < 16; ++i) {
            v = v >= 0 ? v / 2 : -((-v + 1) / 2);
            if (v <= 100) {
                target = v;
                break;
            }
        }
    }
    expect.advance();  // fire
    expect.advance();  // the fourth roll
    run_step(f->city, sim);
    CHECK(sim.service.building_count == 100);
    CHECK(target > 0 && sim.service.collapse_target == target);
    CHECK(sim.service.road_wear_target == -1 && sim.service.fire_target == -1);
    CHECK(sim.random.lfsr == expect.lfsr && sim.random.walk == expect.walk);
}

// 0x28238's history writes when the year turns (findings section 22).
void test_month_yearly_history() {
    std::printf("test_month_yearly_history (0x28853-0x2894F at the turn of the year)\n");
    using namespace gaius::systems::month;
    using gaius::model::global_word;
    using gaius::model::set_global_word;
    auto st = std::make_unique<CityState>();
    st->global_words_128.assign(256, 0);
    st->final_state.assign(68, 0);
    set_global_word(*st, 0x6BC6, 7);
    set_global_word(*st, 0x6BC4, 8);
    set_global_word(*st, 0x6CA2, 900);
    set_global_word(*st, 0x6C10, 11);
    set_global_word(*st, 0x6BB6, -5);
    set_global_word(*st, 0x6B38, 16);  // table_72's index wraps after 17 records
    SimState sim;
    sim.year = -3;
    sim.month = 11;
    sim.step = 105;
    run_step(*st, sim);
    CHECK(sim.year == -2 && global_word(*st, 0x6C32) == -2);
    auto rec = [](const std::vector<uint8_t>& t, int i, int w) {
        const size_t o = static_cast<size_t>(i) * 4 + static_cast<size_t>(w) * 2;
        return o + 1 < t.size() ? static_cast<int>(static_cast<int16_t>(t[o] | (t[o + 1] << 8))) : 9999;
    };
    // The accounts run first (systems::economy::run_year): an empty city at
    // 0 % pays no taxes, so the preset 7 and 8 become 0, and the funds pay the
    // tribute of 1 (the due word starts at 0 here), leaving 899 and a loss of 1.
    CHECK(global_word(*st, 0x6B36) == 1 && rec(st->table_60_a, 1, 0) == -3 && rec(st->table_60_a, 1, 1) == 0);
    CHECK(rec(st->table_60_b, 1, 1) == 0 && rec(st->table_60_c, 1, 1) == 899 && rec(st->table_60_d, 1, 1) == 11);
    CHECK(global_word(*st, 0x6B38) == 0 && rec(st->table_72, 0, 0) == -3 && rec(st->table_72, 0, 1) == -1);
    run_step(*st, sim);  // not a new year: nothing more recorded
    CHECK(global_word(*st, 0x6B36) == 1);
}

void test_save_corpus_simulation() {
    std::printf("test_save_corpus_simulation (reset_tick + dispatch reproduces saved A2C4 and C9D4 service bits)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    fs::path saves = fs::path(dir) / "gaius_test_saves";
    const auto& names = kRealSaves;
    for (const char* n : names) {
        if (!fs::exists(saves / n)) {
            skip("real save fixture missing: " + (saves / n).string());
            return;
        }
    }

    const uint8_t bits[6] = {0x01, 0x04, 0x08, 0x20, 0x40, 0x80};
    for (const char* n : names) {
        save::SaveFile sf = save::load((saves / n).string());
        auto saved = std::make_unique<CityState>(gaius::model::load(sf));
        auto f = fresh();
        f->city = saved->city;
        const uint8_t* globals = sf.block("global_words_128").first;
        for (int i = 0; i < 128; ++i)
            if (save::kGlobalWordDsAddress[i] == 0x6BF8)
                f->svc.housing_land_value_base = globals[2 * i] | (globals[2 * i + 1] << 8);

        // CAESARXS.SAV was written between steps 101 and 102: the reset and the
        // water pass had run (population matches too) but none of the four
        // scans, so its land value and every service bit but water are still zero.
        const bool before_scans = std::string(n) == "CAESARXS.SAV";
        if (before_scans) {
            reset_tick(f->city, f->svc);
            apply_water(f->city);
        } else {
            rebuild_services(f->city, f->svc);
        }

        int land_value_match = 0;
        int bit_match[6] = {0, 0, 0, 0, 0, 0};
        for (int y = 0; y < gaius::model::kCityH; ++y) {
            for (int x = 0; x < gaius::model::kCityW; ++x) {
                if (f->city.land_value[y][x] == saved->city.land_value[y][x]) ++land_value_match;
                for (int b = 0; b < 6; ++b) {
                    if ((f->city.service_flags[y][x] & bits[b]) == (saved->city.service_flags[y][x] & bits[b]))
                        ++bit_match[b];
                }
            }
        }
        // CAESARXW.SAV: a house next to the road at row 38 changed after the last
        // scan (one more building cell than the published count, population one
        // unit off), and the land value around it differs in 43 cells.
        const bool changed_after_scan = std::string(n) == "CAESARXW.SAV";
        CHECK(land_value_match == (changed_after_scan ? 9957 : 10000));
        for (int b = 0; b < 6; ++b) CHECK(bit_match[b] == 10000);
        // The water pass also rewrites fountain tiles (0xB9/0xBA, 0xBB-0xBD) and
        // their levels in 7BB4. Seven of these saves have reservoirs and working
        // fountains; the rebuild leaves every tile and 7BB4 byte as saved.
        int tiles_changed = 0, levels_changed = 0;
        for (int y = 0; y < gaius::model::kCityH; ++y) {
            for (int x = 0; x < gaius::model::kCityW; ++x) {
                tiles_changed += f->city.tile[y][x] != saved->city.tile[y][x];
                levels_changed += f->city.operational_state[y][x] != saved->city.operational_state[y][x];
            }
        }
        CHECK(tiles_changed == 0);
        CHECK(levels_changed == 0);
        if (before_scans) continue;  // its published counts are the previous month's
        // The scan counters against what the engine published at its last step 105.
        using gaius::model::global_word;
        std::printf("  %s: roads %d (saved %d), building cells %d (saved %d), markets/4 %d (%d), industry/16 %d (%d), "
                    "schools/4 %d (%d)\n",
                    n, f->svc.road_count, global_word(*saved, 0x6BF0), f->svc.building_count, global_word(*saved, 0x6BF2),
                    f->svc.market_count / 4, global_word(*saved, 0x6BEE), f->svc.industry_count / 16,
                    global_word(*saved, 0x6BEA), f->svc.school_count / 4, global_word(*saved, 0x6BEC));
        CHECK(f->svc.road_count == global_word(*saved, 0x6BF0));
        CHECK(f->svc.building_count == global_word(*saved, 0x6BF2) + (changed_after_scan ? 1 : 0));
    }
}

// population_units against the engine's own count, DS:0x6C10 (stored x4 at
// DS:0x6C0E), in the real saves. The engine counts at step 101 of each month
// and houses change during steps 0-99 of the next, so a save taken mid-month
// can hold tiles that changed after the count (0x2C93F is the only writer of
// DS:0x6C10, and it counts every 0xC8-0xD7 cell unconditionally). Eight saves
// match exactly. CAESARVX.SAV is 2 units higher and holds exactly one 0xCF: the
// +2 of a single 0xCB -> 0xCF upgrade made after that month's count.
// CAESARXW.SAV is 1 low and CAESARXQ.SAV 32 high, the same way (not pinned to
// individual houses: one save can't show which houses changed). BAESARUX.SAV
// and AAESARUX.SAV are 1 and 2 low: the next saves show the house at row 24,
// column 74 going 0xD0 -> 0xCF -> 0xCB after each count.
void test_save_corpus_population() {
    std::printf("test_save_corpus_population (population_units vs saved DS:0x6C10)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    fs::path saves = fs::path(dir) / "gaius_test_saves";
    const auto& names = kRealSaves;
    for (const char* n : names) {
        if (!fs::exists(saves / n)) {
            skip("real save fixture missing: " + (saves / n).string());
            return;
        }
    }
    auto word_at_ds = [](const save::SaveFile& sf, uint16_t ds) -> int {
        const uint8_t* blk = sf.block("global_words_128").first;
        for (size_t i = 0; i < 128; ++i)
            if (save::kGlobalWordDsAddress[i] == ds) return blk[2 * i] | (blk[2 * i + 1] << 8);
        return -1;
    };
    for (const char* n : names) {
        save::SaveFile sf = save::load((saves / n).string());
        auto st = std::make_unique<CityState>(gaius::model::load(sf));
        const int units = population_units(st->city);
        const int saved = word_at_ds(sf, 0x6C10);
        CHECK(word_at_ds(sf, 0x6C0E) == 4 * saved);
        if (std::string(n) == "CAESARVX.SAV") {
            int cf_cells = 0;
            for (int y = 0; y < gaius::model::kCityH; ++y)
                for (int x = 0; x < gaius::model::kCityW; ++x)
                    if (st->city.tile[y][x] == 0xCF) ++cf_cells;
            CHECK(cf_cells == 1);
            CHECK(units - saved == kPopulationUnitsPerCell[0xCF - 0xC8] - kPopulationUnitsPerCell[0xCB - 0xC8]);
        } else if (std::string(n) == "CAESARXW.SAV") {
            CHECK(units - saved == -1);
        } else if (std::string(n) == "CAESARXQ.SAV") {
            CHECK(units - saved == 32);
        } else if (std::string(n) == "BAESARUX.SAV") {
            CHECK(units - saved == -1);  // saved at step 76-83, after row 24's 0xD0 -> 0xCF
        } else if (std::string(n) == "AAESARUX.SAV") {
            CHECK(units - saved == -2);  // saved at step 57-64, after row 24's 0xCF -> 0xCB
        } else {
            CHECK(units == saved);
        }
    }
}

void test_exepack_golden_decode() {
    std::printf("test_exepack_golden_decode (US-build CSR.EXE, known dest_len*16 + embedded strings)\n");
    std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }

    fs::path p = fs::path(dir) / "CSR.EXE";
    if (!fs::exists(p)) { skip("CSR.EXE not found under " + dir); return; }

    exepack::DecodeResult r = exepack::decode(p.string());
    // Established in CAESAR_REVERSE_ENGINEERING_COMPLETE.md section 3.2:
    // decompressed image is exactly 0x797A0 (497568) bytes for the
    // already-analyzed US build. decode() itself already asserts
    // image.size() == dest_len*16, so this is really checking that
    // dest_len itself is the expected value for this specific file.
    CHECK(r.image.size() == 0x797A0);
    CHECK(r.header.signature == 0x4252);

    auto find = [&](const char* needle) {
        std::string hay(reinterpret_cast<const char*>(r.image.data()), r.image.size());
        return hay.find(needle) != std::string::npos;
    };
    CHECK(find("Borland C++ - Copyright 1991 Borland Intl."));
    CHECK(find("CaesarXX.sav"));
    CHECK(find("Caesar - Online help"));
}

// --- Phase 5: toolbar UI (ui/metrics, ui/font, ui/toolbar) -------------
//
// All headless: ui/ deliberately has no SDL dependency, so layout and
// hit-testing are testable as pure functions. The invariant these exist
// to protect is the one in ui/toolbar.hpp's header -- a drawn button and
// its touch target can never drift apart -- which is checked directly by
// test_ui_hit_test_matches_drawn_buttons below.

void test_ui_metrics_scale_together() {
    std::printf("test_ui_metrics_scale_together\n");
    using namespace gaius::ui;

    // The masterplan's floor clause: "Original toolbar icon sizes are a
    // floor, not a ceiling, on touch targets." Every breakpoint must be
    // at least the original 16px, and the touch ones strictly above it.
    for (auto bp : {Breakpoint::Desktop, Breakpoint::Handheld, Breakpoint::Phone, Breakpoint::Tv}) {
        Metrics m = metrics_for(bp);
        CHECK(m.scale >= 1);
        CHECK(m.icon_px >= kOriginalIconPx);
        CHECK(m.button_px() > m.icon_px);  // padding is real, not zero
    }
    // Desktop reproduces the original exactly; touch goes above it.
    CHECK(metrics_for(Breakpoint::Desktop).icon_px == kOriginalIconPx);
    CHECK(metrics_for(Breakpoint::Phone).icon_px > kOriginalIconPx);
    CHECK(metrics_for(Breakpoint::Handheld).icon_px > kOriginalIconPx);

    // "resizes toolbar icons, text, and hit targets together" -- text
    // and icon must move in lockstep, not independently.
    Metrics d = metrics_for(Breakpoint::Desktop);
    Metrics p = metrics_for(Breakpoint::Phone);
    CHECK(p.icon_px == d.icon_px * (p.scale / d.scale));
    CHECK(p.glyph_scale == d.glyph_scale * (p.scale / d.scale));
    CHECK(p.label_h == d.label_h * (p.scale / d.scale));

    // The measured constants: PANEL1.VPX's panel is rows 176..199.
    CHECK(kOriginalPanelTop + kOriginalPanelH == kOriginalScreenH);

    // Touch presence, not window size, decides. The regression this
    // guards: a small *window* on a desktop must stay Desktop, or a mouse
    // user gets 36px buttons and a panel filling half the screen.
    CHECK(breakpoint_for(960, 600, false) == Breakpoint::Desktop);
    CHECK(breakpoint_for(320, 200, false) == Breakpoint::Desktop);
    CHECK(breakpoint_for(3840, 2160, false) == Breakpoint::Desktop);  // Tv is opt-in, never inferred
    CHECK(breakpoint_for(960, 440, true) == Breakpoint::Phone);
    CHECK(breakpoint_for(1280, 800, true) == Breakpoint::Handheld);
    // Orientation must not change the answer.
    CHECK(breakpoint_for(440, 960, true) == breakpoint_for(960, 440, true));
}

// The funds figure joins the label row only when the two fit the panel
// together; otherwise the label is drawn exactly as it would be alone.
void test_ui_toolbar_funds_label() {
    std::printf("test_ui_toolbar_funds_label\n");
    using namespace gaius::ui;
    using gaius::systems::construction::CommandId;
    const CommandId tools[] = {CommandId::Housing, CommandId::Road};
    const Toolbar bar(tools, 2, metrics_for(Breakpoint::Desktop), 320, 200);
    auto color = [](uint8_t) { return gaius::formats::RGB{0, 0, 0}; };
    auto draw = [&](const char* funds) {
        std::vector<uint8_t> rgb(320 * 200 * 3, 0);
        render(bar, 0, -1, color, rgb, 320, 200, nullptr, nullptr, nullptr, "Housing, 2 Dn", funds);
        return rgb;
    };
    const auto plain = draw(nullptr);
    CHECK(draw("Funds 3144 Dn") != plain);
    CHECK(draw("") == plain);
    CHECK(draw("Funds 3144 Dn and a great deal more text than the panel could ever hold") == plain);
}

void test_ui_toolbar_layout() {
    std::printf("test_ui_toolbar_layout\n");
    using namespace gaius::ui;
    using gaius::systems::construction::CommandId;

    const CommandId tools[] = {CommandId::Housing, CommandId::Well,     CommandId::Temple,
                               CommandId::Theater, CommandId::Coliseum, CommandId::Hippodrome};
    const int n = 6;

    for (auto bp : {Breakpoint::Desktop, Breakpoint::Handheld, Breakpoint::Phone, Breakpoint::Tv}) {
        Metrics m = metrics_for(bp);
        Toolbar bar(tools, n, m, 320, 200);

        CHECK(bar.count() == n);
        // Panel is anchored to the bottom of the screen and fits in it.
        Rect p = bar.panel();
        CHECK(p.x == 0);
        CHECK(p.w == 320);
        CHECK(p.y + p.h == 200);
        CHECK(p.h > 0 && p.h < 200);
        CHECK(p.h <= 100);  // at most half the screen: past that it pages
        CHECK(bar.paged() ? (bar.columns() - 2) * bar.rows() * bar.pages() >= n : bar.rows() * bar.columns() >= n);

        // Every button lies inside the panel on its page, and none on a
        // page overlap.
        for (int i = 0; i < n; ++i) {
            bar.show_tool(i);
            Rect b = bar.button(i);
            CHECK(b.w == m.button_px() && b.h == m.button_px());
            CHECK(b.y >= p.y && b.y + b.h <= p.y + p.h);
            CHECK(b.x >= 0 && b.x + b.w <= 320);
            for (int j = i + 1; j < n; ++j) {
                Rect o = bar.button(j);
                if (o.w == 0) continue;  // another page
                bool disjoint = b.x + b.w <= o.x || o.x + o.w <= b.x || b.y + b.h <= o.y || o.y + o.h <= b.y;
                CHECK(disjoint);
            }
        }
    }

    // Out-of-range indices give an empty rect, not UB -- button() is
    // reachable from input handling.
    Toolbar bar(tools, n, metrics_for(Breakpoint::Desktop), 320, 200);
    CHECK(bar.button(-1).w == 0);
    CHECK(bar.button(n).w == 0);

    // The real viewer ring must fit in one row at desktop scale, the way
    // the original's 16 icons did in its measured 24px bar.
    const CommandId ring[] = {CommandId::Housing,  CommandId::Well,       CommandId::Fountain, CommandId::ReservoirPipe,
                              CommandId::Temple,   CommandId::BathHouses, CommandId::Hospital, CommandId::School,
                              CommandId::Oracle,   CommandId::Theater,    CommandId::Coliseum, CommandId::Hippodrome,
                              CommandId::Barracks, CommandId::Prefecture, CommandId::Market,   CommandId::HeavyIndustry};
    Toolbar full(ring, 16, metrics_for(Breakpoint::Desktop), 320, 200);
    CHECK(full.rows() == 1);
    CHECK(full.panel().h <= 32);  // comparable to the original's 24px bar
}

void test_ui_original_bar() {
    std::printf("test_ui_original_bar (the original's three-page control bar)\n");
    using namespace gaius::ui;
    using gaius::systems::construction::CommandId;
    const CommandId ring[] = {CommandId::Road, CommandId::Temple, CommandId::Housing, CommandId::Forum, CommandId::Workshop};
    // Page sizes and the arrows: 9 buttons on the main bar, 11 on each other page, a back arrow first on those.
    CHECK(original_bar_page(0).size() == 9 && original_bar_page(1).size() == 11 && original_bar_page(2).size() == 11);
    CHECK(original_bar_page(1)[0].kind == BarKind::Back && original_bar_page(2)[0].kind == BarKind::Back);
    CHECK(original_bar_page(0)[7].kind == BarKind::Page && original_bar_page(0)[7].page == 1);
    CHECK(original_bar_page(0)[8].kind == BarKind::Page && original_bar_page(0)[8].page == 2);
    // Every button has an icon frame, and every page-1 and page-2 tool agrees with command_icon_frame.
    for (int page = 0; page < kBarPages; ++page)
        for (const BarButton& b : original_bar_page(page)) {
            CHECK(b.frame >= 0);
            if (b.kind == BarKind::Tool) CHECK(b.frame == command_icon_frame(b.command));
        }
    // At 1x the bar is the original's, in one row of its 11 slots; at 3x and 4x it falls back to the flat list.
    Toolbar bar(ring, 5, metrics_for_scale(1), 320, 200, true);
    CHECK(bar.original_bar() && bar.rows() == 1 && bar.count() == 9 && bar.bar_page() == 0 && !bar.paged());
    CHECK(!Toolbar(ring, 5, metrics_for_scale(4), 320, 200, true).original_bar());
    CHECK(!Toolbar(ring, 5, metrics_for_scale(1), 320, 200, false).original_bar());
    // The original's geometry: a 24-row panel at the bottom, 16 x 16 icons at x = 8 + 24 * slot, 4 rows into it.
    CHECK(bar.panel().y == 200 - kBarPanelH && bar.panel().h == kBarPanelH && bar.panel().w == 320);
    for (int i = 0; i < bar.count(); ++i) {
        const Rect r = bar.button(i);
        CHECK(r.x == 8 + 24 * i && r.y == bar.panel().y + 4 && r.w == 16 && r.h == 16);
    }
    CHECK(!Toolbar(ring, 5, metrics_for_scale(2), 320, 200, true).original_bar());  // only at 1x
    // Drawn without the game's files: the panel, a frame round the chosen command, and the funds as five digits.
    {
        std::vector<uint8_t> rgb(320 * 200 * 3, 0);
        render_original_bar(bar, 4, nullptr, nullptr, nullptr, nullptr, 8000, rgb, 320, 200);
        const auto lit = [&](int x0, int y0, int x1, int y1) {
            for (int y = y0; y < y1; ++y)
                for (int x = x0; x < x1; ++x)
                    if (rgb[(static_cast<size_t>(y) * 320 + x) * 3] != 0) return true;
            return false;
        };
        CHECK(lit(0, 176, 320, 200) && !lit(0, 0, 320, 176));
        CHECK(lit(kBarFundsX, kBarFundsY, kBarFundsX + 40, kBarFundsY + 7));  // the funds
        const Rect chosen = bar.button(4);
        CHECK(lit(chosen.x - 1, chosen.y - 1, chosen.x, chosen.y + chosen.h + 1));  // the frame round the chosen command
    }
    // The buttons sit in slots from the left; a click on one answers with its index, and the others' rects are empty.
    for (int i = 0; i < bar.count(); ++i) {
        const Rect r = bar.button(i);
        CHECK(r.w > 0 && bar.hit_test(r.x + 1, r.y + 1) == i);
    }
    CHECK(bar.button(9).w == 0);
    // Selecting a command turns to its page; the housing button is on the main bar, the road's on the first page.
    bar.show_command(CommandId::Temple);
    CHECK(bar.bar_page() == 2 && bar.count() == 11 && bar.index_of(CommandId::Temple) == 1);
    bar.show_command(CommandId::Road);
    CHECK(bar.bar_page() == 1 && bar.index_of(CommandId::Road) == 1 && bar.index_of(CommandId::Temple) == -1);
    bar.show_command(CommandId::Housing);
    CHECK(bar.bar_page() == 0 && bar.index_of(CommandId::Housing) == 5);
    // The Tower is shown and available (transcribed 2026-12-12); the label row names a button.
    bar.set_bar_page(1);
    CHECK(bar.entry(7).command == CommandId::Tower && bar.entry(7).available);
    CHECK(std::string(bar.label(1)) == "Road" && std::string(bar.label(0)) == "Main Toolbar");
    bar.set_bar_page(0);
    CHECK(std::string(bar.label(0)) == "Go to Province" && std::string(bar.label(1)) == "Go to Forum");
    // The flat list's buttons are all tools, in order, and the original-bar calls work on it as well.
    Toolbar flat(ring, 5, metrics_for_scale(1), 320, 200);
    CHECK(!flat.original_bar() && flat.entry(1).kind == BarKind::Tool && flat.entry(1).command == CommandId::Temple);
    CHECK(flat.index_of(CommandId::Forum) == 3);
    flat.show_command(CommandId::Workshop);
    CHECK(flat.page() == 0);
}

// What the original draws over the city: the type menus' rows, the minimap's colours, the notice texts.
void test_viewer_overlays() {
    std::printf("test_viewer_overlays (type menu rows, minimap, notice texts)\n");
    namespace vw = gaius::viewer;
    // The menu's eight rows, 12 apart from y = 47 (a row's text is at 48), between the panel's edges; nothing outside them.
    CHECK(vw::type_menu_item(160, 47) == 0 && vw::type_menu_item(160, 58) == 0 && vw::type_menu_item(160, 59) == 1);
    CHECK(vw::type_menu_item(160, 48 + 12 * 7) == 7 && vw::type_menu_item(160, 48 + 12 * 8) == -1);
    CHECK(vw::type_menu_item(64, 60) == -1 && vw::type_menu_item(160, 20) == -1);
    CHECK(vw::type_menu_contains(64, 16) && vw::type_menu_contains(255, 159) && !vw::type_menu_contains(256, 100) &&
          !vw::type_menu_contains(100, 160));
    // The minimap (0x21CE8): a block is water when any of its tiles is 0 or 0x4A-0x91 (drawn in
    // test_province_view_captures against a capture).
    CHECK(vw::minimap_water(0x00) && vw::minimap_water(0x4A) && vw::minimap_water(0x91));
    CHECK(!vw::minimap_water(0x05) && !vw::minimap_water(0x1D) && !vw::minimap_water(0x92) && !vw::minimap_water(0xA4));
    // The notice texts: 40-character records, news prefixed ROME-, advice LOCAL-.
    for (const char* t : gaius::systems::administration::kNewsText) CHECK(std::strlen(t) == 40 && std::string(t).find("ROME-") == 1);
    for (const char* t : gaius::systems::administration::kAdviceText) CHECK(std::strlen(t) == 40 && std::string(t).find("LOCAL-") == 1);
    CHECK(std::string(gaius::systems::administration::kNewsText[1]).find("Emperor is dangerously ill") != std::string::npos);
}

// The province view's own bar (DS:0x123E), the panel pictures the executable picks, the message box and Gaius's pointer.
void test_ui_province_bar() {
    std::printf("test_ui_province_bar (DS:0x123E: back to the city, the Forum, the province commands)\n");
    using namespace gaius::ui;
    using C = gaius::systems::construction::CommandId;
    const std::vector<BarButton>& page = original_bar_page(kBarProvincePage);
    CHECK(kBarPages == 4 && kBarProvincePage == 3 && page.size() == 11);
    // Slot by slot: back to the city 13, Forum 35, clear 40, road 41, Imperial Highway 42, Fort 15, Great Wall 43, Great
    // Tower 39, Patrol 36, Attack 37, Go Home 38 -- and the command ids the handlers before them set (35, 36, 42, 29,
    // 37, 41, 31, 32, 33; Halt, 30, has no button).
    const int frames[] = {13, 35, 40, 41, 42, 15, 43, 39, 36, 37, 38};
    const int ids[] = {0, 0, 35, 36, 42, 29, 37, 41, 31, 32, 33};
    for (size_t i = 0; i < 11; ++i) CHECK(page[i].frame == frames[i] && page[i].province == ids[i]);
    CHECK(page[0].kind == BarKind::Back && page[1].kind == BarKind::Go && page[1].command == C::GoToForum);
    for (size_t i = 2; i < 11; ++i) CHECK(page[i].kind == BarKind::Province);
    CHECK(page[5].command == C::Fort && page[8].command == C::CohortPatrol && page[9].command == C::CohortAttack &&
          page[10].command == C::CohortGoHome);
    // The three city pages list none of them, and the province page lists no city tool.
    for (int p = 0; p < 3; ++p)
        for (const BarButton& b : original_bar_page(p)) CHECK(b.kind != BarKind::Province);
    for (const BarButton& b : page) CHECK(b.kind != BarKind::Tool && b.kind != BarKind::Page);

    const C ring[] = {C::Road};
    Toolbar bar(ring, 1, metrics_for_scale(1), 320, 200, true);
    bar.set_bar_page(kBarProvincePage);
    CHECK(bar.original_bar() && bar.bar_page() == kBarProvincePage && bar.count() == 11);
    CHECK(std::string(bar.label(0)) == "Go to City" && std::string(bar.label(1)) == "Go to Forum" &&
          std::string(bar.label(2)) == "Clear Area" && std::string(bar.label(4)) == "Highway" &&
          std::string(bar.label(6)) == "Great Wall" && std::string(bar.label(7)) == "Great Tower" &&
          std::string(bar.label(8)) == "Cohort Patrol");
    // Every name fits the plaque (15 characters of the large font from x = 196), and every slot has an icon.
    for (int i = 0; i < bar.count(); ++i) {
        CHECK(std::strlen(bar.label(i)) <= 15 && bar.entry(i).frame >= 0);
        const Rect r = bar.button(i);
        CHECK(r.x == 8 + 24 * i && r.w == 16 && bar.hit_test(r.x + 1, r.y + 1) == i);
    }
    // The panel picture: the main one for page 0 and the province page, the second for the building pages.
    BarArt art;
    art.main.width = art.build.width = 320;
    art.main.height = art.build.height = 200;
    art.main.pixels.assign(320 * 200, 1);
    art.build.pixels.assign(320 * 200, 2);
    gaius::formats::Palette pal;
    pal.colors[1] = {10, 20, 30};
    pal.colors[2] = {200, 100, 50};
    const auto corner = [&](int page) {
        bar.set_bar_page(page);
        std::vector<uint8_t> rgb(320 * 200 * 3, 0);
        render_original_bar(bar, -1, &art, nullptr, &pal, nullptr, 0, rgb, 320, 200);
        return std::array<int, 3>{rgb[(180 * 320 + 3) * 3], rgb[(180 * 320 + 3) * 3 + 1], rgb[(180 * 320 + 3) * 3 + 2]};
    };
    CHECK(corner(0) == (std::array<int, 3>{10, 20, 30}) && corner(kBarProvincePage) == (std::array<int, 3>{10, 20, 30}));
    CHECK(corner(1) == (std::array<int, 3>{200, 100, 50}) && corner(2) == (std::array<int, 3>{200, 100, 50}));

    const std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    // The executable (0x0FDED) loads PANEL1A for page 0 and the province view and PANEL1D for pages 1 and 2; both are
    // full screens of the city palette and differ where the bar is.
    try {
        const auto a = gaius::formats::vpx::decode((fs::path(dir) / "PANEL1A.VPX").string()).image;
        const auto d = gaius::formats::vpx::decode((fs::path(dir) / "PANEL1D.VPX").string()).image;
        CHECK(a.width == 320 && a.height == 200 && d.width == 320 && d.height == 200);
        int differing = 0;
        for (int y = 176; y < 200; ++y)
            for (int x = 0; x < 320; ++x)
                if (a.pixels[static_cast<size_t>(y) * 320 + x] != d.pixels[static_cast<size_t>(y) * 320 + x]) ++differing;
        CHECK(differing > 24 * 320 / 2);
    } catch (const gaius::formats::FormatError& e) {
        skip(std::string("panel pictures: ") + e.what());
    }
}

// The province view, its minimap, the title plaque, the message box and the funds against DOSBox captures of the running
// original (2026-12-13, dispatch findings section 55). Each capture's state was read out of DOSBox's memory as a save
// at the moment it was taken (scripts/dosbox_memory.py), so Gaius draws the very same state.
void test_province_view_captures() {
    std::printf("test_province_view_captures (0x20BB5 province draw, 0x21F86 minimap, plaque, message box, funds)\n");
    namespace vw = gaius::viewer;
    using gaius::render::province_frame;
    // 0x20BF0: the spawn markers are drawn as water and grass, everything else as its own frame.
    CHECK(province_frame(0x00) == 0 && province_frame(0x50) == 0x50 && province_frame(0x51) == 0 && province_frame(0x58) == 0);
    CHECK(province_frame(0x59) == 0x1D && province_frame(0x60) == 0x1D && province_frame(0x61) == 0x61);
    CHECK(province_frame(0x80 | 0x29) == 0x29 && province_frame(0x80 | 0x5B) == 0x1D);
    CHECK(vw::province_minimap_water(0) && vw::province_minimap_water(0x4E) && vw::province_minimap_water(0x58));
    CHECK(!vw::province_minimap_water(0x1D) && !vw::province_minimap_water(0x4D) && !vw::province_minimap_water(0x59));
    // The plaque's names are the online help's records: one table at DS:0x1D4C.
    for (int c = 0; c < gaius::ui::kPlaqueNameCount; ++c)
        CHECK(std::string(gaius::ui::kPlaqueNames[c]) == vw::help_names()[static_cast<size_t>(c)]);

    const std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    const fs::path screens = fs::path(dir) / "gaius_test_screens";
    if (!fs::exists(screens / "dosbox_province_view.png") || !fs::exists(screens / "dosbox_province_view.SAV")) {
        skip("the province view captures (dosbox_province_*.png) not under " + screens.string());
        return;
    }
    gaius::ui::InterfaceArt art;
    gaius::render::ProvinceSprites sprites;
    gaius::ui::BarArt bar_art;
    gaius::formats::PL8Sheet icons;
    std::unique_ptr<gaius::ui::GameFont> font;
    try {
        art = gaius::ui::load_interface_art(dir);
        sprites = gaius::render::load_province_sprites(dir);
        bar_art.main = gaius::formats::vpx::decode((fs::path(dir) / "PANEL1A.VPX").string()).image;
        bar_art.build = gaius::formats::vpx::decode((fs::path(dir) / "PANEL1D.VPX").string()).image;
        icons = gaius::formats::pl8::load(gaius::formats::game_file_path(dir, "POINTERS.PL8"));
        font = std::make_unique<gaius::ui::GameFont>(gaius::ui::load_game_font(dir, sprites.palette));
    } catch (const gaius::formats::FormatError& e) {
        skip(std::string("game files: ") + e.what());
        return;
    }
    struct Shot {
        std::vector<uint8_t> rgb;
        bool ok = false;
    };
    const auto load_shot = [&](const char* name) {
        Shot s;
        int w = 0, h = 0, c = 0;
        unsigned char* p = stbi_load((screens / name).string().c_str(), &w, &h, &c, 3);
        if (p && w == 320 && h == 200) {
            s.rgb.assign(p, p + 320 * 200 * 3);
            s.ok = true;
        }
        if (p) stbi_image_free(p);
        CHECK(s.ok);
        return s;
    };
    // Pixels that differ in a rectangle.
    const auto differ = [](const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, int x0, int y0, int x1, int y1) {
        int n = 0;
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) {
                const size_t i = (static_cast<size_t>(y) * 320 + x) * 3;
                n += (a[i] != b[i] || a[i + 1] != b[i + 1] || a[i + 2] != b[i + 2]) ? 1 : 0;
            }
        return n;
    };
    const auto load_state = [&](const char* name) {
        return std::make_unique<CityState>(gaius::model::load(gaius::formats::save::load((screens / name).string())));
    };
    const CommandId ring[] = {CommandId::Road, CommandId::Forum, CommandId::Housing};

    // The view: 20 x 11 cells at the saved scroll, each the frame of its tile. Only the pointer's cell and a Cohort's
    // flag (animated) differ outside the minimap's corner.
    {
        const Shot shot = load_shot("dosbox_province_view.png");
        const auto st = load_state("dosbox_province_view.SAV");
        const int col = gaius::model::global_word(*st, 0x6CB2), row = gaius::model::global_word(*st, 0x6CB0);
        CHECK(col == 20 && row == 14);
        gaius::formats::IndexedImage img;
        gaius::render::render_province(st->empire, sprites, st->objects, img);
        std::vector<uint8_t> rgb(320 * 200 * 3, 0);
        for (int y = 0; y < 176; ++y)
            for (int x = 0; x < 320; ++x) {
                const auto c = sprites.palette.colors[img.pixels[static_cast<size_t>(row * 16 + y) * img.width + col * 16 + x]];
                const size_t i = (static_cast<size_t>(y) * 320 + x) * 3;
                rgb[i] = c.r;
                rgb[i + 1] = c.g;
                rgb[i + 2] = c.b;
            }
        vw::draw_province_minimap(rgb, 320, 200, st->empire, art, col, row);
        if (shot.ok) {
            CHECK(differ(shot.rgb, rgb, 0, 0, 44, 44) == 0);  // the minimap, its shadow and the frame
            const int rest = differ(shot.rgb, rgb, 0, 0, 320, 176) - differ(shot.rgb, rgb, 0, 0, 44, 44);
            std::printf("  province view: %d of %d pixels differ (the pointer and an animated flag)\n", rest, 320 * 176 - 44 * 44);
            CHECK(rest < 150);
        }
    }
    // The message box over the province: the panel and both lines, every pixel.
    {
        const Shot shot = load_shot("dosbox_province_message.png");
        std::vector<uint8_t> rgb(320 * 200 * 3, 0);
        vw::draw_message_box(rgb, 320, 200, art, gaius::systems::messages::text(gaius::systems::messages::Id::Unrest));
        if (shot.ok) CHECK(differ(shot.rgb, rgb, 0, 0, vw::kMessageW, vw::kMessageH) == 0);
        // The funds: five cells cleared with the panel's 8 x 8 at (268, 184), then the digits.
        gaius::ui::Toolbar bar(ring, 3, gaius::ui::metrics_for_scale(1), 320, 200, true);
        bar.set_bar_page(gaius::ui::kBarProvincePage);
        const auto st = load_state("dosbox_province_message.SAV");
        gaius::ui::render_original_bar(bar, -1, &bar_art, &icons, &sprites.palette, font.get(),
                                       gaius::model::global_word(*st, 0x6CA2), rgb, 320, 200);
        if (shot.ok) CHECK(differ(shot.rgb, rgb, 256, 176, 320, 200) == 0);
    }
    // The plaque: the 16-character record from x = 196, leading spaces and all; between the icons, "No action".
    const auto plaque = [&](const char* name, int page, int x, const char* expect) {
        const Shot shot = load_shot(name);
        gaius::ui::Toolbar bar(ring, 3, gaius::ui::metrics_for_scale(1), 320, 200, true);
        bar.set_bar_page(page);
        const int i = bar.hit_test(x, 190);
        const std::string text = i >= 0 ? bar.plaque_label(i) : std::string(gaius::ui::kPlaqueNames[0]);
        if (text.find(expect) == std::string::npos) std::printf("  %s: plaque reads \"%s\"\n", name, text.c_str());
        CHECK(text.find(expect) != std::string::npos);
        std::vector<uint8_t> rgb(320 * 200 * 3, 0);
        vw::draw_title_plaque(rgb, 320, 200, art, text);
        if (shot.ok) CHECK(differ(shot.rgb, rgb, 176, 0, 320, 32) == 0);
    };
    plaque("dosbox_province_plaque_city.png", gaius::ui::kBarProvincePage, 10, "Go to City");
    plaque("dosbox_province_plaque_highway.png", gaius::ui::kBarProvincePage, 106, "Highway");
    plaque("dosbox_province_plaque_tower.png", gaius::ui::kBarProvincePage, 178, "Great Tower");
    plaque("dosbox_province_plaque_patrol.png", gaius::ui::kBarProvincePage, 202, "Cohort Patrol");
    plaque("dosbox_province_plaque_gap.png", gaius::ui::kBarProvincePage, 236, "Cohort Attack");  // slot 9, not a gap here
    plaque("dosbox_province_plaque_fort.png", gaius::ui::kBarProvincePage, 136, "Fort");
    // The city's minimap, at the saved view (DS:0x6CB6, DS:0x6CB4).
    {
        const Shot shot = load_shot("dosbox_city_plaque_housing.png");
        const auto st = load_state("dosbox_city_plaque.SAV");
        std::vector<uint8_t> rgb(320 * 200 * 3, 0);
        vw::draw_minimap(rgb, 320, 200, st->city, art, gaius::model::global_word(*st, 0x6CB6), gaius::model::global_word(*st, 0x6CB4));
        if (shot.ok) CHECK(differ(shot.rgb, rgb, 0, 0, 27, 27) == 0);
    }
    plaque("dosbox_city_plaque_housing.png", 0, 140, "Housing");
    plaque("dosbox_city_plaque_gap.png", 0, 236, "No action");
    plaque("dosbox_city_plaque_options.png", 0, 64, "Game Options");
    // The bar's buttons answer in the icon's columns, the panel's whole height (measured in DOSBox).
    gaius::ui::Toolbar bar(ring, 3, gaius::ui::metrics_for_scale(1), 320, 200, true);
    CHECK(bar.hit_test(200, 177) == 8 && bar.hit_test(215, 199) == 8 && bar.hit_test(199, 188) == -1 &&
          bar.hit_test(216, 188) == -1);
}

// 0x279AC: the message box is a 16 x 3 stone panel at the corner, the text's lines at (16, 14) and (16, 28).
void test_viewer_message_box() {
    std::printf("test_viewer_message_box (0x279AC: panel at (0, 0), two 28-character lines 30 apart)\n");
    namespace vw = gaius::viewer;
    namespace msg = gaius::systems::messages;
    CHECK(vw::kMessageW == 256 && vw::kMessageH == 48 && vw::kMessageTextX == 16 && vw::kMessageLine1Y == 14 &&
          vw::kMessageLine2Y == 28);
    const std::string arrest = msg::text(msg::Id::ArrestOrdered);
    CHECK(vw::message_line(arrest, 0) == "Furious over lack of payment" && vw::message_line(arrest, 1) == "Rome has ordered your arrest");
    // Every message: line 1 is characters 0-27, the two between are blank, line 2 follows -- and it never needs more.
    int count = 0;
    for (int id = static_cast<int>(msg::Id::None) + 1; id <= static_cast<int>(msg::Id::NoCity); ++id) {
        const std::string t = msg::text(static_cast<msg::Id>(id));
        if (t.empty()) continue;
        ++count;
        CHECK(t.size() >= 30 && t[28] == ' ' && t[29] == ' ');
        CHECK(!vw::message_line(t, 0).empty() && !vw::message_line(t, 1).empty());
        CHECK(vw::message_line(t, 0).size() <= 28 && vw::message_line(t, 1).size() <= 28 && t.size() <= 58);
    }
    CHECK(count >= 25);
    CHECK(vw::message_line("short", 1).empty());
    // 0x278A8: the new year's banner, three characters of year and the era (a DOSBox capture reads "3 BC").
    CHECK(vw::year_banner_text(-3) == "  3 BC" && vw::year_banner_text(-13) == " 13 BC");
    CHECK(vw::year_banner_text(0) == "  0 AD" && vw::year_banner_text(624) == "624 AD");
    CHECK(vw::year_banner_text_x(99) == 240 && vw::year_banner_text_x(100) == 248 && vw::year_banner_text_x(-200) == 240);
    // 0x0D650: the online help. A name of 16 characters and two lines of 30 for each of the 44 commands; the full
    // panel with the grades' pictures for Housing, Forum and Temple only.
    {
        const auto trim = [](std::string s) {
            while (!s.empty() && s.back() == ' ') s.pop_back();
            return s.substr(std::min(s.find_first_not_of(' '), s.size()));
        };
        for (int c = 0; c < vw::kHelpCommands; ++c) {
            CHECK(std::string(vw::help_names()[static_cast<size_t>(c)]).size() == 16);
            CHECK(std::string(vw::help_records()[static_cast<size_t>(c)]).size() == 60);
            CHECK(vw::help_line(c, 0).size() == 30 && vw::help_line(c, 1).size() == 30);
            CHECK(vw::help_kind(c) == (c >= 11 && c <= 13 ? 2 : 1));
            CHECK(vw::help_pictures(c).size() == (c == 11 ? 16u : c == 12 || c == 13 ? 8u : 0u));
            // the names are the command table's
            if (c < gaius::systems::construction::kCommandCount)
                CHECK(trim(vw::help_names()[static_cast<size_t>(c)]) ==
                      gaius::systems::construction::command_name(static_cast<gaius::systems::construction::CommandId>(c)));
        }
        CHECK(vw::help_kind(-1) == 0 && vw::help_kind(44) == 0 && vw::help_line(44, 0).empty());
        CHECK(trim(vw::help_line(0, 0)) == "You currently have no action" && trim(vw::help_line(0, 1)) == "selected");
        // every picture lies on the 20 x 11 panel, and the frames are the grades in order
        for (int c : {11, 12, 13}) {
            const auto pictures = vw::help_pictures(c);
            const int first = c == 11 ? 0 : c == 12 ? 24 : 16;
            for (size_t i = 0; i < pictures.size(); ++i) {
                CHECK(pictures[i].frame == first + static_cast<int>(i));
                CHECK(pictures[i].x >= 16 && pictures[i].x < 320 && pictures[i].y >= 64 && pictures[i].y < 176);
            }
        }
    }

    const std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    gaius::ui::InterfaceArt art;
    try {
        art = gaius::ui::load_interface_art(dir);
    } catch (const gaius::formats::FormatError& e) {
        skip(std::string("interface files: ") + e.what());
        return;
    }
    std::vector<uint8_t> rgb(320 * 200 * 3, 0);
    vw::draw_message_box(rgb, 320, 200, art, arrest);
    const auto lit = [&](int x, int y) {
        const size_t i = (static_cast<size_t>(y) * 320 + x) * 3;
        return rgb[i] != 0 || rgb[i + 1] != 0 || rgb[i + 2] != 0;
    };
    int inside = 0;
    bool clean = true;
    for (int y = 0; y < 200; ++y)
        for (int x = 0; x < 320; ++x) {
            if (x < 256 && y < 48) inside += lit(x, y) ? 1 : 0;
            else clean = clean && !lit(x, y);  // nothing outside the 256 x 48 panel
        }
    CHECK(clean && inside > 256 * 48 * 9 / 10);
}

// Gaius's own mouse pointer (apps/viewer/cursor.hpp): a gold arrow, rasterised at any size.
void test_viewer_cursor() {
    std::printf("test_viewer_cursor (Gaius's gold arrow; the setting that chooses it or the original's)\n");
    namespace vw = gaius::viewer;
    const vw::CursorImage img = vw::render_cursor(32);
    CHECK(img.size == 32 && img.rgba.size() == 32u * 32u * 4u && img.hot_x == 5 && img.hot_y == 3);
    const auto at = [&](const vw::CursorImage& c, int x, int y) { return &c.rgba[(static_cast<size_t>(y) * c.size + x) * 4]; };
    CHECK(at(img, 0, 0)[3] == 0 && at(img, 31, 0)[3] == 0 && at(img, 0, 31)[3] == 0 && at(img, 31, 31)[3] == 0);  // corners clear
    CHECK(at(img, img.hot_x + 2, img.hot_y + 6)[3] == 255);  // inside the arrow, just under the tip
    // The edge is dark brown, the body gold.
    const uint8_t* edge = at(img, 5, 12);
    CHECK(edge[3] == 255 && edge[0] < 90 && edge[1] < 60 && edge[2] < 40);
    const uint8_t* body = at(img, 9, 14);
    CHECK(body[3] == 255 && body[0] > 200 && body[1] > 130 && body[2] < 140);
    int opaque = 0, shadow = 0;
    for (int y = 0; y < img.size; ++y)
        for (int x = 0; x < img.size; ++x) {
            const uint8_t a = at(img, x, y)[3];
            opaque += a == 255 ? 1 : 0;
            shadow += a > 0 && a < 255 ? 1 : 0;
        }
    CHECK(opaque > 150 && opaque < 450 && shadow > 20);  // the arrow, and its soft shadow and anti-aliased rim
    // Any size: the hot spot scales with it, the picture stays the same shape, and it is deterministic.
    const vw::CursorImage big = vw::render_cursor(64);
    CHECK(big.size == 64 && big.hot_x == 10 && big.hot_y == 6 && at(big, 12, 18)[3] == 255);
    CHECK(vw::render_cursor(32).rgba == img.rgba);
    CHECK(vw::render_cursor(1).size >= 8);

    // The setting: Gaius's pointer by default, the original's when chosen, kept in gaius.cfg.
    using gaius::ui::CursorStyle;
    gaius::ui::Settings s;
    CHECK(s.cursor == CursorStyle::Gaius);
    s.cursor = CursorStyle::Original;
    CHECK(gaius::ui::parse_settings(gaius::ui::settings_text(s)).cursor == CursorStyle::Original);
    CHECK(gaius::ui::parse_settings("cursor = 7\n").cursor == CursorStyle::Gaius);  // a bad value keeps the default
    CHECK(gaius::ui::parse_settings("window_mode = 1\n").cursor == CursorStyle::Gaius);
    // The Settings screen's Cursor row flips it either way.
    gaius::ui::Settings t;
    gaius::ui::GameOptions o = gaius::ui::default_options();
    bool messages = true;
    const std::vector<gaius::ui::Catalog> langs = {{"en", "English", {}}};
    const int action = vw::kActionSettingDown + 2 * vw::row_id(vw::SettingRow::Cursor);
    CHECK(vw::adjust_setting(action, t, o, messages, langs) && t.cursor == CursorStyle::Original);
    CHECK(vw::adjust_setting(action + 1, t, o, messages, langs) && t.cursor == CursorStyle::Gaius);
}

// 1F6F:159F: what the pointer draws while a command is chosen -- the command's preview tile (DS:0x6D12) and its rise
// (DS:0x6D10), or the dashed frame when it has none.
void test_viewer_ghost() {
    std::printf("test_viewer_ghost (the preview tiles the toolbar handlers set; the dashed frame for the rest)\n");
    namespace vw = gaius::viewer;
    using C = gaius::systems::construction::CommandId;
    struct Row {
        C command;
        int tile, rise;
    };
    const Row rows[] = {{C::Housing, 0xC8, 0},   {C::BathHouses, 0xE8, 12},  {C::Barracks, 0xEF, 4},
                        {C::Prefecture, 0xEE, 3}, {C::Temple, 0xD8, 2},       {C::Hospital, 0xED, 0},
                        {C::School, 0xEC, 0},     {C::Oracle, 0xEB, 16},      {C::HeavyIndustry, 4, 0},
                        {C::Market, 5, 0},        {C::Theater, 0xF0, 16},     {C::Coliseum, 0xF1, 16},
                        {C::Hippodrome, 0xF2, 6}};
    for (const Row& r : rows) {
        const vw::GhostSeed s = vw::ghost_seed(r.command, 0, 0);
        CHECK(s.tile == r.tile && s.rise == r.rise);
    }
    // No preview tile: Clear Area, Road, Plaza, Reservoir, Well, Fountain, Wall, Tower show the dashed frame.
    for (C c : {C::ClearArea, C::Road, C::Plaza, C::ReservoirPipe, C::Well, C::Fountain, C::Wall, C::Tower})
        CHECK(vw::ghost_seed(c, 0, 0).tile == 0);
    // The Forum's tile follows the chosen grade (0xDF + the menu's 1-8); the Workshop's the goods (0x18, 0x28 past the fourth).
    CHECK(vw::ghost_seed(C::Forum, 0, 0).tile == 0xE0 && vw::ghost_seed(C::Forum, 7, 0).tile == 0xE7 &&
          vw::ghost_seed(C::Forum, 3, 0).rise == 0);
    CHECK(vw::ghost_seed(C::Workshop, 0, 0).tile == 0x18 && vw::ghost_seed(C::Workshop, 0, 3).tile == 0x18 &&
          vw::ghost_seed(C::Workshop, 0, 4).tile == 0x28 && vw::ghost_seed(C::Workshop, 0, 7).rise == 2);

    // 1F6F:159F's own frames: the arrow in command mode; in scroll mode by the Cohort order's stage DS:0x6CA8.
    CHECK(vw::original_pointer_frame(false, 0) == 0 && vw::original_pointer_frame(false, 2) == 0);
    CHECK(vw::original_pointer_frame(true, 0) == 1 && vw::original_pointer_frame(true, 1) == 0x2E &&
          vw::original_pointer_frame(true, 2) == 0x2F && vw::original_pointer_frame(true, 3) == 0);

    // A frame is drawn with its top left at the point, index 0 clear, each pixel `zoom` times as large.
    gaius::formats::PL8Frame frame;
    frame.width = 2;
    frame.height = 2;
    frame.pixels = {1, 0, 0, 2};
    gaius::formats::Palette pal;
    pal.colors[1] = {10, 20, 30};
    pal.colors[2] = {200, 100, 50};
    std::vector<uint8_t> rgb(8 * 8 * 3, 7);
    vw::draw_ghost_frame(rgb, 8, 8, frame, pal, 3, 2, 2.0);
    const auto at = [&](int x, int y) { return std::array<int, 3>{rgb[(y * 8 + x) * 3], rgb[(y * 8 + x) * 3 + 1], rgb[(y * 8 + x) * 3 + 2]}; };
    CHECK(at(3, 2) == (std::array<int, 3>{10, 20, 30}) && at(4, 3) == (std::array<int, 3>{10, 20, 30}));  // frame pixel 1, doubled
    CHECK(at(5, 2) == (std::array<int, 3>{7, 7, 7}) && at(3, 4) == (std::array<int, 3>{7, 7, 7}));       // index 0 left alone
    CHECK(at(5, 4) == (std::array<int, 3>{200, 100, 50}) && at(6, 5) == (std::array<int, 3>{200, 100, 50}));
    CHECK(at(2, 2) == (std::array<int, 3>{7, 7, 7}) && at(7, 7) == (std::array<int, 3>{7, 7, 7}));       // outside it
    vw::draw_ghost_frame(rgb, 8, 8, frame, pal, 7, 7, 1.0);  // clipped at the edge, no overrun
    CHECK(at(7, 7) == (std::array<int, 3>{10, 20, 30}));

    const std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    try {
        const auto sprites = gaius::render::load_city_sprites(dir);
        // Every preview tile has its picture: HOUSES frame tile - 0xC8, or HOUSES2 frame tile, and the dashed frame is POINTERS 1.
        for (const Row& r : rows) {
            const vw::GhostSeed s = vw::ghost_seed(r.command, 0, 0);
            const auto& sheet = s.tile >= 0xC8 ? sprites.buildings : sprites.variants;
            const size_t index = static_cast<size_t>(s.tile >= 0xC8 ? s.tile - 0xC8 : s.tile);
            CHECK(index < sheet.frames.size() && !sheet.frames[index].pixels.empty());
        }
        for (int goods = 0; goods < 8; ++goods) {
            const size_t index = static_cast<size_t>(vw::ghost_seed(C::Workshop, 0, goods).tile);
            CHECK(index < sprites.variants.frames.size());
        }
        for (int grade = 0; grade < 8; ++grade)
            CHECK(static_cast<size_t>(vw::ghost_seed(C::Forum, grade, 0).tile - 0xC8) < sprites.buildings.frames.size());
        const auto pointers = gaius::formats::pl8::load((fs::path(dir) / "POINTERS.PL8").string());
        CHECK(pointers.frames.size() > 1 && pointers.frames[1].width == 16 && pointers.frames[1].height == 16);
    } catch (const gaius::formats::FormatError& e) {
        skip(std::string("city sprites: ") + e.what());
    }
}

// 2700:0DA7 and 0x28055: the original's opening -- three pictures and the credits' scroll.
// --control DIR (apps/viewer/control_channel.hpp): lines appended while the game runs are read as they arrive, a
// half-written line waits for its end, comments and blank lines are left out, and an ack is appended to ack.txt.
void test_viewer_control_channel() {
    std::printf("test_viewer_control_channel (the play-testing driver's channel)\n");
    namespace vw = gaius::viewer;
    const fs::path dir = fs::temp_directory_path() / "gaius_control_test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    vw::ControlChannel c;
    c.dir = dir.string();
    CHECK(c.on() && c.idle() && !c.has_next());
    c.poll();  // no file yet
    CHECK(!c.has_next());
    {
        std::ofstream f(dir / "cmd.txt", std::ios::binary);
        f << "click 10 20\r\n# a comment\n\nrun 212  # two months\nkey Ret";
    }
    c.poll();
    CHECK(c.pending.size() == 2 && c.take() == "click 10 20" && c.take() == "run 212  ");
    CHECK(!c.has_next());  // "key Ret" has no end yet
    {
        std::ofstream f(dir / "cmd.txt", std::ios::binary | std::ios::app);
        f << "urn\nack a1\n";
    }
    c.poll();
    CHECK(c.has_next() && c.take() == "key Return" && c.take() == "ack a1" && !c.has_next());
    c.poll();  // nothing new: nothing read twice
    CHECK(!c.has_next());
    c.budget = 5;
    CHECK(!c.idle());
    c.ack("a1");
    c.ack("a2");
    std::ifstream acks(dir / "ack.txt");
    std::string a, b;
    acks >> a >> b;
    CHECK(a == "a1" && b == "a2");
    acks.close();
    fs::remove_all(dir, ec);
}

void test_viewer_original_intro() {
    std::printf("test_viewer_original_intro (the credits' lines and scroll; the opening's pictures)\n");
    namespace vw = gaius::viewer;
    const auto& lines = vw::credit_lines();
    CHECK(lines.size() == 13);
    for (const auto& line : lines) CHECK(std::strlen(line.text) == 20);
    // Two lines of a block 20 apart, the blocks 100 or 120 apart (the pushes at 0x28055), the first below the screen.
    CHECK(lines[0].y == 220 && lines[1].y == 240 && lines[2].y == 340 && lines[12].y == 840);
    CHECK(std::string(lines[0].text).find("Programming") != std::string::npos &&
          std::string(lines[12].text).find("Chris Denman") != std::string::npos && lines[0].x == 4 && lines[7].x == 8);
    CHECK(vw::kCreditsFrames == 890 && lines[12].y - (vw::kCreditsFrames - 1) < -17);  // the last line has left the screen
    CHECK(vw::romfont_frame('A') == 0 && vw::romfont_frame('z') == 25 && vw::romfont_frame(' ') == 26 &&
          vw::romfont_frame('1') == 26);

    // draw_credits with a plain font: every letter 16 x 17 of colour 5, the I's 8 wide.
    gaius::formats::PL8Sheet font;
    for (int i = 0; i < 27; ++i) {
        gaius::formats::PL8Frame f;
        f.width = i == 8 ? 8 : 16;
        f.height = i == 26 ? 2 : 17;
        f.pixels.assign(static_cast<size_t>(f.width) * f.height, 5);
        font.frames.push_back(f);
    }
    gaius::formats::IndexedImage image;
    vw::draw_credits(image, font, 0);
    CHECK(image.width == 320 && image.height == 200 && std::all_of(image.pixels.begin(), image.pixels.end(), [](uint8_t p) { return p == 0; }));
    vw::draw_credits(image, font, 60);  // the first line at y = 160, x = 4 + four blanks of 16
    const auto px = [&](int x, int y) { return image.pixels[static_cast<size_t>(y) * 320 + x]; };
    CHECK(px(68, 160) == 5 && px(68, 176) == 5 && px(68, 177) == 0 && px(67, 160) == 0 && px(10, 160) == 0);
    // "PROGRAMMING": P R O G R A M M I N G -- the I (frame 8) advances by 8, so the N after it starts 8 px later.
    int covered = 0;
    for (int x = 68; x < 320; ++x) covered += px(x, 165) == 5 ? 1 : 0;
    CHECK(covered == 10 * 16 + 8);
    vw::draw_credits(image, font, 889);  // everything has scrolled off
    CHECK(std::all_of(image.pixels.begin(), image.pixels.end(), [](uint8_t p) { return p == 0; }));

    const std::string dir = test_assets_dir();
    if (dir.empty()) { skip("GAIUS_TEST_ASSETS not set"); return; }
    vw::OriginalIntroArt art;
    if (!vw::load_original_intro(dir, art)) { skip("the opening's files"); return; }
    CHECK(art.logo.width == 320 && art.presents.height == 200 && art.title.width == 320 && art.romfont.frames.size() >= 27);
    CHECK(art.golden_sector.width == 320 && art.golden_sector.height == 200);
    for (int stage = 0; stage <= 6; ++stage) CHECK(vw::original_intro_frame(art, stage).size() == 320u * 200u * 3u);
    // The pictures differ, and the credits are gold on black.
    CHECK(vw::original_intro_frame(art, 0) != vw::original_intro_frame(art, 1) &&
          vw::original_intro_frame(art, 1) != vw::original_intro_frame(art, 2) &&
          vw::original_intro_frame(art, 2) != vw::original_intro_frame(art, 3));
    // The Golden Sector logo: mostly black, "design" in blue at the bottom right (as the DOSBox film shows it).
    {
        const auto gs = vw::original_intro_frame(art, 3);
        int dark = 0, blue = 0;
        for (size_t i = 0; i < gs.size(); i += 3) {
            if (gs[i] < 16 && gs[i + 1] < 16 && gs[i + 2] < 16) ++dark;
            const size_t p = i / 3;
            if (p % 320 >= 150 && p / 320 >= 110 && gs[i + 2] > 120 && gs[i + 2] > gs[i] + 60) ++blue;
        }
        CHECK(dark > 40000 && blue > 500);
    }
    CHECK(vw::kLogoMs == 2430 && vw::kPictureGapMs == 170 && vw::kGoldenSectorMs == 230 &&
          vw::kCreditsMsPerPixel > 57.0 && vw::kCreditsMsPerPixel < 57.2);
    const auto credits = vw::original_intro_frame(art, 5);  // scroll 50: the first line is at y = 170
    int gold = 0, black = 0;
    for (size_t i = 0; i < credits.size(); i += 3) {
        if (credits[i] == 0 && credits[i + 1] == 0 && credits[i + 2] == 0) ++black;
        else if (credits[i] > credits[i + 2]) ++gold;
    }
    CHECK(black > 60000 && gold > 100);
}

// How fast the simulation's frames run: the setting, measured on the GOG release.
void test_settings_pace() {
    std::printf("test_settings_pace (the original's pace by default, the earlier fast pace as a choice)\n");
    using namespace gaius::ui;
    Settings s;
    CHECK(s.pace == GamePace::Original && kFrameMsOriginal == 66 && kFrameMsFast == 19);
    // A month is 106 steps and every frame steps at the top speed: about 7 s at the original's pace, about 2 s fast.
    CHECK(106 * kFrameMsOriginal > 6500 && 106 * kFrameMsOriginal < 7500 && 106 * kFrameMsFast > 1900 && 106 * kFrameMsFast < 2100);
    s.pace = GamePace::Fast;
    CHECK(parse_settings(settings_text(s)).pace == GamePace::Fast);
    CHECK(parse_settings("pace = 5\n").pace == GamePace::Original && parse_settings("").pace == GamePace::Original);
    namespace vw = gaius::viewer;
    Settings t;
    GameOptions o = default_options();
    bool messages = true;
    const std::vector<Catalog> langs = {{"en", "English", {}}};
    const int action = vw::kActionSettingDown + 2 * vw::row_id(vw::SettingRow::Pace);
    CHECK(vw::adjust_setting(action, t, o, messages, langs) && t.pace == GamePace::Fast);
    CHECK(vw::adjust_setting(action + 1, t, o, messages, langs) && t.pace == GamePace::Original);
}

void test_ui_toolbar_paging() {
    std::printf("test_ui_toolbar_paging (past 2x: at most half the screen, page arrows)\n");
    using namespace gaius::ui;
    using gaius::systems::construction::CommandId;
    const CommandId ring[] = {CommandId::Housing,  CommandId::Well,       CommandId::Fountain, CommandId::ReservoirPipe,
                              CommandId::Temple,   CommandId::BathHouses, CommandId::Hospital, CommandId::School,
                              CommandId::Oracle,   CommandId::Theater,    CommandId::Coliseum, CommandId::Hippodrome,
                              CommandId::Barracks, CommandId::Prefecture, CommandId::Market,   CommandId::HeavyIndustry};
    CHECK(!Toolbar(ring, 16, metrics_for_scale(1), 320, 200).paged());
    const Toolbar two(ring, 16, metrics_for_scale(2), 320, 200);
    CHECK(!two.paged() && two.rows() == 2);
    for (int scale = 3; scale <= 4; ++scale) {
        Toolbar bar(ring, 16, metrics_for_scale(scale), 320, 200);
        CHECK(bar.paged() && bar.rows() == 1 && bar.panel().h <= 100);
        CHECK(bar.pages() >= 2 && bar.page() == 0);
        const Rect prev = bar.previous_arrow(), next = bar.next_arrow();
        CHECK(prev.w > 0 && next.w > 0 && bar.hit_test(prev.x + 1, prev.y + 1) == kPreviousPage &&
              bar.hit_test(next.x + 1, next.y + 1) == kNextPage);
        // Every tool is on exactly one page, and turning past the last wraps.
        std::vector<int> seen(16, 0);
        for (int page = 0; page < bar.pages(); ++page) {
            for (int i = 0; i < 16; ++i)
                if (bar.button(i).w > 0) ++seen[static_cast<size_t>(i)];
            bar.turn_page(1);
        }
        CHECK(std::all_of(seen.begin(), seen.end(), [](int v) { return v == 1; }) && bar.page() == 0);
        bar.turn_page(-1);
        CHECK(bar.page() == bar.pages() - 1);
        bar.show_tool(0);
        CHECK(bar.page() == 0 && bar.button(0).w == metrics_for_scale(scale).button_px());
    }
    CHECK(metrics_for_scale(4).glyph_scale == 2 && metrics_for_scale(9).scale == 4 && metrics_for_scale(0).scale == 1);
}

void test_ui_hit_test_matches_drawn_buttons() {
    std::printf("test_ui_hit_test_matches_drawn_buttons\n");
    using namespace gaius::ui;
    using gaius::systems::construction::CommandId;

    const CommandId ring[] = {CommandId::Housing,  CommandId::Well,       CommandId::Fountain, CommandId::ReservoirPipe,
                              CommandId::Temple,   CommandId::BathHouses, CommandId::Hospital, CommandId::School,
                              CommandId::Oracle,   CommandId::Theater,    CommandId::Coliseum, CommandId::Hippodrome,
                              CommandId::Barracks, CommandId::Prefecture, CommandId::Market,   CommandId::HeavyIndustry};
    const int n = 16;

    // THE invariant: for every button, at every breakpoint, hit-testing
    // its drawn rectangle returns that button -- centre and all four
    // corners. If rendering and hit-testing ever computed geometry
    // separately, this is what would catch it.
    for (auto bp : {Breakpoint::Desktop, Breakpoint::Handheld, Breakpoint::Phone, Breakpoint::Tv}) {
        Toolbar bar(ring, n, metrics_for(bp), 320, 200);
        for (int i = 0; i < n; ++i) {
            bar.show_tool(i);
            Rect b = bar.button(i);
            CHECK(bar.hit_test(b.x + b.w / 2, b.y + b.h / 2) == i);
            CHECK(bar.hit_test(b.x, b.y) == i);
            CHECK(bar.hit_test(b.x + b.w - 1, b.y) == i);
            CHECK(bar.hit_test(b.x, b.y + b.h - 1) == i);
            CHECK(bar.hit_test(b.x + b.w - 1, b.y + b.h - 1) == i);
            // Just outside the drawn rect must not hit this button.
            CHECK(bar.hit_test(b.x - 1, b.y) != i);
            CHECK(bar.hit_test(b.x, b.y - 1) != i);
            CHECK(bar.hit_test(b.x + b.w, b.y) != i);
            CHECK(bar.hit_test(b.x, b.y + b.h) != i);
            // Every button is a real touch target of at least the
            // original icon size.
            CHECK(b.w >= kOriginalIconPx && b.h >= kOriginalIconPx);
        }
        // Above the panel is map, not toolbar -- this is what stops a
        // toolbar click from also placing a building.
        Rect p = bar.panel();
        CHECK(bar.hit_test(160, p.y - 1) == -1);
        CHECK(!bar.contains(160, p.y - 1));
        CHECK(bar.contains(160, p.y));
        CHECK(bar.contains(0, 199));
    }
}

void test_ui_font_rendering() {
    std::printf("test_ui_font_rendering\n");
    using namespace gaius::ui;

    CHECK(text_width("", 1) == 0);
    CHECK(text_width("A", 1) == kGlyphW);
    CHECK(text_width("AB", 1) == kGlyphW + kGlyphAdvance);
    // Text scales with the same factor as icons.
    CHECK(text_width("HOUSING", 2) == 2 * text_width("HOUSING", 1));

    const int w = 64, h = 16;
    std::vector<uint8_t> buf(static_cast<size_t>(w) * h * 3, 0);
    draw_text(buf, w, h, 1, 1, "AB", 1, RGB{255, 255, 255});
    size_t lit = 0;
    for (size_t i = 0; i < buf.size(); i += 3)
        if (buf[i] != 0) ++lit;
    CHECK(lit > 0);  // something was actually drawn

    // Lowercase is upcased rather than dropped.
    std::vector<uint8_t> lower(static_cast<size_t>(w) * h * 3, 0);
    draw_text(lower, w, h, 1, 1, "ab", 1, RGB{255, 255, 255});
    CHECK(lower == buf);

    // The punctuation that translations lean on (l'armee, (GOG), Oui !) is drawn, not left blank.
    for (const char* mark : {"'", "(", ")", "!", "?"}) {
        std::vector<uint8_t> shown(static_cast<size_t>(w) * h * 3, 0);
        draw_text(shown, w, h, 1, 1, mark, 1, RGB{255, 255, 255});
        CHECK(shown != std::vector<uint8_t>(static_cast<size_t>(w) * h * 3, 0));
    }

    // Clipping: drawing far off every edge must not write out of bounds
    // or crash. (Buffer contents are checked for no growth/corruption.)
    std::vector<uint8_t> edge(static_cast<size_t>(w) * h * 3, 7);
    draw_text(edge, w, h, -100, -100, "CLIP", 1, RGB{1, 2, 3});
    draw_text(edge, w, h, 1000, 1000, "CLIP", 1, RGB{1, 2, 3});
    draw_text(edge, w, h, -2, -2, "CLIP", 3, RGB{1, 2, 3});
    CHECK(edge.size() == static_cast<size_t>(w) * h * 3);
    // A too-small buffer is refused rather than overrun.
    std::vector<uint8_t> tiny(10, 0);
    draw_text(tiny, w, h, 0, 0, "X", 1, RGB{255, 255, 255});
    CHECK(tiny.size() == 10);
}

// render's selected_label: it replaces the selected tool's name, and only that.
void test_ui_toolbar_variant_label() {
    std::printf("test_ui_toolbar_variant_label (the selected tool's label override)\n");
    using namespace gaius::ui;
    constexpr CommandId tools[] = {CommandId::Forum, CommandId::Workshop};
    const Toolbar bar(tools, 2, metrics_for(Breakpoint::Desktop), 320, 200);
    auto color = [](uint8_t) { return gaius::formats::RGB{10, 20, 30}; };
    auto draw = [&](int hovered, const char* label) {
        std::vector<uint8_t> rgb(320 * 200 * 3, 0);
        render(bar, 0, hovered, color, rgb, 320, 200, nullptr, nullptr, nullptr, label);
        return rgb;
    };
    CHECK(draw(-1, nullptr) != draw(-1, "Forum grade 3, 140 Dn"));
    CHECK(draw(-1, "Forum") == draw(-1, nullptr));  // same text, same pixels
    CHECK(draw(1, nullptr) == draw(1, "Forum grade 3, 140 Dn"));  // hovering another tool shows its name
}

void test_ui_toolbar_render() {
    std::printf("test_ui_toolbar_render\n");
    using namespace gaius::ui;
    using gaius::systems::construction::CommandId;

    const CommandId tools[] = {CommandId::Housing, CommandId::Hippodrome, CommandId::HeavyIndustry};
    Toolbar bar(tools, 3, metrics_for(Breakpoint::Desktop), 320, 200);

    const int w = 320, h = 200;
    std::vector<uint8_t> frame(static_cast<size_t>(w) * h * 3, 0x11);
    render(bar, 0, -1, gaius::viewer::heat_color, frame, w, h);

    Rect p = bar.panel();
    // The row directly above the panel is untouched map...
    for (int x = 0; x < w; ++x) {
        size_t i = (static_cast<size_t>(p.y - 1) * w + x) * 3;
        CHECK(frame[i] == 0x11);
    }
    // ...and the panel itself was painted over.
    size_t any_changed = 0;
    for (int y = p.y; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            size_t i = (static_cast<size_t>(y) * w + x) * 3;
            if (frame[i] != 0x11) ++any_changed;
        }
    CHECK(any_changed > 0);

    // A too-small buffer is refused rather than overrun.
    std::vector<uint8_t> tiny(10, 0);
    render(bar, 0, -1, gaius::viewer::heat_color, tiny, w, h);
    CHECK(tiny.size() == 10);
}

}  // namespace

// apps/viewer/guidance.hpp: the reasons a command is refused, the links and cuts on the province map, the unrest.
static void test_guidance() {
    namespace viewer = gaius::viewer;
    namespace construction = gaius::systems::construction;
    namespace province = gaius::systems::province;
    using gaius::model::set_global_word;
    using construction::CommandId;
    using viewer::ProvinceEvent;
    std::printf("[guidance]\n");
    auto st = std::make_unique<gaius::model::CityState>(gaius::model::blank_state());
    for (auto& row : st->city.tile) row.fill(0x1D);
    auto& city = st->city;
    const auto says = [](const char* got, const char* want) { return want ? got && std::string(got) == want : got == nullptr; };
    city.tile[10][10] = 0xAA;
    city.tile[10][20] = 0x01;
    city.tile[10][30] = 0xF4;
    city.tile[10][32] = 0xC8;
    city.tile[10][40] = 0x44;
    CHECK(says(viewer::city_refusal(city, CommandId::Housing, 0, 10, 10), "Clear the rubble first"));
    CHECK(says(viewer::city_refusal(city, CommandId::Housing, 0, 20, 10), "Water is in the way"));
    CHECK(says(viewer::city_refusal(city, CommandId::Housing, 0, 30, 10), "Something is in the way"));
    CHECK(says(viewer::city_refusal(city, CommandId::Housing, 0, 32, 10), nullptr));  // painting over the plots
    CHECK(says(viewer::city_refusal(city, CommandId::Well, 0, 32, 10), "Something is in the way"));
    // The preview's marks: exactly the cells of the footprint that stop it, off the map included.
    {
        using Cells = std::vector<std::pair<int, int>>;
        const auto blocked = [&](CommandId tool, int grade, int x, int y) {
            return viewer::blocked_cells(city, tool, grade, x, y);
        };
        CHECK(blocked(CommandId::Market, 0, 50, 50).empty());
        CHECK(blocked(CommandId::Market, 0, 29, 9) == (Cells{{30, 10}}));
        CHECK(blocked(CommandId::Workshop, 0, 30, 10) == (Cells{{30, 10}, {32, 10}}));
        CHECK(blocked(CommandId::Forum, 0, 9, 9) == (Cells{{10, 10}}));
        CHECK(blocked(CommandId::Market, 0, gaius::model::kCityW - 1, 50) ==
              (Cells{{gaius::model::kCityW, 50}, {gaius::model::kCityW, 51}}));
        CHECK(blocked(CommandId::Housing, 0, 32, 10).empty());
        CHECK(blocked(CommandId::Well, 0, 32, 10) == (Cells{{32, 10}}));
        CHECK(blocked(CommandId::Road, 0, 30, 10).empty() && blocked(CommandId::ClearArea, 0, 30, 10).empty());
        // It marks nothing exactly where the engine's own gate lets the building through.
        for (int x = 0; x < 45; ++x)
            CHECK(blocked(CommandId::Market, 0, x, 9).empty() == construction::can_place(city, CommandId::Market, x, 9));
    }
    // The footprint counts, and a Forum's grows with its grade.
    CHECK(viewer::command_footprint(CommandId::Forum, 0) == std::make_pair(2, 2) &&
          viewer::command_footprint(CommandId::Forum, 7) == std::make_pair(4, 4));
    CHECK(says(viewer::city_refusal(city, CommandId::Forum, 7, 7, 7), "Clear the rubble first"));
    CHECK(says(viewer::city_refusal(city, CommandId::Forum, 0, 99, 50), "Too close to the edge of the map"));
    CHECK(says(viewer::city_refusal(city, CommandId::Tower, 0, 50, 50), "A Tower goes on a straight wall"));
    CHECK(says(viewer::city_refusal(city, CommandId::Plaza, 0, 50, 50), "A Plaza goes on a road"));
    CHECK(says(viewer::city_refusal(city, CommandId::ReservoirPipe, 0, 40, 10), nullptr));  // pipe over pipe
    CHECK(says(viewer::city_refusal(city, CommandId::ClearArea, 0, 50, 50), nullptr));

    // The province: the junction in the west, the city in the east, rough ground between them.
    st->empire.cells.fill(0x1D);
    auto at = [&](int x, int y) -> uint8_t& { return st->empire.cells[static_cast<size_t>(y * 40 + x)]; };
    at(0, 10) = 0x78;
    at(10, 10) = province::kCityTile;
    at(5, 6) = 0x61;
    at(20, 20) = 0x01;
    set_global_word(*st, 0x6C90, 0);
    set_global_word(*st, 0x6C8E, 10);
    CHECK(says(viewer::province_refusal(*st, viewer::kProvinceHighway, 5, 6), "That is a town, not your city"));
    CHECK(says(viewer::province_refusal(*st, viewer::kProvinceRoad, 5, 6), nullptr));       // a road starts there
    CHECK(says(viewer::province_refusal(*st, viewer::kProvinceHighway, 0, 10), nullptr));   // and the Highway here
    CHECK(says(viewer::province_refusal(*st, viewer::kProvinceHighway, 20, 20), "Water is in the way"));
    CHECK(says(viewer::province_refusal(*st, viewer::kProvinceFort, 10, 10), "Something is in the way"));
    CHECK(says(viewer::province_refusal(*st, viewer::kProvinceClear, 5, 6), "That cannot be cleared"));
    at(30, 30) = 0x6F;  // a corner of the Highway, and a road's
    at(31, 30) = 0x6D;
    at(32, 30) = 0x38;
    CHECK(says(viewer::province_refusal(*st, viewer::kProvinceRoad, 30, 30), "Cross the Highway on a straight piece"));
    CHECK(says(viewer::province_refusal(*st, viewer::kProvinceHighway, 32, 30), "Cross a road on a straight piece"));
    CHECK(says(viewer::province_refusal(*st, viewer::kProvinceHighway, 31, 30), nullptr));  // its own piece
    CHECK(says(viewer::province_refusal(*st, viewer::kProvinceFort, 31, 30), "Something is in the way"));  // a click
    // The two towns whose tiles lie among the Highway's are still towns.
    for (const uint8_t town : {uint8_t{0x79}, uint8_t{0x7A}}) {
        at(33, 30) = town;
        CHECK(says(viewer::province_refusal(*st, viewer::kProvinceHighway, 33, 30), "That is a town, not your city"));
    }
    at(33, 30) = 0x1D;
    at(30, 30) = at(31, 30) = at(32, 30) = 0x1D;
    CHECK(viewer::highway_cost_left(*st) == 9 * 50);
    for (int y = 0; y < 40; ++y) at(4, y) = 0x2D;  // a band of rough ground, 100 Dn a cell, then worse
    CHECK(viewer::highway_cost_left(*st) == 8 * 50 + 100);
    for (int y = 0; y < 40; ++y) at(4, y) = 0x25;
    CHECK(viewer::highway_cost_left(*st) == 8 * 50 + 200);
    for (int y = 0; y < 40; ++y) at(4, y) = 0x01;  // a river right across
    CHECK(viewer::highway_cost_left(*st) == -1);
    for (int y = 0; y < 40; ++y) at(4, y) = 0x1D;
    CHECK(viewer::province_marks(*st, true, false, true).size() == 2 && viewer::province_marks(*st, false, true, true).size() == 2);

    // The Highway's junction on the screen (640 x 640 map, 320 x 176 view, 27 pixels of goal lines): left where it
    // shows clear; centred when it is off the screen, under the minimap or behind the lines.
    const auto junction = [](int cx, int cy, int jx, int jy) {
        const viewer::ProvinceView v = viewer::junction_view({cx, cy}, jx, jy, 16, 320, 176, 27, 640);
        return std::make_pair(v.x, v.y);
    };
    CHECK(junction(0, 0, 3, 5) == std::make_pair(0, 0));
    CHECK(junction(0, 0, 0, 3) == std::make_pair(0, 0));  // under the minimap, at the map's corner: it cannot move
    CHECK(junction(0, 208, 0, 14) == std::make_pair(0, 158));  // under the minimap: down the screen
    CHECK(junction(0, 0, 0, 8) == std::make_pair(0, 0));     // just above the goal lines
    CHECK(junction(0, 0, 0, 9) == std::make_pair(0, 78));    // behind them
    CHECK(junction(160, 0, 0, 20) == std::make_pair(0, 254));
    CHECK(junction(0, 0, 39, 39) == std::make_pair(320, 464));  // as far as the map goes
    CHECK(viewer::under_province_minimap(41, 41) && !viewer::under_province_minimap(42, 0) &&
          !viewer::under_province_minimap(0, 42));

    viewer::ProvinceWatch watch;
    CHECK(watch.look(*st, true) == ProvinceEvent::None);  // the first look says nothing
    construction::DragState drag;
    for (int x = 1; x < 9; ++x) {
        CHECK(province::place_highway(*st, drag, x, 10) == province::Built::Charged);
        CHECK(watch.look(*st, true) == ProvinceEvent::None);
    }
    CHECK(viewer::highway_cost_left(*st) == 50);
    CHECK(province::place_highway(*st, drag, 9, 10) == province::Built::Charged);
    CHECK(watch.look(*st, true) == ProvinceEvent::HighwayLinked);
    for (int y = 7; y <= 10; ++y) province::place_province_road(*st, drag, 5, y);
    CHECK(watch.look(*st, true) == ProvinceEvent::TownLinked);
    at(3, 10) |= province::kOccupied;  // someone standing on a piece is no change
    CHECK(watch.look(*st, false) == ProvinceEvent::None);
    // An army beside the piece that goes: it cut the Highway, there.
    auto& army = st->objects[3];
    army.raw[0x07] = province::kArmyType;
    army.raw[0x06] = 1;
    army.raw[0x02] = 8 * 16;
    army.raw[0x04] = static_cast<uint8_t>(11 * 16);
    CHECK(army.active() != 0 && army.type() == province::kArmyType);
    const uint8_t piece = at(8, 10);
    at(8, 10) = 0x1D;
    CHECK(watch.look(*st, false) == ProvinceEvent::HighwayCut && watch.x == 8 && watch.y == 10);
    at(8, 10) = piece;
    CHECK(watch.look(*st, true) == ProvinceEvent::HighwayLinked);
    army.raw[0x06] = 0;  // no army: worn away
    at(8, 10) = 0x1D;
    CHECK(watch.look(*st, false) == ProvinceEvent::HighwayBroken);
    at(5, 6) = 0x79;
    CHECK(watch.look(*st, false) == ProvinceEvent::None);
    at(5, 6) = 0x61;  // an unlinked town shrinks by itself
    CHECK(watch.look(*st, false) == ProvinceEvent::None);
    at(5, 6) = 0x79;
    watch.look(*st, false);
    army.raw[0x06] = 1;
    army.raw[0x02] = 5 * 16;
    army.raw[0x04] = 5 * 16;
    at(5, 6) = 0x61;
    CHECK(watch.look(*st, false) == ProvinceEvent::TownLooted && watch.x == 5 && watch.y == 6);
    watch.reset();
    CHECK(watch.look(*st, false) == ProvinceEvent::None);
    // A marching army is heard of once: its later damage only gives a newer place to click to.
    for (int x = 25; x < 29; ++x) at(x, 25) = 0x36;
    watch.look(*st, true);
    army.raw[0x02] = static_cast<uint8_t>(25 * 16 % 256);
    army.raw[0x03] = static_cast<uint8_t>(25 * 16 / 256);
    army.raw[0x04] = static_cast<uint8_t>(25 * 16 % 256);
    army.raw[0x05] = static_cast<uint8_t>(25 * 16 / 256);
    CHECK(army.screen_x() == 25 * 16 && army.screen_y() == 25 * 16);
    at(25, 25) = 0x1D;
    CHECK(watch.look(*st, false) == ProvinceEvent::RoadCut && watch.x == 25);
    at(26, 25) = 0x1D;
    CHECK(watch.look(*st, false) == ProvinceEvent::RoadCutAgain && watch.x == 26 && watch.y == 25);
    {
        auto& second = st->objects[4];  // another army: its own line
        second = army;
        army.raw[0x06] = 0;
        at(25, 25) = 0x36;
        at(27, 25) = 0x1D;
        second.raw[0x02] = static_cast<uint8_t>(27 * 16 % 256);
        second.raw[0x03] = static_cast<uint8_t>(27 * 16 / 256);
        CHECK(watch.look(*st, false) == ProvinceEvent::RoadCut && watch.x == 27);
        second.raw[0x06] = 0;  // gone: the slot's next army is heard of again
        watch.look(*st, false);
        second.raw[0x06] = 1;
        at(28, 25) = 0x1D;
        CHECK(watch.look(*st, false) == ProvinceEvent::RoadCut);
        second.raw[0x06] = 0;
    }
    for (int x = 25; x < 29; ++x) at(x, 25) = 0x1D;
    army.raw[0x03] = army.raw[0x05] = 0;
    // The price of a cell, as the build routine charges it and the pointer shows it: the ground's shift, none for a
    // Fort, nothing for an order.
    at(30, 5) = 0x1D;
    at(31, 5) = 0x2D;
    at(32, 5) = 0x25;
    CHECK(viewer::province_price(*st, viewer::kProvinceHighway, 30, 5) == 50 &&
          viewer::province_price(*st, viewer::kProvinceHighway, 31, 5) == 100 &&
          viewer::province_price(*st, viewer::kProvinceHighway, 32, 5) == 200);
    CHECK(viewer::province_price(*st, viewer::kProvinceFort, 32, 5) == 500);
    CHECK(viewer::province_price(*st, 31, 30, 5) == 0 && viewer::province_price(*st, viewer::kProvinceRoad, -1, 5) == 0 &&
          viewer::province_price(*st, viewer::kProvinceRoad, 40, 5) == 0);
    at(31, 5) = at(32, 5) = 0x1D;

    const auto risk = [&](int tax, int levy) {
        set_global_word(*st, 0x6C04, tax);
        set_global_word(*st, 0x6C06, levy);
        return viewer::unrest_risk(*st);
    };
    CHECK(!risk(5, 10) && !risk(6, 19) && risk(5, 22) && risk(7, 10) && !risk(7, 9));
    for (int e = 1; e <= static_cast<int>(ProvinceEvent::RoadWorn); ++e) {
        const std::string text = viewer::province_event_text(static_cast<ProvinceEvent>(e));
        CHECK(!text.empty());
        for (const char* language : {"en", "de", "fr"}) {
            if (std::string(language) != "en")
                gaius::ui::set_catalog(gaius::ui::parse_catalog(language, gaius::ui::embedded_language_file(std::string(language) + ".txt")));
            CHECK(std::string(gaius::ui::tr(text.c_str())).size() <= 38);
            gaius::ui::set_catalog(gaius::ui::Catalog{"en", "English", {}});
        }
    }

    // A rating the city's size holds back: Prosperity 2 per 100 population units, Culture 2 per 50. At rank 1 each must
    // reach 12: Prosperity needs 500 units (2000 people), Culture 250 (1000 people).
    namespace admin = gaius::systems::administration;
    CHECK(viewer::people_for_rating(12, 2) == 2000 && viewer::people_for_rating(12, 1) == 1000 &&
          viewer::people_for_rating(0, 2) == 0 && viewer::people_for_rating(1, 2) == 0);
    for (int r : {2, 11, 12, 13, 40}) {  // the people it names are exactly enough
        const int units = viewer::people_for_rating(r, 2) / 4;
        CHECK(admin::population_cap(100, 2, units) >= r);
        if (units > 0) CHECK(admin::population_cap(100, 2, units - 1) < r);
    }
    set_global_word(*st, admin::kRank, 1);
    set_global_word(*st, 0x6C10, 300);  // 1200 people: Prosperity can reach 8, Culture 14
    set_global_word(*st, admin::kProsperity, 8);
    set_global_word(*st, admin::kCulture, 9);
    viewer::RatingCap cap = viewer::rating_cap(*st);
    CHECK(cap.prosperity && !cap.culture && cap.people == 2000);
    CHECK(std::string(viewer::rating_cap_text(cap)) == "Prosperity needs more people -");
    set_global_word(*st, admin::kProsperity, 6);  // below what the size allows: something else holds it
    cap = viewer::rating_cap(*st);
    CHECK(!cap.prosperity && viewer::rating_cap_text(cap) == nullptr);
    set_global_word(*st, 0x6C10, 100);  // 400 people: Culture can reach 6, Prosperity 4
    set_global_word(*st, admin::kProsperity, 4);
    set_global_word(*st, admin::kCulture, 6);
    cap = viewer::rating_cap(*st);
    CHECK(cap.prosperity && cap.culture && cap.people == 2000);
    set_global_word(*st, 0x6C10, 600);  // 2400 people: neither is held
    set_global_word(*st, admin::kProsperity, 14);
    CHECK(viewer::rating_cap_text(viewer::rating_cap(*st)) == nullptr);

    // The type the menu chose, shown by the pointer, and the second workshop of one goods.
    CHECK(viewer::chosen_type_label(CommandId::Workshop, 0, 6) == "Workshop - Wheat");
    CHECK(viewer::chosen_type_label(CommandId::Forum, 0, 6) == "Forum - Aventine");
    CHECK(viewer::chosen_type_label(CommandId::Forum, 7, 0) == "Forum - Romanum");
    CHECK(viewer::chosen_type_label(CommandId::Housing, 0, 0).empty());
    {
        auto shop = std::make_unique<gaius::model::CityState>(gaius::model::blank_state());
        for (auto& row : shop->city.tile) row.fill(0x1D);
        CHECK(viewer::shared_goods_count(*shop, 6) == 0);
        CHECK(construction::place_workshop(*shop, 6, 10, 10) && viewer::shared_goods_count(*shop, 6) == 0);
        CHECK(construction::place_workshop(*shop, 2, 20, 10) && viewer::shared_goods_count(*shop, 6) == 0);
        CHECK(construction::place_workshop(*shop, 6, 30, 10) && viewer::shared_goods_count(*shop, 6) == 2);
        CHECK(viewer::shared_goods_count(*shop, 2) == 0 && viewer::shared_goods_count(*shop, -1) == 0 &&
              viewer::shared_goods_count(*shop, 8) == 0);
    }
    CHECK(viewer::shared_goods_line(2, 12, viewer::shared_goods_words()) == "Pottery x12 - workshops earn less");
    for (const char* language : {"en", "de", "fr"}) {  // the longest line fits (Pottery, two digits)
        if (std::string(language) != "en")
            gaius::ui::set_catalog(gaius::ui::parse_catalog(language, gaius::ui::embedded_language_file(std::string(language) + ".txt")));
        CHECK(viewer::shared_goods_line(2, 30, gaius::ui::tr(viewer::shared_goods_words())).size() <= 38);
        gaius::ui::set_catalog(gaius::ui::Catalog{"en", "English", {}});
    }
    // A barbarian walking through the city (2026-12-22: one took 57 house cells and a Forum unnoticed): said once a
    // raid, at the first building that falls beside it, and what to do when there is no Barracks.
    {
        const auto raided = std::make_unique<gaius::model::CityState>(*st);
        for (auto& a : raided->objects) a = gaius::model::Actor{};
        for (auto& row : raided->city.tile) row.fill(0x1D);
        set_global_word(*raided, 0x6C9C, 0);
        for (int x = 10; x < 14; ++x) raided->city.tile[20][x] = 0xC9;
        raided->city.tile[60][60] = 0xC9;
        viewer::WreckWatch wrecks;
        CHECK(wrecks.look(*raided) == nullptr);
        raided->city.tile[60][60] = 0xA7;  // rubble with no one there: the month's account tells that
        CHECK(wrecks.look(*raided) == nullptr);
        auto& walker = raided->objects[1].raw;
        walker[0x02] = static_cast<uint8_t>(9 * 16);
        walker[0x04] = static_cast<uint8_t>((20 * 16) & 0xFF);
        walker[0x05] = static_cast<uint8_t>((20 * 16) >> 8);
        walker[0x06] = 1;
        walker[0x07] = 5;
        walker[0x31] = gaius::systems::actors::kInvade;
        raided->city.tile[20][10] = 0xAA;
        const char* words = wrecks.look(*raided);
        CHECK(words && std::string(words) == "Barbarians! Build a Barracks (click)" && wrecks.x == 10 && wrecks.y == 20);
        raided->city.tile[20][11] = 0xAA;
        CHECK(wrecks.look(*raided) == nullptr);  // once a raid
        walker[0x06] = 0;
        CHECK(wrecks.look(*raided) == nullptr);
        walker[0x06] = 1;
        set_global_word(*raided, 0x6C9C, 1);
        raided->city.tile[20][12] = 0xA7;
        words = wrecks.look(*raided);
        CHECK(words && std::string(words) == "Barbarians wreck the city (click)");
        walker[0x06] = 0;
        wrecks.look(*raided);
        walker[0x06] = 1;
        walker[0x31] = gaius::systems::actors::kRiot;
        walker[0x02] = static_cast<uint8_t>(12 * 16);
        raided->city.tile[20][13] = 0xA7;
        words = wrecks.look(*raided);
        CHECK(words && std::string(words) == "Rioters wreck the city (click)");
        for (const bool riot : {false, true})
            for (const bool barracks : {false, true})
                for (const char* language : {"en", "de", "fr"}) {
                    if (std::string(language) != "en")
                        gaius::ui::set_catalog(gaius::ui::parse_catalog(
                            language, gaius::ui::embedded_language_file(std::string(language) + ".txt")));
                    CHECK(std::string(gaius::ui::tr(viewer::wreck_text(riot, barracks))).size() <= 38);
                    gaius::ui::set_catalog(gaius::ui::Catalog{"en", "English", {}});
                }
    }

    // What the month took away: the tally names the main cause and its last place; every line fits in every language.
    using Loss = gaius::systems::month::SimState::Loss;
    viewer::LossTally tally;
    tally.add(Loss::Fire, 1, 2);
    tally.add(Loss::Abandoned, 3, 4);
    tally.add(Loss::Abandoned, 5, 6);
    CHECK(tally.total() == 3 && tally.main_cause() == 0 && tally.x[0] == 5 && tally.y[0] == 6);
    tally.clear();
    CHECK(tally.total() == 0);
    for (int cause = 0; cause < 4; ++cause)
        for (bool one : {true, false})
            for (const char* language : {"en", "de", "fr"}) {
                if (std::string(language) != "en")
                    gaius::ui::set_catalog(gaius::ui::parse_catalog(language, gaius::ui::embedded_language_file(std::string(language) + ".txt")));
                CHECK(std::string("12 ") .append(gaius::ui::tr(viewer::loss_text(cause, one))).size() <= 38);
                gaius::ui::set_catalog(gaius::ui::Catalog{"en", "English", {}});
            }
    // The number is the main cause's own, and a Forum goes first.
    tally.add(Loss::Abandoned, 3, 4);
    CHECK(viewer::loss_line(tally) == "1 tent folded - poor land (click)");
    tally.add(Loss::Fire, 1, 2);
    CHECK(viewer::loss_line(tally) == "1 tent folded, 1 more (click)");
    for (int i = 0; i < 4; ++i) tally.add(Loss::Abandoned, 5, 6);
    CHECK(viewer::loss_line(tally) == "5 tents folded, 1 more (click)" && tally.place() == std::make_pair(5, 6));
    tally.add(Loss::Neglect, 8, 9, 0xE3);
    CHECK(tally.forum && viewer::loss_line(tally) == "A Forum was lost (click)" && tally.place() == std::make_pair(8, 9));
    for (int cause = 0; cause < 4; ++cause)
        for (const char* language : {"en", "de", "fr"}) {  // two-digit numbers, mixed
            if (std::string(language) != "en")
                gaius::ui::set_catalog(gaius::ui::parse_catalog(language, gaius::ui::embedded_language_file(std::string(language) + ".txt")));
            viewer::LossTally mixed;
            mixed.count[cause] = 99;
            mixed.count[(cause + 1) % 4] = 99;
            CHECK(viewer::loss_line(mixed).size() <= 38);
            mixed.count[(cause + 1) % 4] = 0;
            CHECK(viewer::loss_line(mixed).size() <= 38);
            mixed.forum = true;
            CHECK(viewer::loss_line(mixed).size() <= 38);
            CHECK(std::string(gaius::ui::tr(viewer::poor_land_text())).size() <= 38);
            gaius::ui::set_catalog(gaius::ui::Catalog{"en", "English", {}});
        }
    // Goods already made are said by the pointer, before the next is built.
    CHECK(viewer::made_suffix(0, "made").empty() && viewer::made_suffix(1, "made") == " (1 made)");
    {
        auto made = std::make_unique<gaius::model::CityState>(gaius::model::blank_state());
        for (auto& row : made->city.tile) row.fill(0x1D);
        CHECK(viewer::workshops_made(*made, 6) == 0);
        CHECK(construction::place_workshop(*made, 6, 10, 10) && viewer::workshops_made(*made, 6) == 1 &&
              viewer::workshops_made(*made, 2) == 0 && viewer::workshops_made(*made, 8) == 0);
    }
    // Which refused cells a drag leaves as a gap.
    CHECK(viewer::leaves_gap(CommandId::Road, 0x1D) && viewer::leaves_gap(CommandId::Road, 0xC8) &&
          viewer::leaves_gap(CommandId::Road, 0x01) && !viewer::leaves_gap(CommandId::Road, 0x36));
    CHECK(viewer::leaves_gap(CommandId::Wall, 0xF4) && !viewer::leaves_gap(CommandId::Wall, 0x92));
    CHECK(viewer::leaves_gap(CommandId::Plaza, 0x36) && !viewer::leaves_gap(CommandId::Plaza, 0x1D));
    CHECK(!viewer::leaves_gap(CommandId::Housing, 0x01));
    // A tent on land worth less than nothing folds, and the month says so through the hook.
    {
        gaius::model::CityMap tents{};
        for (auto& row : tents.tile) row.fill(0x1D);
        tents.tile[4][7] = 0xC8;
        tents.land_value[4][7] = 0xFF;  // -1, a signed byte
        std::vector<std::pair<int, int>> abandoned;
        gaius::systems::housing::DevelopmentContext ctx;
        ctx.abandoned = &abandoned;
        gaius::systems::housing::develop_row(tents, 4, ctx);
        CHECK(tents.tile[4][7] == 0x1D && abandoned.size() == 1 && abandoned[0] == std::make_pair(7, 4));
    }
}

int main() {
    std::printf("=== Gaius Phase 0 format tests ===\n\n");

    test_save_block_table_contiguous();
    test_save_view_render_synthetic();
    test_model_city_state_round_trip();
    test_service_bit_table_fixtures();
    test_service_reset_tick();
    test_service_apply_land_value();
    test_service_apply_unrest();
    test_service_apply_flags();
    test_service_evolve_unrest();
    test_service_derive_network_flags();
    test_service_building_handlers();
    test_service_dispatch_tile();
    test_housing_unrest_collapses();
    test_housing_development();
    test_housing_population();
    test_construction_command_table_fixtures();
    test_construction_command_table_corpus();
    test_construction_placement_specs();
    test_construction_place();
    test_construction_to_simulation_pipeline();
    test_ui_metrics_scale_together();
    test_ui_toolbar_funds_label();
    test_ui_toolbar_layout();
    test_ui_hit_test_matches_drawn_buttons();
    test_ui_toolbar_paging();
    test_ui_original_bar();
    test_viewer_overlays();
    test_ui_province_bar();
    test_viewer_message_box();
    test_province_view_captures();
    test_viewer_cursor();
    test_viewer_ghost();
    test_viewer_control_channel();
    test_viewer_original_intro();
    test_settings_pace();
    test_ui_font_rendering();
    test_ui_toolbar_render();
    test_ui_toolbar_variant_label();
    test_ui_game_font_table();
    test_ui_command_icons_match_screenshot();
    test_ui_game_font_matches_screenshot();
    test_p32_expand_math();
    test_pal256_expand_math();
    test_pl8_synthetic();
    test_format_errors_are_thrown_not_swallowed();
    test_empire2_corpus_roundtrip();
    test_vpx_golden_image();
    test_pal256_corpus();
    test_pl1_synthetic();
    test_minifont_corpus();
    test_pl8_corpus_sanity();
    test_pl8_matches_real_screenshots();
    test_construction_drag_rules();
    test_construction_pipes();
    test_construction_pipes_real_saves();
    test_construction_tower();
    test_construction_towers_real_saves();
    test_construction_forum_and_workshop();
    test_service_fountain_supply();
    test_service_events();
    test_construction_road_rebuild_real_saves();
    test_month_random_sequence();
    test_month_calendar_and_draws();
    test_month_growth_draws();
    test_month_event_roll();
    test_month_yearly_history();
    test_month_state_from_saves();
    test_month_consecutive_saves();
    test_actors_spawn_and_release();
    test_actors_walk_road();
    test_actors_walk_around_obstacle();
    test_actors_forum_spawner();
    test_actors_workshop();
    test_barracks_built_sends_patrol();
    test_actors_soldier_removes_rioter();
    test_actors_rioter_demolishes();
    test_actors_real_saves();
    test_month_economy_matches_saves();
    test_economy_costs();
    test_economy_taxes();
    test_economy_settle();
    test_economy_year_end_matches_saves();
    test_military_recruitment();
    test_military_year_matches_saves();
    test_battle_rounds();
    test_battle_screen();
    test_battle_race_matches_saves();
    test_cohort2_handover();
    test_version();
    test_platform_paths();
    test_platform_game_detection();
    test_game_file_lookup();
    test_game_folder_note();
    test_ui_settings_file();
    test_ui_strings();
    test_settings_page_rows();
    test_touch_scale_and_slots();
    test_touch_hud();
    test_pad_glyphs();
    test_safety_net_settings();
    test_save_slots();
    test_gtl_library();
    test_ail_driver_registers();
    test_ail_sequencer();
    test_game_audio_rules();
    test_simulation_sounds();
    test_province_movement();
    test_province_armies();
    test_province_towns();
    test_province_commands();
    test_province_construction();
    test_plebs_duties();
    test_tribune_assist();
    test_tutorial();
    test_guidance();
    test_plebs_match_saves();
    test_economy_province_costs();
    test_administration_ratings();
    test_administration_promotion();
    test_administration_matches_saves();
    test_campaign_terrain();
    test_campaign_terrain_matches_saves();
    test_campaign_start_province();
    test_forum_controls();
    test_forum_figures();
    test_messages_and_speed();
    test_save_write_round_trip();
    test_vas_animations();
    test_voc_sounds();
    test_xmi_matches_mdi();
    test_screen_data();
    test_empire_map_screen();
    test_maps_screen();
    test_name_entry();
    test_forum_screens_art();
    test_governor_dialogs();
    test_buttons();
    test_options_screen();
    test_start_screen();
    test_campaign_new_game();
    test_ui_panel_pages();
    test_province_render_corpus();
    test_province_matches_saves();
    test_month_year_accounts();
    test_render_building_metrics();
    test_render_walkers();
    test_render_building_animation();
    test_render_city_matches_screenshots();
    test_save_corpus_real();
    test_save_corpus_globals();
    test_save_corpus_simulation();
    test_save_corpus_population();
    test_exepack_golden_decode();

    std::printf("\n=== %d checks run, %d failed, %d test(s) skipped ===\n", g_ran, g_failures, g_skipped);
    return g_failures == 0 ? 0 : 1;
}
