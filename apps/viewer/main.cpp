// SPDX-License-Identifier: GPL-3.0-or-later
// Gaius -- gaius_viewer, the game.
//
// It began as Phase 1's "look at your data" tool (GAIUS_ROADMAP.md) and proved the resolution-independence and
// input-abstraction architecture (GAIUS_MASTERPLAN.md section 5a) with a real SDL2 window; it is now the whole game
// (Phases 5-9, and Phase 11's fidelity work). Given a Caesar folder it opens the start screen; given a CAESARxx.SAV
// or an EMPIRE2.0xx scenario it opens that. Which of the last two is decided by the file's exact size, not its
// extension -- the same "sniff structure, don't trust extensions" lesson as docs/CAESAR_GOG_BUILD_FINDINGS.md's
// MINIFONT.PL1 finding. With no argument it finds the game folder (platform/game_detect.cpp) or shows a setup screen.
//
// Controls (Settings > Keys rebinds them; platform/input.hpp has the gamepad and touch forms):
//   middle-mouse drag / single-finger touch drag / left gamepad stick  -> pan
//   arrow keys / the mouse resting at the window's edge                -> scroll the map (the original's scroll speed)
//   the original's keys (0x2EA47): F1 Empire map, F2 province, F3 city, F Forum, G Maps, R ratings, S Tribune,
//     1 2 3 the bar's pages, T pause; H is the help of the command in hand
//   scroll wheel / gamepad triggers                                    -> zoom
//   right button / Enter / two-finger tap / gamepad B                  -> the original's right button: toggles scroll
//     mode (a command chosen, the map builds) and command mode (the toolbar answers); leaves the Maps panel, the save
//     page and the funds warning; during a drag-built command it cancels the drag and refunds it
//   F5 / F9                                                            -> quick save / quick load (QUICKSAV.SAV)
//   H                                                                  -> the original's online help of the command
//                                                                         in hand (city and province maps)
//   F8                                                                 -> cycle the developer data layers
//   Tab / gamepad X (left shoulder: previous)                          -> cycle build tool
//   V / gamepad right shoulder / tap the selected button               -> next Forum grade or Workshop goods
//   Space / gamepad Y                                                  -> pause / resume time
//   left-click / tap / gamepad A                                       -> choose, or place the current tool at the cell
//   M / gamepad Back / the City, Province, Forum buttons               -> switch screen
//   on the province: the command bar, then click the map               -> build, place a fort, or order a Cohort
//                                                                         (click the Cohort, then a point or an army)
//   F11                                                                -> cycle window mode
//   Escape / gamepad Start / Android's Back                            -> Settings (closing the window quits)
//
// Build mode places through systems::construction, which carries the real seed tiles, footprints and drag
// auto-tiling recovered from the executable; a mouse left-drag lays roads and walls cell by cell. Time runs through
// systems::month at the original's pace (Settings > Game pace; a month takes about 7 s, or 2 s on "Fast"), walkers,
// fire and all, and the city view animates on the engine's frame counters. See systems/construction.hpp.
//
// Safety nets (apps/viewer/save_slots.hpp): the game saves itself at each year's end, or every few years, and when a
// promotion is offered, into AUTOSAV1-3.SAV in turn (Settings > Game > Autosave); F5 / F9 write and read QUICKSAV.SAV;
// time stops while the window or tab is not in front (Settings > Game > Pause when away). The Load page's Autosaves
// button reaches the quick and automatic saves; the eight slots are only ever written by the player.
//
// The tutorial (apps/viewer/tutorial.hpp) guides a new career's first rank: a page for each step, its goal on a line
// above the control bar (a click opens the page again), a gold frame on the button to press, and a last page as the
// second province begins. The start screen's Tutorial button (T there) and Settings > Game switch it.
//
// The start screen is the original's (0x27DDF, ui/start_screen.hpp) when the game's files are there, Gaius's
// "A new career" page when they are not. Gaius adds a Tutorial and a Settings button in the black band above the
// original's panel, and keys: Up / Down the funding (up is more money), Left / Right the skill level, Enter OK,
// N the name, L load, T the tutorial, Escape Settings. A gamepad moves the pointer and presses with A.
//
// Usage:
//   gaius_viewer --version
//   gaius_viewer [<game folder> | <EMPIRE2.0xx | CAESARxx.SAV>]
//   gaius_viewer <path> --screenshot out.png --frames N   (headless smoke test)
//   gaius_viewer <CAESARxx.SAV> --assets <game dir>       (draw the city with the game's sprites; by default
//                                                          they're looked for beside the save and one folder up)
//   gaius_viewer <CAESARxx.SAV> --months N [--paused]     (run N months before the first frame; start paused)
//   gaius_viewer <CAESARxx.SAV> --test-build T X Y        (headless: place tool T at cell X,Y)
//   --no-intro  --cursor original|gaius  --mute  --ui-scale N  --speed N  --save-dir DIR  (see the README; the
//   other --test-* and --screen options are headless hooks for the tests and for screenshots)
//   gaius_viewer --capture-dir DIR [--capture-every SECONDS]   (while playing: the picture as a PNG every few seconds)

#include <SDL.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <stdexcept>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "apps/viewer/cursor.hpp"
#include "gaius_version.hpp"
#include "apps/viewer/original_intro_run.hpp"
#include "apps/viewer/save_slots.hpp"
#include "apps/viewer/test_script.hpp"
#include "apps/viewer/touch_names.hpp"
#include "apps/viewer/save_view.hpp"
#include "audio/game_audio.hpp"
#include "apps/viewer/screens.hpp"
#include "apps/viewer/settings_page.hpp"
#include "apps/viewer/setup_screen.hpp"
#include "apps/viewer/tribune_assist.hpp"
#include "apps/viewer/guidance.hpp"
#include "apps/viewer/tutorial.hpp"
#include "formats/common/game_files.hpp"
#include "formats/pal256/pal256.hpp"
#include "formats/pl8/pl8.hpp"
#include "formats/p32/p32.hpp"
#include "formats/screen_data/screen_data.hpp"
#include "formats/vpx/vpx.hpp"
#include "render/city_render.hpp"
#include "render/empire_map.hpp"
#include "render/province_render.hpp"
#include "systems/campaign.hpp"
#include "systems/month.hpp"
#include "systems/province.hpp"
#include "systems/sounds.hpp"
#include "ui/panel.hpp"
#include "ui/battle_screen.hpp"
#include "ui/buttons.hpp"
#include "ui/font.hpp"
#include "ui/forum_screens.hpp"
#include "ui/interface.hpp"
#include "ui/maps_screen.hpp"
#include "ui/name_entry.hpp"
#include "ui/options_screen.hpp"
#include "ui/start_screen.hpp"
#include "ui/game_font.hpp"
#include "formats/empire2/empire2.hpp"
#include "formats/save/save.hpp"
#include "model/city_state.hpp"
#include "apps/viewer/intro.hpp"
#include "apps/viewer/overlays.hpp"
#include "apps/viewer/window_icon.hpp"
#include "platform/console.hpp"
#include "platform/game_import.hpp"
#include "platform/input.hpp"
#include "platform/paths.hpp"
#include "platform/web.hpp"
#include "platform/window.hpp"
#include "stb_image_write.h"
#include "systems/construction.hpp"
#include "systems/economy.hpp"
#include "ui/metrics.hpp"
#include "ui/settings.hpp"
#include "ui/embedded_lang.hpp"
#include "ui/strings.hpp"
#include "ui/toolbar.hpp"
#include "ui/touch_hud.hpp"

using namespace gaius;
using gaius::formats::empire2::EmpireMap;
using gaius::formats::empire2::kMapH;
using gaius::formats::empire2::kMapW;
namespace fs = std::filesystem;

namespace {

constexpr int kLogicalW = 320;  // matches the original Caesar screen resolution -- a deliberate nod, not a constraint
constexpr int kLogicalH = 200;
constexpr int kCellPx = 16;  // world pixels per EMPIRE2 map cell at zoom == 1
constexpr int kWorldW = kMapW * kCellPx;
constexpr int kWorldH = kMapH * kCellPx;

// World pixels per city-grid cell at zoom == 1 for the data-layer heatmaps.
// With the game's sprites available the city uses its real 16 px cells
// (render::kCellPx) for every layer, so camera and clicks share one scale.
constexpr int kCityCellPx = 6;
// The saved scroll of the province view, in whole cells (save words; tools/save_words.hpp).
constexpr uint16_t kProvinceViewColumn = 0x6CB2;
constexpr uint16_t kProvinceViewRow = 0x6CB0;
constexpr uint16_t kCityViewColumn = 0x6CB6;
constexpr uint16_t kCityViewRow = 0x6CB4;

// Build-mode tool ring: the placeable construction commands, in toolbar
// order. The drag-built ones (Road/Wall/Tower/Plaza/Clear Area) place one cell per
// click, which is what the engine's handler does for each cell of a drag.
// Forum and Workshop place the grade / goods chosen with CycleVariant (V,
// gamepad right shoulder, or tapping the selected button again).
constexpr systems::construction::CommandId kBuildTools[] = {
    systems::construction::CommandId::Road,      systems::construction::CommandId::Wall,
    systems::construction::CommandId::Tower,     systems::construction::CommandId::Plaza,     systems::construction::CommandId::ClearArea,
    systems::construction::CommandId::Forum,     systems::construction::CommandId::Workshop,
    systems::construction::CommandId::Housing,   systems::construction::CommandId::Well,
    systems::construction::CommandId::Fountain,  systems::construction::CommandId::ReservoirPipe,
    systems::construction::CommandId::Temple,    systems::construction::CommandId::BathHouses,
    systems::construction::CommandId::Hospital,  systems::construction::CommandId::School,
    systems::construction::CommandId::Oracle,    systems::construction::CommandId::Theater,
    systems::construction::CommandId::Coliseum,  systems::construction::CommandId::Hippodrome,
    systems::construction::CommandId::Barracks,  systems::construction::CommandId::Prefecture,
    systems::construction::CommandId::Market,    systems::construction::CommandId::HeavyIndustry,
};
constexpr int kBuildToolCount = sizeof(kBuildTools) / sizeof(kBuildTools[0]);

// Same classification as tools/empire_view.cpp -- kept in sync deliberately;
// this is exactly the kind of small duplication that should collapse into
// a shared formats::empire2 rendering helper once a second consumer shows
// up for real (not yet worth abstracting for one).
formats::RGB classify_color(uint8_t v) {
    if (v == 0x00) return {20, 20, 20};
    if (v == 0x41) return {255, 255, 0};
    if (v == 0x4A) return {255, 0, 0};
    if (v == 0x4B) return {255, 128, 128};
    if (v == 0x61) return {255, 165, 0};
    if (v >= 0x4E && v <= 0x50) return {40, 90, 220};
    if (v >= 0x1D && v <= 0x35) return {90, 160, 60};
    if (v >= 0x51 && v <= 0x60) return {140, 120, 90};
    if (v == 0x4C || v == 0x79 || v == 0x7A || v == 0x78) return {200, 100, 200};
    return {100, 100, 100};
}

// Generalized over world size so the same pan/zoom/input-handling code
// drives either the EMPIRE2 world or the (differently-sized) city-save
// world -- the two view modes differ only in what they sample and draw,
// never in how the camera behaves.
struct Camera {
    double world_w, world_h;
    double x, y;  // top-left world pixel visible at viewport (0,0)
    double zoom = 1.0;

    // Height of the map area actually VISIBLE to the player, in logical
    // pixels. This is less than kLogicalH whenever the toolbar panel
    // occludes the bottom of the frame. Clamping against the full buffer
    // height instead would leave the world's last panel_h/zoom pixels
    // permanently behind the panel -- reachable by neither eye nor click,
    // which for a 100x100 city at desktop scale hides its bottom ~5 rows.
    double visible_h = kLogicalH;

    explicit Camera(double ww, double wh)
        : world_w(ww), world_h(wh), x(ww / 2.0 - kLogicalW / 2.0), y(wh / 2.0 - kLogicalH / 2.0) {}

    void clamp() {
        zoom = std::clamp(zoom, 0.5, 8.0);
        double view_w = kLogicalW / zoom, view_h = visible_h / zoom;
        x = std::clamp(x, 0.0, std::max(0.0, world_w - view_w));
        y = std::clamp(y, 0.0, std::max(0.0, world_h - view_h));
    }
};

void render_empire_frame(const EmpireMap& map, const Camera& cam, std::vector<uint8_t>& rgb_out) {
    rgb_out.resize(static_cast<size_t>(kLogicalW) * kLogicalH * 3);
    for (int vy = 0; vy < kLogicalH; ++vy) {
        for (int vx = 0; vx < kLogicalW; ++vx) {
            double wx = cam.x + vx / cam.zoom;
            double wy = cam.y + vy / cam.zoom;
            int cell_x = static_cast<int>(wx) / kCellPx;
            int cell_y = static_cast<int>(wy) / kCellPx;
            formats::RGB c{0, 0, 0};
            if (cell_x >= 0 && cell_x < kMapW && cell_y >= 0 && cell_y < kMapH) {
                c = classify_color(map.at(cell_y, cell_x));
            }
            size_t idx = (static_cast<size_t>(vy) * kLogicalW + vx) * 3;
            rgb_out[idx + 0] = c.r;
            rgb_out[idx + 1] = c.g;
            rgb_out[idx + 2] = c.b;
        }
    }
}

// Samples a rendered city image (render::render_city, 16 px per cell)
// through the camera and converts it with the city palette.
void render_sprite_view(const formats::IndexedImage& img, const formats::Palette& pal, const Camera& cam,
                        std::vector<uint8_t>& rgb_out) {
    rgb_out.resize(static_cast<size_t>(kLogicalW) * kLogicalH * 3);
    for (int vy = 0; vy < kLogicalH; ++vy) {
        for (int vx = 0; vx < kLogicalW; ++vx) {
            const int ix = static_cast<int>(cam.x + vx / cam.zoom);
            const int iy = static_cast<int>(cam.y + vy / cam.zoom);
            formats::RGB c{0, 0, 0};
            if (ix >= 0 && ix < img.width && iy >= 0 && iy < img.height) {
                c = pal.colors[img.pixels[static_cast<size_t>(iy) * img.width + ix]];
            }
            size_t idx = (static_cast<size_t>(vy) * kLogicalW + vx) * 3;
            rgb_out[idx + 0] = c.r;
            rgb_out[idx + 1] = c.g;
            rgb_out[idx + 2] = c.b;
        }
    }
}

// A line of feedback in its box (the toast, the chosen type by the pointer): dark with a gold edge.
int line_box_width(const std::string& line, const ui::GameFont* font) {
    return (font ? ui::game_text_width(line.c_str(), 1, *font) : ui::text_width(line.c_str(), 1)) + 10;
}
void draw_boxed_line(std::vector<uint8_t>& rgb, const ui::Rect& box, const std::string& line, const ui::GameFont* font) {
    for (int y = box.y; y < box.y + box.h; ++y)
        for (int x = box.x; x < box.x + box.w; ++x) {
            if (x < 0 || y < 0 || x >= kLogicalW || y >= kLogicalH) continue;
            const bool edge = y == box.y || x == box.x || y == box.y + box.h - 1 || x == box.x + box.w - 1;
            const size_t i = (static_cast<size_t>(y) * kLogicalW + x) * 3;
            rgb[i] = edge ? 212 : 38;
            rgb[i + 1] = edge ? 165 : 10;
            rgb[i + 2] = edge ? 55 : 10;
        }
    if (font)
        ui::draw_game_text(rgb, kLogicalW, kLogicalH, box.x + 5, box.y + 2, line.c_str(), 1, *font);
    else
        ui::draw_text(rgb, kLogicalW, kLogicalH, box.x + 5, box.y + 2, line.c_str(), 1, formats::RGB{242, 210, 122});
}

}  // namespace

namespace {

// Gaius pointer as a system cursor (apps/viewer/cursor.hpp): 32 pixels, or larger on a display that scales, so it
// stays the size of the system own. Null when the platform has no cursors (a phone).
SDL_Cursor* make_gaius_cursor() {
    float dpi = 96.0f;
    if (SDL_GetDisplayDPI(0, &dpi, nullptr, nullptr) != 0 || dpi < 96.0f) dpi = 96.0f;
    const int size = std::clamp(static_cast<int>(std::lround(32.0 * dpi / 96.0)), 32, 64);
    viewer::CursorImage img = viewer::render_cursor(size);
    SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormatFrom(img.rgba.data(), img.size, img.size, 32, img.size * 4,
                                                              SDL_PIXELFORMAT_RGBA32);
    if (!surface) return nullptr;
    SDL_Cursor* cursor = SDL_CreateColorCursor(surface, img.hot_x, img.hot_y);  // copies the pixels
    SDL_FreeSurface(surface);
    return cursor;
}

// --cursor-sheet: the pointer at the sizes it is used, on the two grounds it is seen on, for a look at it headless.
void write_cursor_sheet(const char* path) {
    constexpr int W = 440, H = 300;
    std::vector<uint8_t> rgb(static_cast<size_t>(W) * H * 3);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const bool grass = x < W / 2;
            const bool speck = ((x * 7 + y * 13) % 11) == 0;
            const uint8_t c[3] = {static_cast<uint8_t>(grass ? (speck ? 70 : 92) : 128), static_cast<uint8_t>(grass ? (speck ? 82 : 100) : 128),
                                  static_cast<uint8_t>(grass ? 24 : 128)};
            for (int k = 0; k < 3; ++k) rgb[(static_cast<size_t>(y) * W + x) * 3 + k] = c[k];
        }
    const auto put = [&](const viewer::CursorImage& img, int ox, int oy, int zoom) {
        for (int y = 0; y < img.size * zoom; ++y)
            for (int x = 0; x < img.size * zoom; ++x) {
                const uint8_t* p = &img.rgba[(static_cast<size_t>(y / zoom) * img.size + x / zoom) * 4];
                const int X = ox + x, Y = oy + y;
                if (X < 0 || Y < 0 || X >= W || Y >= H || p[3] == 0) continue;
                uint8_t* d = &rgb[(static_cast<size_t>(Y) * W + X) * 3];
                for (int k = 0; k < 3; ++k) d[k] = static_cast<uint8_t>((p[k] * p[3] + d[k] * (255 - p[3])) / 255);
            }
    };
    for (int half = 0; half < 2; ++half) {
        const int x0 = half * (W / 2);
        put(viewer::render_cursor(32), x0 + 20, 10, 5);
        put(viewer::render_cursor(32), x0 + 20, 190, 1);
        put(viewer::render_cursor(48), x0 + 70, 190, 1);
        put(viewer::render_cursor(64), x0 + 140, 190, 1);
        put(viewer::render_cursor(16), x0 + 20, 250, 1);
    }
    stbi_write_png(path, W, H, 3, rgb.data(), W * 3);
}

// The languages lang/languages.txt lists: English first, then the files built into the program (ui/embedded_lang.hpp),
// each replaced by the file of the same name in a lang/ folder beside the executable when there is one, which is how a
// translator tries a language without rebuilding.
std::vector<ui::Catalog> load_languages() {
    std::vector<ui::Catalog> out{ui::Catalog{"en", "English", {}}};
    std::string base;
#if !defined(__ANDROID__)
    if (char* b = SDL_GetBasePath()) {
        base = b;
        SDL_free(b);
    }
#endif
    const auto read = [&](const std::string& name) {
        std::string text;
        if (SDL_RWops* rw = SDL_RWFromFile((base + "lang/" + name).c_str(), "rb")) {
            char buf[4096];
            size_t n = 0;
            while ((n = SDL_RWread(rw, buf, 1, sizeof buf)) > 0) text.append(buf, n);
            SDL_RWclose(rw);
        }
        return text.empty() ? ui::embedded_language_file(name) : text;
    };
    std::string index = read("languages.txt");
    size_t at = 0;
    while (at < index.size()) {
        size_t end = index.find('\n', at);
        if (end == std::string::npos) end = index.size();
        std::string code = index.substr(at, end - at);
        at = end + 1;
        while (!code.empty() && (code.back() == '\r' || code.back() == ' ')) code.pop_back();
        if (code.empty() || code[0] == '#' || code == "en") continue;
        const std::string text = read(code + ".txt");
        if (!text.empty()) out.push_back(ui::parse_catalog(code, text));
    }
    return out;
}

}  // namespace

int main(int argc, char** argv) {
    // On Windows the viewer has no console of its own; started from a terminal it borrows that one for its log lines.
    platform::attach_parent_console();
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--version") == 0) {
            std::printf("Gaius %s\n", gaius::kVersion);
            return 0;
        }
    }
    // A phone or tablet shows the game's 320 x 200 screen in landscape.
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    // Gaius's settings (ui/settings.hpp), before anything else: they may name
    // the game's folder.
    ui::Settings settings;
    std::string settings_path;
    bool settings_existed = false;
    try {
        settings_path = (fs::path(platform::paths().settings) / "gaius.cfg").string();
        settings_existed = ui::load_settings(settings_path, settings);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "note: no settings folder: %s\n", e.what());
    }
    // The Steam Deck (Steam sets SteamDeck=1): fullscreen on a first start.
    const char* deck = std::getenv("SteamDeck");
    const bool steam_deck = deck && std::strcmp(deck, "1") == 0;
    if (steam_deck && !settings_existed) settings.window_mode = ui::WindowModeSetting::Fullscreen;
#if defined(__ANDROID__)
    settings.window_mode = ui::WindowModeSetting::Fullscreen;
#endif
    // --language CODE (de, fr): the language for this run, whatever the settings say (headless captures).
    for (int i = 1; i + 1 < argc; ++i)
        if (std::strcmp(argv[i], "--language") == 0) settings.language = argv[i + 1];
    const std::vector<ui::Catalog> languages = load_languages();
    for (const ui::Catalog& c : languages)
        if (c.code == settings.language) ui::set_catalog(c);
    viewer::apply_bindings(settings);

    std::string in_path = argc >= 2 ? argv[1] : std::string();
    std::string setup_shot_path;  // --setup-screenshot out.png: one frame of the setup screen, headless
    for (int i = 1; i + 1 < argc; ++i)
        if (std::strcmp(argv[i], "--setup-screenshot") == 0) setup_shot_path = argv[i + 1];
    // A folder named on the command line that Gaius cannot play from: the usable one inside it (GOG's top folder holds
    // a US folder), else the setup screen, which says why.
    std::string setup_note;
    if (!in_path.empty() && fs::is_directory(in_path) && !platform::looks_like_game_folder(in_path)) {
        const std::vector<std::string> inside = platform::game_folders_under(in_path, 3);
        if (!inside.empty()) {
            in_path = inside.front();
        } else {
            setup_note = viewer::game_folder_note(platform::inspect_game_folder(in_path));
            in_path.clear();
        }
    }
    if (in_path.empty() || in_path.rfind("--", 0) == 0) {
        // No folder or file given: a career from the game's files, wherever
        // they are, or the setup screen that explains where they go.
        in_path = setup_note.empty() ? viewer::find_game_folder(settings) : std::string();
        viewer::remember_game_folder(settings, settings_path, in_path);
        if (in_path.empty()) {
            if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
                std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
                return 3;
            }
            if (SDL_Cursor* cursor = make_gaius_cursor()) SDL_SetCursor(cursor);
            try {
                in_path = viewer::run_setup_screen(settings, settings_path, kLogicalW, kLogicalH, setup_note,
                                                   setup_shot_path);
            } catch (const std::exception& e) {
                std::fprintf(stderr, "fatal: %s\n", e.what());
            }
            if (in_path.empty()) {
                SDL_Quit();
                return 0;
            }
        }
    }
    // A folder named on the command line is remembered too, so a plain start finds it next time.
    if (fs::is_directory(in_path) && platform::looks_like_game_folder(in_path))
        viewer::remember_game_folder(settings, settings_path, in_path);
    bool no_intro = false;  // --no-intro: straight to the start screen
    std::string intro_shot_path;  // --intro-screenshot out.png: the opening's frame, headless
    std::string cursor_sheet_path;  // --cursor-sheet out.png: Gaius pointer, headless
    std::string orig_intro_shot_path;  // --original-intro-screenshot STAGE out.png: a picture of the original's opening
    int orig_intro_stage = 0;
    std::string screenshot_path;
    int screenshot_frames = 0;
    double test_pan_x = 0, test_pan_y = 0, test_zoom = 1.0;
    int test_layer = -1;
    struct TestBuild { int tool, x, y; };
    std::vector<TestBuild> test_builds;  // repeatable: --test-build may appear many times
    struct TestClick { int x, y; };
    std::vector<TestClick> test_clicks;  // logical-space clicks, for headless UI tests
    int test_hover_x = -1, test_hover_y = -1;  // --test-hover X Y: the pointer, in logical coordinates
    int test_notice_kind = 0, test_notice_topic = 0, test_notice_alt = 0;  // --test-notice KIND TOPIC [ALT]
    int ui_scale_override = -1;          // -1 = use the size heuristic
    std::string assets_dir;
    int run_months = 0;
    bool start_paused = false;
    bool mute = false;  // --mute: no audio device (headless runs are always mute)
    std::string start_screen;       // --screen city|province|forum
    int start_forum_tab = 0;        // --forum-tab 0..6, or 8 for the statue
    bool cheats = false;            // --cheats: the statue opens (the original's key gate, 0x0DF9B)
    std::vector<int> test_actions;  // --test-action N: a page action applied before the first frame
    bool test_battle = false;       // --test-battle: the first Cohort meets a new army
    bool test_promotion = false;    // --test-promotion: a promotion is offered now
    std::string save_dir_option;    // --save-dir: where the save slots live (default: the per-user data folder)
    std::string cohort_command;     // --cohort-command: runs Cohort 2 for a battle (findings section 44)
    int start_speed = -1;           // --speed 0-100: DS:0x5292 (default: the options' CAESAR.INF)
    int test_message = -1;          // --test-message N: post systems::messages::Id N before the first frame
    int test_arrival = 0;           // --test-arrival N: stage N of a province's arrival on the first frame (1 the map, 2 the welcome)
    int test_help = -1;             // --test-help N: the online help of command N on the first frame (headless captures)
    bool test_year_banner = false;  // --test-year-banner: the new year's banner on the first frame (headless captures)
    int test_tutorial = -1;         // --test-tutorial N: the tutorial at step N with its page open (headless captures)
    bool test_tutorial_goal = false;  // --test-tutorial-goal N: at step N with the page read, the goal line on the map
    // --capture-dir DIR [--capture-every SECONDS]: while playing, the game's 320 x 200 picture as a PNG in DIR every few
    // seconds (5 unless said), named by the time of day; a picture the same as the last one is not written again.
    // scripts/record_session.py gathers them beside the saves of a play session.
    std::string capture_dir;
    double capture_every = 5.0;
    // --test-script FILE: input played into the running game as SDL events, for play-testing without a person
    // (viewer::read_test_script); the events go through the same SDL queue and translate_event as a player's.
    std::string test_script_path;
    std::string control_dir;  // --control DIR: steps read from DIR/cmd.txt while the game runs (test_script.hpp)
    int window_w = 960, window_h = 600;
    bool force_touch = false;  // --touch: behave as on a touch screen (headless captures, and trying it with a mouse)
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--test-script") == 0 && i + 1 < argc) test_script_path = argv[++i];
        if (std::strcmp(argv[i], "--control") == 0 && i + 1 < argc) control_dir = argv[++i];
        if (std::strcmp(argv[i], "--touch") == 0) force_touch = true;
        // --window WxH: the window's starting size (a phone's screen, with --touch).
        if (std::strcmp(argv[i], "--window") == 0 && i + 1 < argc) std::sscanf(argv[++i], "%dx%d", &window_w, &window_h);
        if (std::strcmp(argv[i], "--capture-dir") == 0 && i + 1 < argc) capture_dir = argv[++i];
        if (std::strcmp(argv[i], "--capture-every") == 0 && i + 1 < argc) capture_every = std::atof(argv[++i]);
        if ((std::strcmp(argv[i], "--test-tutorial") == 0 || std::strcmp(argv[i], "--test-tutorial-goal") == 0) &&
            i + 1 < argc) {
            test_tutorial_goal = std::strcmp(argv[i], "--test-tutorial-goal") == 0;
            test_tutorial = std::atoi(argv[++i]);
        }
        if (std::strcmp(argv[i], "--assets") == 0 && i + 1 < argc) assets_dir = argv[++i];
        if (std::strcmp(argv[i], "--months") == 0 && i + 1 < argc) run_months = std::atoi(argv[++i]);
        if (std::strcmp(argv[i], "--paused") == 0) start_paused = true;
        if (std::strcmp(argv[i], "--mute") == 0) mute = true;
        if (std::strcmp(argv[i], "--no-intro") == 0) no_intro = true;
        if (std::strcmp(argv[i], "--intro-screenshot") == 0 && i + 1 < argc) intro_shot_path = argv[++i];
        if (std::strcmp(argv[i], "--cursor-sheet") == 0 && i + 1 < argc) cursor_sheet_path = argv[++i];
        if (std::strcmp(argv[i], "--original-intro-screenshot") == 0 && i + 2 < argc) {
            orig_intro_stage = std::atoi(argv[++i]);
            orig_intro_shot_path = argv[++i];
        }
        // --cursor original|gaius: the pointer for this run, whatever the settings say (headless captures).
        if (std::strcmp(argv[i], "--cursor") == 0 && i + 1 < argc)
            settings.cursor = std::strcmp(argv[++i], "original") == 0 ? ui::CursorStyle::Original : ui::CursorStyle::Gaius;
        if (std::strcmp(argv[i], "--screen") == 0 && i + 1 < argc) start_screen = argv[++i];
        if (std::strcmp(argv[i], "--forum-tab") == 0 && i + 1 < argc) start_forum_tab = std::atoi(argv[++i]);
        if (std::strcmp(argv[i], "--test-action") == 0 && i + 1 < argc) test_actions.push_back(std::atoi(argv[++i]));
        if (std::strcmp(argv[i], "--test-battle") == 0) test_battle = true;
        if (std::strcmp(argv[i], "--cheats") == 0) cheats = true;
        if (std::strcmp(argv[i], "--test-promotion") == 0) test_promotion = true;
        if (std::strcmp(argv[i], "--save-dir") == 0 && i + 1 < argc) save_dir_option = argv[++i];
        if (std::strcmp(argv[i], "--cohort-command") == 0 && i + 1 < argc) cohort_command = argv[++i];
        if (std::strcmp(argv[i], "--speed") == 0 && i + 1 < argc) start_speed = std::atoi(argv[++i]);
        if (std::strcmp(argv[i], "--test-message") == 0 && i + 1 < argc) test_message = std::atoi(argv[++i]);
        if (std::strcmp(argv[i], "--test-year-banner") == 0) test_year_banner = true;
        if (std::strcmp(argv[i], "--test-help") == 0 && i + 1 < argc) test_help = std::atoi(argv[++i]);
        if (std::strcmp(argv[i], "--test-arrival") == 0 && i + 1 < argc) test_arrival = std::atoi(argv[++i]);
        if (std::strcmp(argv[i], "--screenshot") == 0 && i + 1 < argc) screenshot_path = argv[++i];
        if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc) screenshot_frames = std::atoi(argv[++i]);
        // Headless verification hooks -- there's no real mouse/touch/gamepad
        // in a CI/sandboxed environment, so these let automated smoke tests
        // exercise the same Camera math the real input path drives.
        if (std::strcmp(argv[i], "--test-pan") == 0 && i + 2 < argc) {
            test_pan_x = std::atof(argv[++i]);
            test_pan_y = std::atof(argv[++i]);
        }
        if (std::strcmp(argv[i], "--test-zoom") == 0 && i + 1 < argc) test_zoom = std::atof(argv[++i]);
        if (std::strcmp(argv[i], "--test-layer") == 0 && i + 1 < argc) test_layer = std::atoi(argv[++i]);
        // Headless build-mode hook: place tool #N at grid cell (x,y) before
        // the first frame, so the placement path can be smoke-tested without
        // a real mouse -- same spirit as --test-pan/--test-zoom. Repeatable,
        // so a whole test city can be laid down in one invocation.
        if (std::strcmp(argv[i], "--test-build") == 0 && i + 3 < argc) {
            TestBuild b;
            b.tool = std::atoi(argv[++i]);
            b.x = std::atoi(argv[++i]);
            b.y = std::atoi(argv[++i]);
            test_builds.push_back(b);
        }
        // Headless UI hook: a click in LOGICAL framebuffer coordinates,
        // fed through the same handler the real Select command uses, so
        // toolbar hit-testing is exercised rather than bypassed.
        if (std::strcmp(argv[i], "--test-click") == 0 && i + 2 < argc) {
            TestClick c;
            c.x = std::atoi(argv[++i]);
            c.y = std::atoi(argv[++i]);
            test_clicks.push_back(c);
        }
        if (std::strcmp(argv[i], "--test-hover") == 0 && i + 2 < argc) {
            test_hover_x = std::atoi(argv[++i]);
            test_hover_y = std::atoi(argv[++i]);
        }
        if (std::strcmp(argv[i], "--test-notice") == 0 && i + 2 < argc) {
            test_notice_kind = std::atoi(argv[++i]);
            test_notice_topic = std::atoi(argv[++i]);
            if (i + 1 < argc && argv[i + 1][0] != '-') test_notice_alt = std::atoi(argv[++i]);
        }
        if (std::strcmp(argv[i], "--ui-scale") == 0 && i + 1 < argc) {
            std::string v = argv[++i];
            if (v == "desktop") ui_scale_override = static_cast<int>(ui::Breakpoint::Desktop);
            else if (v == "handheld") ui_scale_override = static_cast<int>(ui::Breakpoint::Handheld);
            else if (v == "phone") ui_scale_override = static_cast<int>(ui::Breakpoint::Phone);
            else if (v == "tv") ui_scale_override = static_cast<int>(ui::Breakpoint::Tv);
            else std::fprintf(stderr, "unknown --ui-scale '%s' (desktop|handheld|phone|tv)\n", v.c_str());
        }
    }

    if (!cursor_sheet_path.empty()) {
        write_cursor_sheet(cursor_sheet_path.c_str());
        std::printf("wrote cursor sheet to %s\n", cursor_sheet_path.c_str());
        return 0;
    }

    // Dispatch by exact file size, not extension -- EMPIRE2.0xx is always
    // exactly 1602 bytes, CAESARxx.SAV is always exactly 57126
    // (formats::save::kSaveSize); no other size is valid input here. Same
    // "sniff structure, don't trust extensions" lesson as
    // docs/CAESAR_GOG_BUILD_FINDINGS.md's MINIFONT.PL1 finding.
    // A folder is the game's own: a new career, from the start screen.
    const bool new_career = fs::is_directory(in_path);
    std::error_code ec;
    uintmax_t file_size = new_career ? 0 : fs::file_size(in_path, ec);
    if (ec) {
        std::fprintf(stderr, "failed to stat %s: %s\n", in_path.c_str(), ec.message().c_str());
        return 2;
    }
    bool save_mode = new_career || (file_size == formats::save::kSaveSize);
    if (new_career && assets_dir.empty()) assets_dir = in_path;

    EmpireMap map;
    formats::save::SaveFile save;
    model::CityState state;  // save mode works on the Layer 2 model so build mode can mutate it
    viewer::SaveLayer layer = viewer::SaveLayer::Tiles;
    if (test_layer >= 0 && test_layer < viewer::kSaveLayerCount) layer = viewer::kSaveLayerOrder[test_layer];
    int tool_index = 0;
    // The original's bar has no tool selected until a button is pressed (the main bar and the arrow back to it mean
    // "no command"), so a click on the map does nothing then. The flat list always has one.
    bool tool_armed = true;
    bool tool_remembered = true;  // a command has been chosen, so the right button can take it up again
    // Touch has no hover, so the pointer's preview (the ghost and its cost) is shown where a first tap landed; a tap on
    // it builds. touch_preview_tool is the tool it was shown for (a different tool starts again).
    int touch_preview_x = -1, touch_preview_y = -1, touch_preview_tool = -1;
    bool select_is_touch = false;  // the Select being handled is a finger's tap
    bool province_armed = true;   // the province view's twin of tool_armed: the map acts only while a command is up

    try {
        if (new_career) {
            state = model::blank_state();
        } else if (save_mode) {
            save = formats::save::load(in_path);
            state = model::load(save);
            systems::construction::repair_barracks_records(state);
        } else {
            map = formats::empire2::load(in_path);
        }
    } catch (const formats::FormatError& e) {
        std::fprintf(stderr, "failed to load %s: %s\n", in_path.c_str(), e.what());
        return 2;
    }

    // The game's own city sprites, for save mode: from --assets, else the
    // save's folder (a game install keeps its saves beside the sheets) or the
    // folder above it. Without them the viewer shows the data layers only.
    render::CitySprites sprites;
    bool have_sprites = false;
    ui::GameFont game_font;  // FONT1.PL8, drawn with the city palette
    bool have_font = false;
    formats::PL8Sheet toolbar_icons;  // POINTERS.PL8
    bool have_icons = false;
    render::ProvinceSprites province_sprites;  // FIXT3.PL8, SPRITE2.PL8
    bool have_province_sprites = false;
    // The Forum's hall: NEWFORUM.VPX in NEWFORUM.256, and CONTFRM.GD8, the map
    // of which figure is under a click (formats/screen_data).
    formats::IndexedImage forum_picture;
    formats::Palette forum_palette;
    formats::screen_data::ClickMap forum_clicks;
    bool have_forum_picture = false;
    formats::IndexedImage empire_picture;  // EMAP2.VPX
    formats::Palette empire_palette;       // EMAP2.P32
    std::array<formats::screen_data::Marker, 50> empire_markers{};  // EDATA.CSR
    bool have_empire_map = false;
    ui::BattleArt battle_art;  // WAR2.VPX and the rest of the original battle screen
    bool have_battle_art = false;
    ui::MapsArt maps_art;  // the original maps screen
    bool have_maps_art = false;
    ui::NameArt name_art;  // the name dialog
    bool have_name_art = false;
    ui::InterfaceArt interface_art;  // the original's advisor screens
    bool have_interface_art = false;
    ui::BarArt bar_art;  // PANEL1A.VPX and PANEL1D.VPX: the bar's panel (main and province; building pages)
    bool have_bar_art = false;
    formats::IndexedImage rome_news, rome_advice;  // ROME1.VPX and ROME2.VPX: the yearly notice's pictures
    formats::Palette rome_palette;                 // ROME1.256
    bool have_rome = false;
    ui::RatingsArt ratings_art;      // TEMPLE.VPX and its columns
    bool have_ratings_art = false;
    formats::IndexedImage governor_picture;  // C_VITAE.VPX
    bool have_governor_picture = false;
    ui::GovernorDialog governor_dialog = ui::GovernorDialog::None;  // open over the governor's screen
    int help_command = -1;      // the online help box (0x0D650) is up for this command; -1: closed
    bool help_resume = false;   // time was running when it opened
    bool pause_until_click = false;  // "Pause the game" (0x0F01E): a click or T resumes
    char key_last = 0, key_prev = 0;  // 2EF9:002F and 2EF9:0031: the last key typed and the one before
    // The original screens' buttons, run once a frame (0x0D41D / 0x0D521).
    std::vector<ui::Button> active_buttons;
    ui::ButtonTracker button_tracker;
    int active_buttons_key = -1;
    ui::Pointer pointer;
    bool pointer_was_held = false;
    // Ending a governor dialog; the donation's pays out (0x0C26E).
    const auto close_governor_dialog = [&] {
        if (governor_dialog == ui::GovernorDialog::Donation)
            systems::economy::donate_savings(state, model::global_word(state, 0x6C28));
        governor_dialog = ui::GovernorDialog::None;
    };
    std::string game_dir;  // where the game's files are: a new province's EMPIRE2.0NN is read from here
    if (save_mode) {
        std::vector<std::string> candidates;
        if (!assets_dir.empty()) candidates.push_back(assets_dir);
        const fs::path save_dir = fs::absolute(in_path).parent_path();
        candidates.push_back(save_dir.string());
        candidates.push_back(save_dir.parent_path().string());
        for (const std::string& dir : candidates) {
            try {
                sprites = render::load_city_sprites(dir);
                have_sprites = true;
                std::printf("city sprites: %s\n", dir.c_str());
                game_dir = dir;
                try {
                    province_sprites = render::load_province_sprites(dir);
                    have_province_sprites = true;
                } catch (const formats::FormatError&) {
                }
                const auto asset = [&](const std::string& name) { return formats::game_file_path(dir, name); };
                try {
                    forum_picture = formats::vpx::decode(asset("NEWFORUM.VPX")).image;
                    forum_palette = formats::pal256::load(asset("NEWFORUM.256"));
                    forum_clicks = formats::screen_data::load_click_map(asset("CONTFRM.GD8"));
                    have_forum_picture = true;
                } catch (const formats::FormatError&) {
                }
                try {
                    interface_art = ui::load_interface_art(dir);
                    have_interface_art = true;
                } catch (const formats::FormatError&) {
                }
                try {
                    governor_picture = ui::load_governor_picture(dir);
                    have_governor_picture = true;
                } catch (const formats::FormatError&) {
                }
                try {
                    ratings_art = ui::load_ratings_art(dir);
                    have_ratings_art = true;
                } catch (const formats::FormatError&) {
                }
                try {
                    name_art = ui::load_name_art(dir);
                    have_name_art = true;
                } catch (const formats::FormatError&) {
                }
                try {
                    maps_art = ui::load_maps_art(dir);
                    have_maps_art = true;
                } catch (const formats::FormatError&) {
                }
                try {
                    battle_art = ui::load_battle_art(dir);
                    have_battle_art = true;
                } catch (const formats::FormatError&) {
                }
                try {
                    bar_art.main = formats::vpx::decode(asset("PANEL1A.VPX")).image;
                    bar_art.build = formats::vpx::decode(asset("PANEL1D.VPX")).image;
                    have_bar_art = true;
                } catch (const formats::FormatError&) {
                }
                try {
                    rome_news = formats::vpx::decode(asset("ROME1.VPX")).image;
                    rome_advice = formats::vpx::decode(asset("ROME2.VPX")).image;
                    rome_palette = formats::pal256::load(asset("ROME1.256"));
                    // The file keeps entries 1-31 and 234-254 as a placeholder green: the engine fills them with the
                    // interface colours (SHADE.256's), which is why the large font reads dark on this screen.
                    for (size_t i = 1; i < 255; ++i) {
                        const formats::RGB c = rome_palette.colors[i];
                        if (c.r == 0 && c.g > 200 && c.b == 0) rome_palette.colors[i] = sprites.palette.colors[i];
                    }
                    have_rome = true;
                } catch (const formats::FormatError&) {
                }
                try {
                    empire_picture = formats::vpx::decode(asset("EMAP2.VPX")).image;
                    empire_palette = formats::p32::load(asset("EMAP2.P32"));
                    empire_markers = formats::screen_data::load_province_markers(asset("EDATA.CSR"));
                    have_empire_map = true;
                } catch (const formats::FormatError&) {
                }
                try {
                    game_font = ui::load_game_font(dir, sprites.palette);
                    have_font = true;
                } catch (const formats::FormatError&) {
                }
                if (formats::game_file_exists(dir, "POINTERS.PL8")) {
                    try {
                        toolbar_icons = formats::pl8::load(formats::game_file_path(dir, "POINTERS.PL8"));
                        have_icons = true;
                    } catch (const formats::FormatError&) {
                    }
                }
                break;
            } catch (const formats::FormatError&) {
            }
        }
        if (!have_sprites) std::printf("city sprites not found (pass --assets <game dir>); showing data layers only\n");
        if (game_dir.empty()) game_dir = fs::absolute(in_path).parent_path().string();
    }
    const int city_cell_px = have_sprites ? render::kCellPx : kCityCellPx;
    bool show_sprites = have_sprites && test_layer < 0;
    formats::IndexedImage city_image;
    bool city_image_dirty = true;  // re-rendered whenever build mode or time changes the grid
    formats::IndexedImage province_image;
    bool province_image_dirty = true;
    // The province view opens where the save left it (DS:0x6CB2 / DS:0x6CB0, whole cells): set after each load.
    bool province_view_from_save = true;
    bool city_view_from_save = true;  // the same for the city view (DS:0x6CB6 / DS:0x6CB4)
    render::RenderPhase render_phase;

    // The simulation clock (systems::month), seeded from the save.
    systems::month::SimState sim;
    if (save_mode) sim = systems::month::sim_state_from_save(state);
    // The options: CAESAR.INF (DS:0x5288) -- Gaius's own copy in the per-user
    // data folder, first read from the game's, so the original's is never
    // written.
    ui::GameOptions game_options = ui::default_options();
    std::string options_path;
    try {
        options_path = (fs::path(platform::paths().settings) / "caesar.inf").string();
    } catch (const std::exception&) {
    }
    if (options_path.empty() || !ui::load_options(options_path, game_options)) {
        ui::load_options(formats::game_file_path(game_dir, "CAESAR.INF"), game_options);
    }
    if (start_speed >= 0) game_options.set(ui::kOptSpeed, std::clamp(start_speed / 10 * 10, 0, 100));
    sim.speed = std::clamp(game_options.speed() / 10 * 10, 0, 100);
    bool time_running = save_mode && !start_paused;
    // The safety nets (settings: Autosave, Pause when away). A year turning, or a promotion being offered, asks for an
    // autosave; the main loop writes it once the step is over, so the state is whole.
    bool autosave_pending = false;
    int autosave_countdown = settings.autosave_years;  // game years until the next one (viewer::autosave_due)
    bool focus_paused = false;                         // time stopped because the window lost the focus
    // The city's viewer::save_fingerprint when last saved or loaded; 0 for a new career, which is on no file yet.
    uint64_t saved_fingerprint = (save_mode && !new_career) ? viewer::save_fingerprint(save.raw) : 0;
    std::string toast_text;                            // a line of feedback ("Quicksaved") shown a moment
    Uint32 toast_until = 0;
    bool has_touch = false;    // a touch screen (or --touch): known once SDL is up
    bool toast_place = false;  // a click on it goes to the province cell (toast_x, toast_y)
    bool toast_city = false;   // ... or, with toast_place, to the city's cell
    bool toast_news = false;   // news, which a refusal does not replace
    bool toast_road_cut = false;  // the line about a cut road: an army's later damage moves its place
    int toast_game_frames = 0;  // a sticky toast: the game frames it stays for, whatever the clock says
    constexpr int kStickyToastFrames = 120;  // 8 s at the original's pace
    bool toasts_held = false;         // a full-screen page is up: the line waits, its time not running
    Uint32 toast_clock = 0;           // the last frame's time, to hold it by
    bool autosave_toast_due = false;  // an autosave written under a page: said once back on the map
    int toast_x = 0, toast_y = 0;
    ui::Rect toast_box{};      // where it was last drawn
    const auto show_toast = [&](const std::string& text, Uint32 ms = 1800) {
        toast_text = text;
        toast_until = SDL_GetTicks() + ms;
        toast_place = false;
        toast_news = false;
        toast_road_cut = false;
        toast_game_frames = 0;
    };
    // The same for something that happened on the province map: a click on the line goes there.
    const auto show_place_toast = [&](const std::string& text, int x, int y, Uint32 ms) {
        // On a touch screen the line's closing "(click)" reads "(tap)", in every language.
        std::string words = text;
        if (const size_t open = words.rfind('('); has_touch && open != std::string::npos && words.back() == ')')
            words = words.substr(0, open) + ui::tr("(tap)");
        show_toast(words, ms);
        toast_place = true;
        toast_city = false;
        toast_x = x;
        toast_y = y;
        toast_game_frames = kStickyToastFrames;
        toast_news = true;
    };
    // A toast lives its time, and a sticky one also until the game has run on for a while: news a player has to act on
    // is not gone while they read, or while the clock is stopped (round 3 of the agents' play, 2026-12-22).
    const auto toast_live = [&]() {
        return !toast_text.empty() && (SDL_GetTicks() < toast_until || toast_game_frames > 0);
    };
    // A refusal's reason: never over news the player has to see (a link made, an army's damage, Rome's aid). Once the
    // news has had its own time, a refusal may replace it: held by the stopped clock it would silence them all.
    const auto show_refusal = [&](const std::string& text) {
        if (toast_news && SDL_GetTicks() < toast_until) return;
        show_toast(text, 2500);
    };
    // What the province map has seen happen: links made and cut, roads wrecked, towns looted (guidance.hpp).
    viewer::ProvinceWatch province_watch;
    const auto watch_province = [&](bool by_player) {
        const viewer::ProvinceEvent event = province_watch.look(state, by_player);
        if (event == viewer::ProvinceEvent::None || !screenshot_path.empty()) return;
        if (event == viewer::ProvinceEvent::RoadCutAgain) {
            if (toast_road_cut) {
                toast_x = province_watch.x;
                toast_y = province_watch.y;
            }
            return;
        }
        const char* text = ui::tr(viewer::province_event_text(event));
        if (event == viewer::ProvinceEvent::HighwayLinked || event == viewer::ProvinceEvent::TownLinked) {
            show_toast(text, 5000);
            toast_news = true;
        }
        else {
            show_place_toast(text, province_watch.x, province_watch.y, 8000);
            toast_road_cut = event == viewer::ProvinceEvent::RoadCut;
        }
        std::printf("province: %s (%d,%d)\n", viewer::province_event_text(event), province_watch.x, province_watch.y);
    };
    // Barbarians or rioters wrecking the city (guidance.hpp).
    viewer::WreckWatch wreck_watch;
    const auto watch_wrecks = [&]() {
        const char* words = wreck_watch.look(state);
        if (!words || !screenshot_path.empty()) return;
        show_place_toast(ui::tr(words), wreck_watch.x, wreck_watch.y, 8000);
        toast_city = true;
        std::printf("city: %s (%d,%d)\n", words, wreck_watch.x, wreck_watch.y);
    };
    bool unrest_warned = false;  // the taxes and the conscription breed unrest, and the player has been told
    // What the month took away (guidance.hpp), said at its end with a click to the place; and once a year a rating the
    // city's size holds back. The original says neither (a fire or collapse one time in five, a folded tent never).
    viewer::LossTally losses;
    bool cap_due = false;
    bool tents_folded = false;    // tents folded and the month has said so: the remedy is to be said
    bool poor_land_told = false;  // once a career
    // Cells a drag passed over and could not use (guidance.hpp, leaves_gap), framed for a while: a one-cell gap at a
    // corner is hard to find.
    struct GapMark {
        int x, y;
        bool province;
        uint8_t tile;  // what stood there: the mark goes when that changes
        Uint32 until;
    };
    std::vector<GapMark> gap_marks;
    constexpr Uint32 kGapMarkMs = 8000;
    const auto mark_gap = [&](int x, int y, bool province) {
        const uint8_t tile = province ? state.empire.cells[static_cast<size_t>(y) * systems::province::kMapW + x] & 0x7F
                                      : state.city.tile[y][x];
        for (GapMark& g : gap_marks)
            if (g.x == x && g.y == y && g.province == province) {
                g.tile = tile;
                g.until = SDL_GetTicks() + kGapMarkMs;
                return;
            }
        gap_marks.push_back({x, y, province, tile, SDL_GetTicks() + kGapMarkMs});
    };
    // Said on the map once no news is showing; until then the tally goes on adding up (a page, a notice, a link made).
    bool losses_due = false;  // a month ended: its account is to be given
    const auto tell_losses = [&](bool on_map) {  // true once given (or nothing to say)
        const int total = losses.total();
        if (total == 0) return true;
        if (!screenshot_path.empty()) {
            losses.clear();
            return true;
        }
        if ((toast_live() && toast_news) || !on_map) return false;
        const auto [lx, ly] = losses.place();
        show_place_toast(viewer::loss_line(losses), lx, ly, 6000);
        if (losses.count[static_cast<int>(systems::month::SimState::Loss::Abandoned)] > 0) tents_folded = true;
        toast_city = true;
        std::printf("losses: %d (abandoned %d, unrest %d, upkeep %d, fire %d)\n", total, losses.count[0],
                    losses.count[1], losses.count[2], losses.count[3]);
        losses.clear();
        return true;
    };
    // Another city or province: what was waiting to be said, or could be clicked to, belonged to the one before.
    const auto forget_news = [&]() {
        toast_until = 0;
        toast_game_frames = 0;
        losses.clear();
        losses_due = cap_due = false;
        tents_folded = false;
        gap_marks.clear();
        unrest_warned = false;
        province_watch.reset();
    };
    // One frame every 66 ms ("Original" pace, measured on the GOG release: a game year in about 85 s at the top speed,
    // so a month of 106 steps in about 7 s) or every 19 ms ("Fast": a month in about 2 s); the walkers move a pixel
    // each step. The Settings screen's Game pace row chooses.
    const auto step_ms = [&]() -> Uint32 {
        return static_cast<Uint32>(settings.pace == ui::GamePace::Fast ? ui::kFrameMsFast : ui::kFrameMsOriginal);
    };
    int loss_years = 0;  // years in a row that closed at a loss (the tutorial's advice, apps/viewer/tutorial.hpp)
    auto report_month = [&]() {
        std::printf("month %d, year %d: population %d, funds %d Dn\n", sim.month + 1, sim.year,
                    4 * sim.population_units, model::global_word(state, systems::economy::kFunds));
        // Settings > Game > Tribune: Automatic staffs the duties and pays the welfare the city needs (tribune_assist.hpp).
        if (settings.tribune_auto) viewer::tribune_assist(state, sim.difficulty);
        if (sim.month == 0) {
            if (viewer::autosave_due(autosave_countdown, settings.autosave_years)) autosave_pending = true;
            // The year just settled (systems::economy::run_year): the Treasurer's report.
            auto g = [&](uint16_t ds) { return model::global_word(state, ds); };
            std::printf("  last year: population tax %d, industrial tax %d, construction %d, operating costs %d, "
                        "tribute %d, profit %d\n",
                        g(0x6BB2), g(0x6BB0), g(0x6BAE), g(0x6BAC), g(0x6BAA), g(0x6BB4));
            loss_years = g(0x6BB4) < 0 ? loss_years + 1 : 0;
            unrest_warned = false;  // said again each year while it lasts
            cap_due = true;         // the ratings were just computed
        }
        losses_due = true;
    };
    auto advance_month = [&]() {
        systems::month::run_month(state, sim);
        city_image_dirty = true;
        province_image_dirty = true;
        report_month();
    };
    // One frame of the main loop (systems::month::run_frame): at the game speed
    // not every frame runs a step, but every frame draws and counts the message.
    auto advance_step = [&]() {
        const int month_before = sim.month;
        if (toast_game_frames > 0 && !toasts_held) --toast_game_frames;
        if (!systems::month::run_frame(state, sim)) return false;
        watch_province(false);
        watch_wrecks();
        city_image_dirty = true;
        province_image_dirty = true;
        if (sim.month != month_before) report_month();
        return true;
    };

    // One placement for the click handler and --test-build: the drag-built
    // commands keep their neighbour snapshot in `drag`, and Clear Area draws
    // rubble from the simulation's random number generator.
    systems::construction::DragState drag;
    int drag_last_x = -1, drag_last_y = -1;  // the last cell a click or drag placed on
    // The active drag's undo trail, for the original's cancel gesture (right
    // button while the left is still down -- manual, Building Roads): the
    // pre-placement tile and 7BB4 byte of every cell that might have changed
    // this drag, and the funds it cost. Cleared at the start of each new
    // gesture (handle_select_logical) and consumed by CancelDrag below.
    struct DragUndoCell {
        int x, y;
        uint8_t tile, op_state;
    };
    std::vector<DragUndoCell> drag_undo;
    int drag_refund = 0;
    // The variant choices the original makes in sub-menus: DS:0x6D89 (Forum
    // grade) and DS:0x6D87 (Workshop goods).
    int forum_grade = 0, workshop_goods = 0;
    auto tool_label = [&]() -> std::string {
        namespace construction = systems::construction;
        const auto tool = kBuildTools[tool_index];
        const std::string chosen = viewer::chosen_type_label(tool, forum_grade, workshop_goods);
        if (!chosen.empty())
            return chosen + ", " + std::to_string(systems::economy::construction_cost(tool, forum_grade)) + " Dn";
        const int cost = systems::economy::construction_cost(tool);
        return std::string(construction::command_name(tool)) + (cost > 0 ? ", " + std::to_string(cost) + " Dn" : "");
    };
    auto cycle_variant = [&]() {
        const auto tool = kBuildTools[tool_index];
        if (tool == systems::construction::CommandId::Forum) {
            forum_grade = (forum_grade + 1) % 8;
        } else if (tool == systems::construction::CommandId::Workshop) {
            workshop_goods = (workshop_goods + 1) % 8;
        } else {
            return false;
        }
        std::printf("tool: %s\n", tool_label().c_str());
        return true;
    };
    // Why a command was refused, said on the map (the original is silent). `dragging`: a cell the held button passed,
    // where a refusal for the ground is said only if it leaves a gap in a road, pipe or wall; money is always said.
    const auto funds_refusal = [&](int cost) {
        if (systems::economy::grant_emergency_funds(state)) {
            std::printf("Rome sends 500 Dn in emergency funds\n");
            show_toast(ui::tr("Rome sends 500 Dn in aid - build again"), 5000);
            toast_news = true;
        } else {
            std::printf("not enough funds: %d Dn\n", cost);
            show_refusal(std::string(ui::tr("Not enough money")) + " - " + std::to_string(cost) + " Dn");
        }
    };
    auto place_tool = [&](systems::construction::CommandId tool, int x, int y, bool dragging = false) {
        namespace construction = systems::construction;
        namespace economy = systems::economy;
        // The engine checks the cost before calling the handler and charges it
        // only when the handler succeeds; a drag pays per cell (0x11DAC-0x120B0).
        namespace msg = systems::messages;
        // 0x11C72: fewer than 50 pleb groups refuses every construction command.
        if (!economy::enough_plebs(state, static_cast<int>(tool))) {
            sim.messages.post(msg::plain(msg::Id::ConstructionPlebs));
            return false;
        }
        // 0x14E1D / 0x15482 / 0x15252: at 30 forums, 30 workshops or 10 barracks (which the message calls a fort).
        if (tool == construction::CommandId::Forum && model::global_word(state, 0x6CA0) >= 30) {
            sim.messages.post(msg::plain(msg::Id::NoForum));
            return false;
        }
        if (tool == construction::CommandId::Workshop && model::global_word(state, 0x6C9E) >= 30) {
            sim.messages.post(msg::plain(msg::Id::NoFactory));
            return false;
        }
        if (tool == construction::CommandId::Barracks && model::global_word(state, 0x6C9C) >= 10) {
            sim.messages.post(msg::plain(msg::Id::NoFort));
            return false;
        }
        const int cost = economy::construction_cost(tool, forum_grade);
        if (!economy::can_afford(state, cost)) {
            funds_refusal(cost);
            if (dragging && viewer::leaves_gap(tool, state.city.tile[y][x])) mark_gap(x, y, false);
            return false;
        }
        const bool draggable = construction::placement_spec(tool).kind == construction::PlacementKind::DragAutoTiled;
        if (draggable) {
            // Snapshot a 7x7 box around the target before placing: Road, Wall
            // and Plaza only ever retile a direct neighbour (1-cell radius),
            // but Clear Area can wreck a whole building anchored up to 3 cells
            // away (construction::wreck_cells walks to the anchor first), so
            // that's the box that covers every drag command's worst case.
            // Only the first snapshot of a given cell in this drag is kept, so
            // a later overlapping placement can't clobber the pre-drag state
            // CancelDrag needs to restore.
            for (int dy = -3; dy <= 3; ++dy) {
                for (int dx = -3; dx <= 3; ++dx) {
                    const int sx = x + dx, sy = y + dy;
                    if (sx < 0 || sy < 0 || sx >= model::kCityW || sy >= model::kCityH) continue;
                    bool seen = false;
                    for (const auto& u : drag_undo) {
                        if (u.x == sx && u.y == sy) {
                            seen = true;
                            break;
                        }
                    }
                    if (!seen)
                        drag_undo.push_back({sx, sy, state.city.tile[sy][sx], state.city.operational_state[sy][sx]});
                }
            }
        }
        bool placed = false;
        switch (tool) {
            case construction::CommandId::Road: placed = construction::place_road(state.city, drag, x, y); break;
            case construction::CommandId::ReservoirPipe: placed = construction::place_pipe(state.city, drag, x, y); break;
            case construction::CommandId::Wall: placed = construction::place_wall(state.city, drag, x, y); break;
            case construction::CommandId::Tower: placed = construction::place_tower(state.city, x, y); break;
            case construction::CommandId::Plaza: placed = construction::place_plaza(state.city, x, y); break;
            case construction::CommandId::ClearArea: placed = construction::clear_area(state, sim.random, x, y); break;
            case construction::CommandId::Forum: placed = construction::place_forum(state, forum_grade, x, y); break;
            case construction::CommandId::Workshop:
                placed = construction::place_workshop(state, workshop_goods, x, y);
                break;
            case construction::CommandId::Barracks: placed = construction::place_barracks(state, x, y); break;
            default: placed = construction::place(state.city, tool, x, y); break;
        }
        if (placed) {
            economy::charge(state, cost);
            if (draggable) drag_refund += cost;
            // Said once, as it is built (actors::workshop_level takes levels off for the same goods).
            if (tool == construction::CommandId::Workshop) {
                const int shared = viewer::shared_goods_count(state, workshop_goods);
                if (shared > 0 && !(toast_live() && toast_news))
                    show_toast(viewer::shared_goods_line(workshop_goods, shared, ui::tr(viewer::shared_goods_words())), 4000);
            }
        } else if (!dragging || (draggable && tool != construction::CommandId::Plaza && tool != construction::CommandId::Tower)) {
            if (const char* why = viewer::city_refusal(state.city, tool, forum_grade, x, y)) {
                show_refusal(ui::tr(why));
                if (dragging && viewer::leaves_gap(tool, state.city.tile[y][x])) mark_gap(x, y, false);
            }
        }
        return placed;
    };

    // ---- The screens: the city, the province, the Forum, a promotion offer and
    // a battle. The last two open themselves when the simulation asks and stop
    // time until they're answered.
    enum class Screen { City, Province, Maps, ForumHall, Forum, Promotion, Battle, Ending, Start, Files, Notice, EmpireMap,
                        NameEntry, Settings, Choice, News, Tutorial, Arrival };
    // A province begins as the original shows it (0x0F79D-0x0F7E8): the map of the Empire with "generating
    // scrubland" under it while the terrain is made (0x0D1D3), then the welcome panel (0x0A1F4), then the city.
    // The original's map stays for as long as its generator runs and the panel for four periods of 100F:0079;
    // Gaius gives them a second and a half and three seconds, and a key or a click moves on.
    int arrival_stage = 0;  // 1: the map; 2: the welcome
    Uint32 arrival_until = 0;
    Screen settings_return = Screen::City;  // where Resume goes back to
    bool choice_forum = true;               // the Choice screen: the Forum type menu, or the Industry type menu
    bool choice_time = false;               // whether time was running when the menu opened
    // The yearly notice screen (0x09AFD): kind 1 news or 2 advice, its topic, and where it returns to.
    int news_kind = 0, news_topic = 0;
    bool news_alternate = false, news_time = false;
    Screen news_return = Screen::City;
    int pointer_lx = -1, pointer_ly = -1;  // the pointer in logical coordinates, -1 outside the window
    bool system_cursor_hidden = false;     // the system's pointer is hidden (the original's is drawn, or the ghost's)
    viewer::SettingsView settings_view;
    settings_view.languages = languages;
    settings_view.game_dir = game_dir;
#if defined(__ANDROID__)
    settings_view.windowed_platform = false;
#endif
    settings_view.can_import = platform::can_import_game_folder();
    settings_view.can_export = platform::can_export_saves();
    // DS:0x0DD0: the governor's name, kept across new games and saved with each.
    std::string governor_name = ui::governor_name(state);
    ui::NameEntry name_entry;
    bool name_return_to_forum = false;  // opened from the governor's screen rather than the start screen
    int name_save_slot = -1;            // ... or to name the slot being saved to (Gaius's own use of the dialog)
    Screen notice_return = Screen::City;  // where the funds warning's Continue goes back to
    bool notice_is_hints = false;         // the notice page shows the touch hints, not the funds warning
    bool notice_is_pad_hints = false;     // ... or the controller page (a gamepad is connected, or Settings > Keys asked)
    bool notice_manual = false;           // the controller page was opened from Settings, so its Continue changes nothing else
    const auto hints_notice = [&]() { return notice_is_hints || notice_is_pad_hints; };
    int hall_hover = 0;  // the CONTFRM.GD8 region under the pointer
    Screen screen = Screen::City;
    // The tutorial (apps/viewer/tutorial.hpp). The step it has reached is settings.tutorial_step; the rest is this
    // session's.
    Screen tutorial_return = Screen::City;   // where a tutorial page goes back to
    bool tutorial_time = false;              // whether time was running when the page opened
    bool tutorial_page_seen = false;         // the step's page has been shown, so its goal is on the map
    bool tutorial_forum_visited = false;     // the Forum was opened while the step asked for it
    bool tutorial_touch = false;             // a touch screen: the pages' wording
    Uint32 tutorial_due = 0;                 // when the step's page opens (a moment after the step before was done)
    viewer::TutorialAdvice tutorial_advice = viewer::TutorialAdvice::None;  // the page showing is this advice, not the step's
    bool tutorial_advised[viewer::kTutorialAdviceCount] = {};               // each has opened in this career (once each)
    viewer::TutorialCensus tutorial_census;  // what the city and the province hold, counted every few frames
    std::vector<std::pair<int, int>> tutorial_marks;  // the province cells the step points at
    // Running: switched on and at rank 1, or at rank 2 with only the last page left to show. A headless capture has
    // none unless it asks (--test-tutorial).
    const auto tutorial_running = [&]() {
        if (!save_mode || !settings.tutorial) return false;
        if (test_tutorial >= 0) return true;
        if (!screenshot_path.empty()) return false;
        const int rank = model::global_word(state, systems::administration::kRank);
        return rank == 1 ? settings.tutorial_step < viewer::kTutorialFinal
                         : rank == 2 && settings.tutorial_step == viewer::kTutorialFinal;
    };
    const auto store_tutorial = [&]() {
        if (!settings_path.empty() && screenshot_path.empty()) ui::save_settings(settings_path, settings);
    };
    const auto open_tutorial_page = [&]() {
        tutorial_return = screen;
        tutorial_time = time_running;
        time_running = false;
        tutorial_page_seen = true;
        tutorial_advice = viewer::TutorialAdvice::None;
        screen = Screen::Tutorial;
    };
    // One of the tutorial's warnings (the treasury short of what the steps ahead cost, a tax set too high, years at
    // a loss, workshops that make nothing): said once each.
    const auto open_advice_page = [&](viewer::TutorialAdvice advice) {
        tutorial_return = screen;
        tutorial_time = time_running;
        time_running = false;
        tutorial_advice = advice;
        tutorial_advised[static_cast<size_t>(advice)] = true;
        screen = Screen::Tutorial;
    };
    const auto leave_news = [&]() {
        screen = news_return;
        time_running = news_time;
    };
    Screen files_return = Screen::Forum;  // where the save / load page goes back to
    bool files_saving = false;
    int funding_level = 0, start_difficulty = 0;  // the start screen's DS:0x6CBA and DS:0x6CB8
    int start_ok_frames = 0;  // DS:0x6D46: OK was pressed on the original start screen, and the game begins at 0
    std::vector<ui::PanelButton> slot_buttons;
    if (new_career) {
        screen = Screen::Start;
        time_running = false;
    }
    int overlay = 0;             // viewer::Overlay on the maps panel
    ui::MapMode map_mode = ui::MapMode::None;  // DS:0x6D26 on the original maps screen
    bool map_shows_city = false;               // DS:0x6D28
    bool ending_caesar = false;  // the ending page: Caesar, or dismissed
    bool quit_requested = false;
    if (start_screen == "maps") screen = Screen::Maps;
    if (start_screen == "settings") screen = Screen::Settings;
    if (start_screen == "province") screen = Screen::Province;
    if (start_screen == "forum") screen = have_forum_picture ? Screen::ForumHall : Screen::Forum;
    if (start_screen == "forum-page") screen = Screen::Forum;
    if (start_screen == "empire" && have_empire_map && have_icons) screen = Screen::EmpireMap;
    Screen battle_return = Screen::Province;
    Screen empire_return = Screen::Forum;  // the map of the Empire: the governor's page, or the map F1 was pressed on
    bool forum_from_map = false;           // a Forum screen opened by its key (R, S): a right click returns to the map
    Screen forum_map_return = Screen::City;
    viewer::ForumTab forum_tab =
        start_forum_tab == viewer::kStatue
            ? viewer::kStatue
            : static_cast<viewer::ForumTab>(std::clamp(start_forum_tab, 0, static_cast<int>(viewer::kForumTabCount) - 1));
    if (forum_tab == viewer::kIndustry) systems::forum::open_industry_report(state);
    int rating_hint = 0;  // forum::kRatingHints on show
    int hint_cycle = 0;   // DS:0x6D2A
    int hint_frames = 0;  // the advice shows 90 frames on the original screen
    bool promotion_to_caesar = false;
    viewer::BattleView battle_view;
    ui::BattleScreen battle_screen;  // the original's screen, when its files are there
    bool battle_clicked = false;     // a click this frame that wasn't a button (DS:0x6D4C / 0x6D4E)
    int shore_variant = 0;  // DS:0x079C, kept from one generated city to the next

    auto install_hooks = [&]() {
        sim.on_loss = [&](systems::month::SimState::Loss loss, int x, int y) {
            const bool inside = x >= 0 && y >= 0 && x < model::kCityW && y < model::kCityH;
            losses.add(loss, x, y, inside ? state.city.tile[y][x] : 0);
        };
        // The yearly routine offers a promotion. The player answers on the
        // promotion screen, so the hook leaves it unanswered and stops time;
        // the answer is applied from there (administration::accept_promotion,
        // defer_promotion), which is all 0x29023 would have done with it.
        sim.on_notice = [&](int kind, int topic, bool alternate) {
            // The screen needs the pictures and the game's font; without them the notice passes unseen.
            if (!have_rome || !have_interface_art || screen == Screen::News || screen == Screen::Promotion) return;
            news_kind = kind;
            news_topic = topic;
            news_alternate = alternate;
            news_return = screen;
            news_time = time_running;
            screen = Screen::News;
            time_running = false;
        };
        sim.on_promotion = [&](model::CityState&, bool to_caesar) {
            promotion_to_caesar = to_caesar;
            screen = Screen::Promotion;
            time_running = false;
            // The answer cannot be taken back (a new province, or Caesar), so the city as it stands is saved, whatever
            // the autosave interval: loading it offers the promotion again at the next year's end.
            if (settings.autosave_years > 0) autosave_pending = true;
            return 0;
        };
        // A Cohort reaches the army it attacks: the battle screen, with time stopped.
        sim.on_battle = [&](model::CityState&, int cohort, int army) {
            if (screen == Screen::Battle) return;
            battle_return = screen == Screen::City ? Screen::City : Screen::Province;
            battle_view = viewer::BattleView{};
            battle_view.cohort = cohort;
            battle_view.army = army;
            if (have_battle_art) {
                battle_screen = ui::begin_battle(state, battle_art, cohort, army);
                // 0x222CE: the original offers Cohort 2 when cohort.exe is
                // there; Gaius offers it when it has a command to run it.
                if (!cohort_command.empty()) battle_screen.cohort2 = ui::Cohort2Offer::Offer;
            }
            battle_clicked = false;
            screen = Screen::Battle;
            time_running = false;
            std::printf("battle: the Cohort in slot %d meets the army in slot %d\n", cohort, army);
        };
    };
    if (save_mode) install_hooks();
    const auto begin_arrival = [&]() {
        if (!have_empire_map || !have_icons || !have_interface_art || !screenshot_path.empty()) return false;
        arrival_stage = 1;
        arrival_until = SDL_GetTicks() + 1500;
        screen = Screen::Arrival;
        time_running = false;
        return true;
    };

    // 0x0F81B: an accepted promotion (DS:0x6C26 = 1) moves the governor to the
    // new province: its map EMPIRE2.0NN (0x0FF1C writes the province number in
    // three digits) and a new city (systems::campaign::start_province).
    auto start_new_province = [&]() {
        const int province = model::global_word(state, 0x6CA6);
        char name[16];
        std::snprintf(name, sizeof name, "EMPIRE2.%03d", province);
        const fs::path path = formats::game_file_path(game_dir, name);
        formats::empire2::EmpireMap province_map;
        try {
            province_map = formats::empire2::load(path.string());
        } catch (const std::exception& e) {
            std::printf("can't start the new province, %s: %s\n", name, e.what());
            return false;
        }
        systems::month::Random random = sim.random;
        const int difficulty = sim.difficulty;
        systems::campaign::start_province(state, province_map, random, difficulty, shore_variant);
        model::set_global_word(state, 0x6CB8, difficulty);  // a promotion may have raised it from Easy
        const int speed = sim.speed;
        sim = systems::month::sim_state_from_save(state);
        sim.speed = speed;
        sim.random = random;
        install_hooks();
        forget_news();
        wreck_watch.reset();
        city_image_dirty = province_image_dirty = true;
        std::printf("new province: %s (%s), funds %d Dn\n", viewer::province_name(province), name,
                    model::global_word(state, systems::economy::kFunds));
        return true;
    };

    // The save slots: CAESAR01.SAV-CAESAR08.SAV in --save-dir, or the per-user
    // data folder. The files are the original's format (formats::save::write).
    const auto saves_dir = [&]() {
        std::string dir = save_dir_option;
        if (dir.empty()) {
            try {
                dir = platform::paths().saves;
            } catch (const std::exception&) {
                dir = game_dir;
            }
        }
        std::error_code mkdir_error;
        fs::create_directories(dir, mkdir_error);
        return fs::path(dir);
    };
    auto slot_path = [&](int slot) { return (saves_dir() / viewer::slot_file_name(slot)).string(); };
    // "Gallia, 12 AD" for a save that loads, empty when it does not.
    const auto describe_save = [&](const std::string& path) -> std::string {
        try {
            const auto saved = std::make_unique<model::CityState>(model::load(formats::save::load(path)));
            return std::string(viewer::province_name(model::global_word(*saved, 0x6CA6))) + ", " +
                   viewer::year_text(model::global_word(*saved, 0x6C32));
        } catch (const std::exception&) {
            return std::string();
        }
    };
    std::vector<viewer::RecoverableSave> recoverable;  // what the Autosaves page lists, newest first
    bool files_recover = false;                         // the Files screen shows the Autosaves page
    // A button for the i-th entry of `recoverable`: "Auto 2  Gallia, 12 AD" (the quicksave, an autosave or the away save).
    const auto recover_button = [&](size_t i) {
        const viewer::RecoverableSave& r = recoverable[i];
        const std::string what = describe_save((saves_dir() / r.file).string());
        const std::string name = r.kind == viewer::SaveKind::Auto ? std::string(ui::tr("Auto")) + " " + std::to_string(r.index + 1)
                                 : r.kind == viewer::SaveKind::Away ? std::string(ui::tr("Away"))
                                                                    : std::string(ui::tr("Quick"));
        return ui::PanelButton{name + "  " + (what.empty() ? std::string(ui::tr("unreadable")) : what),
                               viewer::kActionRecoverSlot + static_cast<int>(i), !what.empty()};
    };
    auto refresh_slots = [&]() {
        slot_buttons.clear();
        recoverable.clear();
        if (files_recover) {
            recoverable = viewer::recoverable_saves(saves_dir());
            for (size_t i = 0; i < recoverable.size() && i < 5; ++i) slot_buttons.push_back(recover_button(i));
            slot_buttons.push_back({ui::tr("Back"), viewer::kActionBack});
            return;
        }
        // Loading: the two newest of the game's own saves lead the page, so a player who never wrote a slot still
        // finds the autosave; the Autosaves button below lists them all.
        if (!files_saving) {
            recoverable = viewer::recoverable_saves(saves_dir());
            for (size_t i = 0; i < recoverable.size() && i < 2; ++i) slot_buttons.push_back(recover_button(i));
        }
        const std::vector<std::string> slot_names = viewer::read_slot_names(saves_dir(), viewer::kSaveSlots);
        for (int i = 0; i < viewer::kSaveSlots; ++i) {
            const std::string path = slot_path(i);
            std::string label = std::to_string(i + 1) + "  empty";
            const std::string named = slot_names[static_cast<size_t>(i)].empty() ? std::string()
                                                                                 : slot_names[static_cast<size_t>(i)] + "  ";
            bool exists = false;
            if (fs::exists(path)) {
                const std::string what = describe_save(path);
                exists = !what.empty();
                label = std::to_string(i + 1) + "  " + (exists ? named + what : std::string("unreadable"));
            }
            slot_buttons.push_back({label, viewer::kActionSlot + i, files_saving || exists});
        }
        // Loading: the quicksave and the automatic saves, when there are any, are one button away.
        if (!files_saving)
            slot_buttons.push_back({ui::tr("Autosaves"), viewer::kActionRecover,
                                    !viewer::recoverable_saves(saves_dir()).empty()});
        slot_buttons.push_back({ui::tr("Back"), viewer::kActionBack});
    };
    // After a load: the simulation restarts from the state's words, as the
    // engine's loader leaves them (DS:0x6BFE = rate x month, 0x0568F).
    auto adopt_state = [&]() {
        const systems::month::Random random = sim.random;
        const int speed = sim.speed;
        sim = systems::month::sim_state_from_save(state);
        sim.speed = speed;
        sim.random = random;
        install_hooks();
        city_image_dirty = province_image_dirty = true;
        province_view_from_save = city_view_from_save = true;
        forget_news();
        wreck_watch.reset();
        governor_name = ui::governor_name(state);  // 0x054CA: the loader copies it back
        autosave_countdown = settings.autosave_years;
    };
    // Writing and reading one save file, for the Forum's slots, the quick keys and the autosave.
    // The views' scroll into the save's words before it is written, as the original's save does (DS:0x6CB0-0x6CB6);
    // without it a Gaius save loaded at the map's top-left corner and the city looked gone (round 3, 2026-12-22).
    // Set once the cameras exist.
    std::function<void()> store_view;
    const auto write_state = [&](const std::string& path) {
        try {
            if (store_view) store_view();
            const formats::save::SaveFile file = model::serialize(state);
            formats::save::write(file, path);
            saved_fingerprint = viewer::save_fingerprint(file.raw);
            std::printf("saved %s\n", path.c_str());
            platform::web::flush_storage();  // the browser build: into IndexedDB now, not in a few seconds
            return true;
        } catch (const std::exception& e) {
            std::printf("%s: %s\n", path.c_str(), e.what());
            return false;
        }
    };
    const auto read_state = [&](const std::string& path) {
        try {
            state = model::load(formats::save::load(path));
            // A save Gaius wrote before 2026-10-11 holds barracks without their records, which send no patrols.
            if (systems::construction::repair_barracks_records(state)) std::printf("barracks records repaired\n");
            adopt_state();
            saved_fingerprint = viewer::save_fingerprint(model::serialize(state).raw);
            std::printf("loaded %s\n", path.c_str());
            return true;
        } catch (const std::exception& e) {
            std::printf("%s: %s\n", path.c_str(), e.what());
            return false;
        }
    };
    // The city as the player leaves it (the window lost the focus, or the game is closing), when it has changed since it
    // was last saved or loaded: AWAY.SAV, which the Load page's Autosaves lists. Time only runs while the player is
    // here, and a year's autosave does not cover what was built while the clock was stopped.
    const auto write_away_save = [&]() {
        if (!save_mode || !screenshot_path.empty() || settings.autosave_years <= 0) return;
        if (screen == Screen::Start || screen == Screen::NameEntry) return;
        if (viewer::save_fingerprint(model::serialize(state).raw) == saved_fingerprint) return;
        write_state((saves_dir() / viewer::away_save_file_name()).string());
    };
    const auto write_autosave = [&]() {
        const fs::path dir = saves_dir();
        if (write_state((dir / viewer::autosave_file_name(viewer::next_autosave(dir))).string())) {
            if (toast_live() && toast_place) return;  // the news from the province stays
            // Not over a page's title (the promotion's, round 3), nor over a line being read (the year's rating advice).
            if (toast_live() || (screen != Screen::City && screen != Screen::Province)) {
                autosave_toast_due = true;
                return;
            }
            show_toast(ui::tr("Autosaved (find it under Load)"), 4000);
        } else {
            show_toast(ui::tr("Autosave failed"));
        }
    };

    auto current_page = [&]() -> ui::Page {
        switch (screen) {
            case Screen::Forum:
                return viewer::forum_page(state, forum_tab, sim.speed, rating_hint, have_empire_map && have_icons);
            case Screen::Notice:
                if (notice_is_pad_hints) return viewer::controller_hints_page();
                if (notice_is_hints) return viewer::touch_hints_page();
                return viewer::notice_page(systems::messages::kFundsWarning.data(),
                                           systems::messages::kFundsWarning.size());
            case Screen::Promotion: return viewer::promotion_page(state, promotion_to_caesar);
            case Screen::Battle: return viewer::battle_page(state, battle_view);
            case Screen::Ending: return viewer::ending_page(state, ending_caesar);
            case Screen::Start:
            case Screen::NameEntry:
                if (name_save_slot >= 0) return viewer::files_page(true, slot_buttons, false);
                return name_return_to_forum ? viewer::forum_page(state, forum_tab, sim.speed, rating_hint)
                                            : viewer::start_page(funding_level, start_difficulty, governor_name,
                                                                 settings.tutorial ? 1 : 0);
            case Screen::Tutorial:
                if (tutorial_advice != viewer::TutorialAdvice::None)
                    return viewer::tutorial_advice_page(tutorial_advice, state,
                                                        model::global_word(state, systems::economy::kFunds),
                                                        viewer::tutorial_reserve(settings.tutorial_step, tutorial_census));
                return viewer::tutorial_page(settings.tutorial_step, state, tutorial_touch, settings.tribune_auto);
            case Screen::Files: return viewer::files_page(files_saving, slot_buttons, files_recover);
            case Screen::Choice: return viewer::choice_page(choice_forum, choice_forum ? forum_grade : workshop_goods);
            case Screen::Settings: {
                viewer::SettingsView v = settings_view;
                v.messages_on = model::global_word(state, 0x6C78) != 0;
                v.in_game = settings_return != Screen::Start;
                v.funds = model::global_word(state, systems::economy::kFunds);
                const platform::GameFolderReport folder = platform::inspect_game_folder(game_dir);
                v.game_found = folder.status == platform::GameFolderStatus::Usable;
                v.game_note = viewer::game_folder_note(folder);
                v.game_dir = viewer::tail(game_dir, 30);
                return viewer::settings_page(settings, game_options, v);
            }
            default: return ui::Page{};
        }
    };
    // The Forum pages Gaius draws in the original's art, when its files are there.
    const auto original_forum_screen = [&]() {
        return screen == Screen::Forum && have_interface_art &&
               (forum_tab == viewer::kHistory || forum_tab == viewer::kIndustry || forum_tab == viewer::kTreasurer ||
                forum_tab == viewer::kTribune || (forum_tab == viewer::kRatings && have_ratings_art) ||
                (forum_tab == viewer::kGovernor && have_governor_picture) ||
                (forum_tab == viewer::kLegion && have_province_sprites));
    };
    // The start screen in the original's art (0x27DDF, ui/start_screen.hpp) when its files are there; Gaius's page
    // ("A new career") when they are not. The name dialog opened from it is drawn over it.
    const auto original_start = [&]() { return save_mode && have_interface_art; };
    const auto original_start_screen = [&]() {
        return original_start() && screen == Screen::Start && name_save_slot < 0 && !name_return_to_forum;
    };
    // The type menus are drawn over the city when the original's art is there, and as a page when it is not.
    const auto choice_overlay = [&]() { return have_interface_art && have_sprites; };
    const auto page_screen = [&]() {
        if (screen == Screen::Choice && choice_overlay()) return false;
        if (original_start_screen()) return false;
        return screen == Screen::Forum || screen == Screen::Promotion ||
               (screen == Screen::Battle && !have_battle_art) ||
               screen == Screen::Ending || screen == Screen::Start || screen == Screen::Files ||
               screen == Screen::Notice || screen == Screen::Settings || screen == Screen::Choice ||
               screen == Screen::Tutorial;
    };
    // The name dialog closes: the governor's name is taken (set in the middle, as the default is), or the slot is
    // written under the name typed. `cancelled` only matters for a save, which Escape or the right button calls off.
    const auto finish_name_entry = [&](bool cancelled) {
        platform::set_text_entry(false);
        toast_until = 0;
        toast_game_frames = 0;  // "Type a name ..." is done with (it stood over the arrival's map and welcome before)
        if (name_save_slot >= 0) {
            const int slot = name_save_slot;
            name_save_slot = -1;
            screen = Screen::Files;
            if (!cancelled && write_state(slot_path(slot))) {
                std::vector<std::string> names = viewer::read_slot_names(saves_dir(), viewer::kSaveSlots);
                names[static_cast<size_t>(slot)] = ui::trimmed_name(ui::name_text(name_entry));
                viewer::write_slot_names(saves_dir(), names);
                platform::web::flush_storage();
                screen = files_return;
                show_toast(ui::tr("Saved"));
            }
            refresh_slots();
            return;
        }
        governor_name = ui::centered_name(ui::name_text(name_entry));
        if (name_return_to_forum) ui::set_governor_name(state, governor_name);
        screen = name_return_to_forum ? Screen::Forum : Screen::Start;
        name_return_to_forum = false;
    };
    // Opening it: the first key typed replaces the name shown, and a line says how to finish.
    const auto open_name_entry = [&](const std::string& name) {
        name_entry = ui::begin_name_entry(ui::trimmed_name(name));
        name_entry.fresh = true;
        screen = Screen::NameEntry;
        platform::set_text_entry(true);
        show_toast(has_touch ? ui::tr("Type a name, then tap OK") : ui::tr("Type a name, then press Enter or OK"), 8000);
    };
    auto apply_page_action = [&](int action) {
        namespace admin = systems::administration;
        namespace battle = systems::battle;
        if (action == viewer::kActionSpeedDown || action == viewer::kActionSpeedUp) {
            // 0x0F204 / 0x0F217: tens, 0-100.
            sim.speed = std::clamp(sim.speed + (action == viewer::kActionSpeedUp ? 10 : -10), 0, 100);
            return;
        }
        if (screen == Screen::Notice) {
            if (action == viewer::kActionContinue) {
                const bool touch_page = notice_is_hints, pad_page = notice_is_pad_hints;
                if (touch_page) {
                    notice_is_hints = false;
                    settings.touch_hints_seen = true;
                }
                if (pad_page) {
                    notice_is_pad_hints = false;
                    settings.pad_hints_seen = true;
                }
                if ((touch_page || pad_page) && !settings_path.empty() && screenshot_path.empty())
                    ui::save_settings(settings_path, settings);
                // On a Steam Deck both pages apply: the controller page follows the touch page.
                if (touch_page && !settings.pad_hints_seen && platform::gamepad_connected() && screenshot_path.empty()) {
                    notice_is_pad_hints = true;
                    return;
                }
                screen = notice_return;
                if (notice_manual)
                    notice_manual = false;  // asked for from Settings: time and the rest stay as they were
                else
                    time_running = !(touch_page || pad_page) || (notice_return != Screen::Start && !start_paused);
            }
            return;
        }
        if (screen == Screen::Tutorial) {
            if (action != viewer::kActionContinue && action != viewer::kActionTutorialSkip) return;
            screen = tutorial_return;
            time_running = tutorial_time;
            if (tutorial_advice != viewer::TutorialAdvice::None) {  // a warning: the step stays where it is
                tutorial_advice = viewer::TutorialAdvice::None;
                return;
            }
            if (action == viewer::kActionTutorialSkip || settings.tutorial_step >= viewer::kTutorialFinal) {
                // Skipped, or the last page read: no tutorial until it is switched on again.
                settings.tutorial = false;
                settings.tutorial_step = 0;
            } else if (viewer::tutorial_step(settings.tutorial_step).goal == viewer::TutorialGoal::Read) {
                ++settings.tutorial_step;  // a page that is only read: the next step's follows
                tutorial_page_seen = false;
                tutorial_due = 0;
            }
            store_tutorial();
            return;
        }
        if (action == viewer::kActionOpenSave || action == viewer::kActionOpenLoad) {
            files_return = screen;
            files_saving = action == viewer::kActionOpenSave;
            files_recover = false;
            refresh_slots();
            screen = Screen::Files;
            return;
        }
        if (screen == Screen::Files) {
            if (action == viewer::kActionBack) {
                if (files_recover) {  // back to the slots, not out of the Files screen
                    files_recover = false;
                    refresh_slots();
                    return;
                }
                screen = files_return;
                return;
            }
            if (action == viewer::kActionRecover && !files_saving) {
                files_recover = true;
                refresh_slots();
                return;
            }
            std::string path;
            const int recovered = action - viewer::kActionRecoverSlot;
            if (!files_saving && recovered >= 0 && recovered < static_cast<int>(recoverable.size())) {
                path = (saves_dir() / recoverable[static_cast<size_t>(recovered)].file).string();
            } else {
                const int slot = action - viewer::kActionSlot;
                if (files_recover || slot < 0 || slot >= viewer::kSaveSlots) return;
                path = slot_path(slot);
            }
            if (files_saving && have_name_art && recovered < 0) {
                // A name for the slot first: the one it has, or the governor's.
                const int slot = action - viewer::kActionSlot;
                const std::string had = viewer::read_slot_names(saves_dir(), viewer::kSaveSlots)[static_cast<size_t>(slot)];
                name_save_slot = slot;
                open_name_entry(had.empty() ? governor_name : had);
            } else if (files_saving) {
                if (write_state(path)) {
                    screen = files_return;
                    // Saved without a name (no dialog): the slot's old name no longer describes it.
                    const int slot = action - viewer::kActionSlot;
                    if (recovered < 0 && slot >= 0 && slot < viewer::kSaveSlots) {
                        std::vector<std::string> names = viewer::read_slot_names(saves_dir(), viewer::kSaveSlots);
                        if (!names[static_cast<size_t>(slot)].empty()) {
                            names[static_cast<size_t>(slot)].clear();
                            viewer::write_slot_names(saves_dir(), names);
                        }
                    }
                }
            } else if (read_state(path)) {
                screen = Screen::City;
                time_running = true;
            }
            return;
        }
        if (screen == Screen::Start) {
            // 0x27F54-0x27F83: funding 0-9, difficulty 0-2.
            // Up is more money: the levels run from Trivial (8000 Dn, 0) down to 250 Dn (9).
            if (action == viewer::kActionFundingUp && funding_level > 0) --funding_level;
            if (action == viewer::kActionFundingDown && funding_level < 9) ++funding_level;
            if (action == viewer::kActionDifficultyDown && start_difficulty > 0) --start_difficulty;
            if (action == viewer::kActionDifficultyUp && start_difficulty < 2) ++start_difficulty;
            if (action == viewer::kActionTutorialToggle) {
                settings.tutorial = !settings.tutorial;
                store_tutorial();
            }
            if (action == viewer::kActionChooseName && have_name_art) {
                // 0x27F84: the name dialog.
                open_name_entry(governor_name);
                return;
            }
            if (action == viewer::kActionBegin) {
                state = model::blank_state();
                autosave_countdown = settings.autosave_years;
                saved_fingerprint = 0;  // a new career is on no file yet
                sim.difficulty = start_difficulty;
                const int province =
                    systems::campaign::begin_new_game(state, sim.random, funding_level, start_difficulty);
                ui::set_governor_name(state, governor_name);
                if (province >= 0 && start_new_province()) {
                    // 0x0F7D3 / 0x0F7DA: the first message, shown 78 frames.
                    sim.messages.post(systems::messages::plain(systems::messages::Id::NoCity));
                    sim.messages.timer = 0x4E;
                    if (!begin_arrival()) {
                        screen = Screen::City;
                        time_running = true;
                    }
                    poor_land_told = false;
                    if (settings.tutorial) {  // the tutorial begins with the career
                        settings.tutorial_step = 0;
                        tutorial_page_seen = tutorial_forum_visited = false;
                        for (bool& given : tutorial_advised) given = false;
                        loss_years = 0;
                        tutorial_due = 0;
                        store_tutorial();
                    }
                }
            }
            return;
        }
        if (screen == Screen::Forum) {
            if (action >= viewer::kActionHint && action < viewer::kActionHint + 4) {
                // 0x0CF12: each click advances the cycle, then picks the text.
                hint_cycle = systems::forum::next_hint_cycle(hint_cycle);
                rating_hint = systems::forum::rating_hint(
                    state, systems::forum::rating_column_x(action - viewer::kActionHint), hint_cycle,
                    sim.linked_towns, sim.random.walk);
                return;
            }
            if (action == viewer::kActionEmpireMap) {
                empire_return = Screen::Forum;
                screen = Screen::EmpireMap;  // 0x0C060 -> 0x0D174
                return;
            }
            const viewer::ForumTab tab_before = forum_tab;
            if (!viewer::apply_forum_action(state, action, forum_tab))
                screen = have_forum_picture ? Screen::ForumHall : Screen::City;
            if (forum_tab != tab_before) {
                rating_hint = 0;
                governor_dialog = ui::GovernorDialog::None;
            }
            if (action == viewer::kActionRankUp || action == viewer::kActionRankDown)
                sim.difficulty = model::global_word(state, systems::forum::kDifficulty);
        } else if (screen == Screen::Promotion) {
            bool arrived = false;  // the new province opens with its arrival, not straight on the city
            if (action == viewer::kActionAccept) {
                if (promotion_to_caesar) {
                    admin::become_caesar(state);
                    std::printf("you are Caesar\n");
                    ending_caesar = true;
                    screen = Screen::Ending;
                    return;
                } else {
                    const bool tutorial_rank = tutorial_running() && model::global_word(state, admin::kRank) == 1;
                    admin::accept_promotion(state, sim.difficulty);
                    std::printf("promotion accepted: %s\n", viewer::rank_name(model::global_word(state, admin::kRank)));
                    if (model::global_word(state, 0x6C26) == 1) arrived = start_new_province() && begin_arrival();
                    if (tutorial_rank) {
                        // The tutorial's rank is done: its last page opens over the new province's site.
                        settings.tutorial_step = viewer::kTutorialFinal;
                        tutorial_page_seen = false;
                        tutorial_due = 0;
                        store_tutorial();
                    }
                }
            } else if (action == viewer::kActionWait9 || action == viewer::kActionWait24) {
                admin::defer_promotion(state, action == viewer::kActionWait9 ? 9 : 24);
            } else {
                return;
            }
            if (!arrived) {
                screen = Screen::City;
                time_running = true;
            }
        } else if (screen == Screen::Battle) {
            if (action >= viewer::kActionTactic && action < viewer::kActionTactic + 4) {
                // The screen draws the generator once a frame while it waits (systems/battle.hpp).
                sim.random.advance();
                battle_view.last = battle::fight_round(state, battle_view.cohort, battle_view.army,
                                                       static_cast<battle::Tactic>(action - viewer::kActionTactic),
                                                       sim.random);
                battle_view.has_round = true;
            } else if (action == viewer::kActionRetreat) {
                battle::retreat(state, battle_view.cohort);
                battle_view.retreated = true;
            } else if (action == viewer::kActionContinue) {
                screen = battle_return;
                time_running = true;
            }
        } else if (screen == Screen::Ending) {
            if (action == viewer::kActionQuit) quit_requested = true;
            if (action == viewer::kActionNewGame) screen = Screen::Start;
            if (action == viewer::kActionContinue && ending_caesar) {  // a Caesar governs on
                screen = Screen::City;
                time_running = true;
            }
        }
        city_image_dirty = province_image_dirty = true;
    };

    // The province toolbar (DS:0x123E): construction ids with the manual's names.
    struct ProvinceCommand {
        const char* label;
        int id;
    };
    static constexpr ProvinceCommand kProvinceCommands[] = {
        {"Clear", 35}, {"Road", 36}, {"Wall", 37},   {"Tower", 41},  {"Highway", 42},
        {"Fort", 29},  {"Halt", 30}, {"Patrol", 31}, {"Attack", 32}, {"Home", 33}};
    constexpr int kProvinceCommandCount = sizeof(kProvinceCommands) / sizeof(kProvinceCommands[0]);
    int province_command = 1;
    int order_cohort = -1;             // the Cohort a Patrol or Attack order is being given to
    int patrol_x = -1, patrol_y = -1;  // the patrol's first point
    systems::construction::DragState province_drag;
    int province_drag_x = -1, province_drag_y = -1;

    // The province actor of a type range standing on a cell (+0x12/+0x13), or -1.
    // Where on the province picture the click being handled fell, in its pixels; -1 when only the cell is known.
    int province_px = -1, province_py = -1;
    auto province_actor_at = [&](int x, int y, int type_lo, int type_hi) {
        for (int i = 0; i < model::kActorCount; ++i) {
            const model::Actor& a = state.objects[static_cast<size_t>(i)];
            if (a.active() != 0 && a.type() >= type_lo && a.type() <= type_hi && a.raw_x() == x && a.raw_y() == y)
                return i;
        }
        // Not on a unit's cell: on its picture, then. render_province stands a unit's foot in the middle of its
        // cell, so most of the picture is over the cell above, which is where a player aims (the first session
        // with forts, 2026-10-11: ten clicks on Cohorts, none taken). The one drawn in front wins.
        int found = -1;
        if (province_px >= 0) {
            for (int i = 0; i < model::kActorCount; ++i) {
                const model::Actor& a = state.objects[static_cast<size_t>(i)];
                if (a.active() == 0 || a.type() < type_lo || a.type() > type_hi) continue;
                const int left = a.screen_x(), foot = a.screen_y() + 8;
                if (province_px < left || province_px >= left + render::kProvincePx) continue;
                if (province_py < foot - 24 || province_py >= foot + 8) continue;
                if (found < 0 || a.screen_y() > state.objects[static_cast<size_t>(found)].screen_y()) found = i;
            }
        }
        return found;
    };
    // One province construction command on a cell, charged the way the build
    // routine charges it: the terrain's cost shift, the pleb gate and the funds.
    auto province_place = [&](int id, int x, int y, bool dragging = false) {
        namespace province = systems::province;
        namespace economy = systems::economy;
        if (x < 0 || y < 0 || x >= province::kMapW || y >= province::kMapW) return false;
        if (!economy::enough_plebs(state, id)) {
            sim.messages.post(systems::messages::plain(systems::messages::Id::ConstructionPlebs));  // 0x11C8F
            return false;
        }
        // 0x155A2: the Fort command at ten Cohorts fails without a word ("no need for another fort" is the
        // city Barracks' message).
        if (id == 29 && model::global_word(state, 0x6C12) >= 10) {
            // Gaius's own word for it: a player with the money clicked eight times and saw nothing (2026-10-11).
            show_refusal(ui::tr("Ten Cohorts is the most a province has"));
            return false;
        }
        const int cost = viewer::province_price(state, id, x, y);
        if (!economy::can_afford(state, cost)) {
            funds_refusal(cost);
            // A road, wall or Highway piece already there is no gap.
            if (dragging && (id == 36 || id == 37 || id == 42) && viewer::province_refusal(state, id, x, y))
                mark_gap(x, y, true);
            return false;
        }
        province::Built built = province::Built::Refused;
        switch (id) {
            case 35: built = province::clear_province(state, x, y); break;
            case 36: built = province::place_province_road(state, province_drag, x, y); break;
            case 37: built = province::place_great_wall(state, province_drag, x, y); break;
            case 41: built = province::place_great_tower(state, x, y); break;
            case 42: built = province::place_highway(state, province_drag, x, y); break;
            case 29:
                built = province::place_fort(state, x, y) >= 0 ? province::Built::Charged : province::Built::Refused;
                break;
            default: break;
        }
        if (built == province::Built::Charged) economy::charge(state, cost);
        if (built != province::Built::Refused)
            province_image_dirty = true;
        else if (const char* why = viewer::province_refusal(state, id, x, y)) {
            show_refusal(ui::tr(why));
            if (dragging && (id == 36 || id == 37 || id == 42)) mark_gap(x, y, true);
        }
        return built != province::Built::Refused;
    };
    // A click on the province map with the selected command.
    auto province_click = [&](int x, int y) {
        namespace province = systems::province;
        const ProvinceCommand& command = kProvinceCommands[province_command];
        if (command.id < 30 || command.id > 33) {
            const bool ok = province_place(command.id, x, y);
            province_drag_x = x;
            province_drag_y = y;
            std::printf("%s at (%d,%d): %s\n", command.label, x, y, ok ? "OK" : "refused");
            return;
        }
        if (order_cohort < 0) {
            const int cohort = province_actor_at(x, y, province::kCohortType, province::kCohortType);
            if (cohort < 0) {
                std::printf("%s: click a Cohort\n", command.label);
                return;
            }
            if (command.id == 30 || command.id == 33) {
                const bool ok = command.id == 30 ? province::order_halt(state, cohort)
                                                 : province::order_go_home(state, cohort);
                std::printf("%s: %s\n", command.label, ok ? "OK" : "refused");
                return;
            }
            order_cohort = cohort;
            patrol_x = patrol_y = -1;
            std::printf(command.id == 31 ? "Patrol: click the first point\n" : "Attack: click an army\n");
            return;
        }
        bool ok = false;
        if (command.id == 31) {
            if (patrol_x < 0) {
                patrol_x = x;
                patrol_y = y;
                std::printf("Patrol: click the second point\n");
                return;
            }
            ok = province::order_patrol(state, order_cohort, patrol_x, patrol_y, x, y);
        } else {
            const int army = province_actor_at(x, y, province::kArmyType, province::kSeaArmyType);
            if (army < 0) {
                std::printf("Attack: click an army\n");
                return;
            }
            ok = province::order_attack(state, order_cohort, army);
        }
        std::printf("%s: %s\n", command.label, ok ? "OK" : "refused");
        order_cohort = -1;
        patrol_x = patrol_y = -1;
    };
    auto province_label = [&]() -> std::string {
        const ProvinceCommand& command = kProvinceCommands[province_command];
        std::string s = ui::tr(command.label);
        const int cost = systems::economy::kConstructionCost[static_cast<size_t>(command.id)];
        if (cost > 0) s += ", " + std::to_string(cost) + " Dn";
        if (command.id >= 30 && command.id <= 33) {
            // FONT1 has no colon (DS:0F64 draws it as '0').
            if (order_cohort < 0)
                s += ", pick a Cohort";
            else if (command.id == 31)
                s += std::string(", ") + ui::tr(patrol_x < 0 ? "first point" : "second point");
            else
                s += std::string(", ") + ui::tr("pick an army");
        }
        return s + " - Funds " + std::to_string(model::global_word(state, systems::economy::kFunds)) + " Dn";
    };

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 3;
    }
    // Gaius's own pointer, a system cursor (apps/viewer/cursor.hpp); the Settings screen can switch to the original's.
    SDL_Cursor* gaius_cursor = make_gaius_cursor();
    if (gaius_cursor) SDL_SetCursor(gaius_cursor);
    std::printf("pointer: %s%s\n", settings.cursor == ui::CursorStyle::Original ? "the original's" : "Gaius's",
                gaius_cursor ? "" : " (this platform has no cursors; the system's shows)");

    try {
        const platform::GaiusPaths& gaius_paths = platform::paths();
        std::printf("settings: %s\nsaves: %s\n", gaius_paths.settings.c_str(), gaius_paths.saves.c_str());
    } catch (const std::exception& e) {
        std::fprintf(stderr, "note: Gaius's folders are unavailable: %s\n", e.what());
    }
    platform::open_gamepads();

    if (save_mode) {
        std::printf("save mode -- layer: %s (right-click / two-finger-tap / gamepad B to cycle)\n",
                    show_sprites ? "city view (the game's sprites)" : viewer::layer_label(layer));
        std::printf("build mode -- tool: %s (Tab / gamepad X to cycle, left-click / tap / gamepad A to place)\n",
                    systems::construction::command_name(kBuildTools[tool_index]));
        for (const auto& b : test_builds) {
            if (b.tool < 0 || b.tool >= kBuildToolCount) {
                std::printf("--test-build: tool index %d out of range (0..%d)\n", b.tool, kBuildToolCount - 1);
                continue;
            }
            auto tool = kBuildTools[b.tool];
            bool ok = place_tool(tool, b.x, b.y);
            std::printf("--test-build: place %s at (%d,%d): %s\n", systems::construction::command_name(tool), b.x, b.y,
                        ok ? "OK" : "rejected");
        }
        for (int m = 0; m < run_months; ++m) advance_month();
        std::printf("time: %s (Space / gamepad Y)\n",
                    time_running ? (settings.pace == ui::GamePace::Fast ? "running, about 2 s a month" : "running, about 7 s a month")
                                 : "paused");
    }

    try {
        const auto window_mode_of = [](ui::WindowModeSetting m) {
            return m == ui::WindowModeSetting::Fullscreen   ? platform::WindowMode::Fullscreen
                   : m == ui::WindowModeSetting::Borderless ? platform::WindowMode::Borderless
                                                            : platform::WindowMode::Windowed;
        };
        platform::Window window("Gaius", kLogicalW, kLogicalH, window_w, window_h,
                                screenshot_path.empty() ? window_mode_of(settings.window_mode)
                                                        : platform::WindowMode::Windowed);
        window.set_vsync(settings.frame_cap == 0);
        window.set_icon(viewer::kWindowIcon, viewer::kWindowIconSize);
        if (!intro_shot_path.empty()) {
            std::vector<uint8_t> shot;
            viewer::run_intro(window, kLogicalW, kLogicalH, have_font ? &game_font : nullptr, 0, &shot);
            stbi_write_png(intro_shot_path.c_str(), kLogicalW, kLogicalH, 3, shot.data(), kLogicalW * 3);
            std::printf("wrote intro screenshot to %s\n", intro_shot_path.c_str());
            return 0;
        }
        if (!orig_intro_shot_path.empty()) {
            viewer::OriginalIntroArt intro_art;
            if (!viewer::load_original_intro(game_dir, intro_art)) {
                std::fprintf(stderr, "the original's opening needs IMPRLOGO, IMPRSEN, TITLE3, SHADE and ROMFONT in %s\n", game_dir.c_str());
                return 5;
            }
            const std::vector<uint8_t> shot = viewer::original_intro_frame(intro_art, orig_intro_stage);
            stbi_write_png(orig_intro_shot_path.c_str(), 320, 200, 3, shot.data(), 320 * 3);
            std::printf("wrote the opening's stage %d to %s\n", orig_intro_stage, orig_intro_shot_path.c_str());
            return 0;
        }
        // The title, for a couple of seconds, before the start screen.
        if (screen == Screen::Start && screenshot_path.empty() && !no_intro && run_months == 0 &&
            !viewer::run_intro(window, kLogicalW, kLogicalH, have_font ? &game_font : nullptr)) {
            SDL_Quit();
            return 0;
        }

        // Toolbar. Sized from the physical window (or an explicit
        // --ui-scale), but laid out in LOGICAL coordinates, which is what
        // makes one hit-test correct for mouse, touch and gamepad alike:
        // every device's position reaches it through
        // window.window_to_logical().
        int pw0 = 0, ph0 = 0;
        window.physical_size(&pw0, &ph0);
        // Touch presence is a fact SDL reports; screen size alone is not
        // enough to tell a small window from a small device.
        has_touch = force_touch || SDL_GetNumTouchDevices() > 0;
        ui::Breakpoint bp = ui_scale_override >= 0 ? static_cast<ui::Breakpoint>(ui_scale_override)
                                                   : ui::breakpoint_for(pw0, ph0, has_touch);
        // The Settings screen's UI scale, unless --ui-scale names one.
        // On a touch device the bar's scale follows the screen's pixels (ui::touch_scale: a phone keeps the original's
        // one-row bar, with a whole slot to press), unless the player or --ui-scale chose one.
        const auto toolbar_metrics = [&]() {
            ui::Metrics m;
            if (ui_scale_override < 0 && settings.ui_scale > 0) m = ui::metrics_for_scale(settings.ui_scale);
            else if (ui_scale_override < 0 && has_touch) m = ui::metrics_for_scale(ui::touch_scale(pw0, ph0));
            else m = ui::metrics_for(bp);
            m.touch = has_touch;
            return m;
        };
        ui::Metrics metrics = toolbar_metrics();
        tutorial_touch = has_touch;
        if (test_tutorial >= 0) {
            settings.tutorial = true;
            settings.tutorial_step = std::clamp(test_tutorial, 0, viewer::kTutorialFinal);
            tutorial_page_seen = test_tutorial_goal;
        }
        ui::Toolbar toolbar(kBuildTools, kBuildToolCount, metrics, kLogicalW, kLogicalH, have_icons);
        if (toolbar.original_bar()) tool_armed = tool_remembered = false;
        int hovered = -1;
        if (save_mode) {
            std::printf("toolbar: %s scale=%dx  %d buttons (%dx%d px) in %d row(s), panel %d px tall\n",
                        ui::breakpoint_name(bp), metrics.scale, kBuildToolCount, metrics.button_px(),
                        metrics.button_px(), toolbar.rows(), toolbar.panel().h);
        }

        Camera cam = save_mode ? Camera(viewer::kCityW * city_cell_px, viewer::kCityH * city_cell_px)
                               : Camera(kWorldW, kWorldH);
        if (save_mode) cam.visible_h = kLogicalH - toolbar.panel().h;
        cam.x += test_pan_x;
        cam.y += test_pan_y;
        cam.zoom *= test_zoom;
        cam.clamp();
        std::vector<uint8_t> frame;
        bool running = true;
        int frame_count = 0;

        // Pages, the screen strip and the province bar are laid out at 1x: the
        // same 320 x 200 constraint ui/toolbar.hpp describes -- at 2x a Forum
        // page's dozen rows would not fit the logical screen.
        ui::Metrics page_metrics = ui::metrics_for(ui::Breakpoint::Desktop);
        page_metrics.touch = has_touch;
        const std::vector<ui::PanelButton> screen_tabs = {
            {ui::tr("City"), 900}, {ui::tr("Province"), 901}, {ui::tr("Maps"), 902}, {ui::tr("Forum"), 903}, {ui::tr("Settings"), 904}};
        std::vector<ui::PanelButton> overlay_buttons;
        for (int i = 0; i < viewer::kOverlayCount; ++i) overlay_buttons.push_back({ui::tr(viewer::kOverlayNames[i]), 1100 + i});
        const ui::PanelLayout overlay_bar = ui::bar_layout(overlay_buttons, page_metrics, kLogicalW, kLogicalH);
        // The Forum picture's bar: what the figure under the pointer is, and a Back button to the city (Gaius's own: the
        // original leaves on the right button, which a finger has only as a two-finger tap, and the strip of tabs at the
        // top of a phone's screen is where the system takes a swipe).
        const std::vector<ui::PanelButton> hall_buttons = {{ui::tr("Back"), 0}};
        const ui::PanelLayout hall_bar = ui::bar_layout(hall_buttons, page_metrics, kLogicalW, kLogicalH);
        const ui::PanelLayout strip = ui::strip_layout(screen_tabs, page_metrics, kLogicalW);
        std::vector<ui::PanelButton> province_buttons;
        for (int i = 0; i < kProvinceCommandCount; ++i) province_buttons.push_back({ui::tr(kProvinceCommands[i].label), 1000 + i});
        const ui::PanelLayout province_bar = ui::bar_layout(province_buttons, page_metrics, kLogicalW, kLogicalH);
        // The province view's own bar (DS:0x123E), the original's, when the game's icons and sprites are there.
        ui::Toolbar province_toolbar(kBuildTools, kBuildToolCount, metrics, kLogicalW, kLogicalH, have_icons);
        if (province_toolbar.original_bar()) province_toolbar.set_bar_page(ui::kBarProvincePage);
        const auto province_orig = [&]() { return province_toolbar.original_bar() && have_province_sprites; };
        // The panel: the original's bar, or Gaius's generic one.
        const auto province_panel_contains = [&](int lx, int ly) {
            return province_orig() ? province_toolbar.contains(lx, ly) : province_bar.frame.contains(lx, ly);
        };
        // The button showing the current command, or -1 (the Cohort's Halt has none).
        const auto province_selected_button = [&]() {
            if (!province_armed) return -1;  // the frame goes with the command: none in hand, none framed
            const int id = kProvinceCommands[province_command].id;
            for (int i = 0; i < province_toolbar.count(); ++i)
                if (province_toolbar.entry(i).kind == ui::BarKind::Province && province_toolbar.entry(i).province == id)
                    return i;
            return -1;
        };
        int province_hover = -1;
        bool highway_was_in_hand = false;  // the Highway was in hand on the province map at the last frame
        Camera pcam(40.0 * render::kProvincePx, 40.0 * render::kProvincePx);
        store_view = [&]() {
            if (!city_view_from_save) {
                model::set_global_word(state, kCityViewColumn, std::clamp(static_cast<int>(cam.x) / city_cell_px, 0, 80));
                model::set_global_word(state, kCityViewRow, std::clamp(static_cast<int>(cam.y) / city_cell_px, 0, 89));
            }
            if (!province_view_from_save) {
                model::set_global_word(state, kProvinceViewColumn, std::clamp(static_cast<int>(pcam.x) / render::kProvincePx, 0, 20));
                model::set_global_word(state, kProvinceViewRow, std::clamp(static_cast<int>(pcam.y) / render::kProvincePx, 0, 29));
            }
        };
        pcam.visible_h = kLogicalH - (province_orig() ? province_toolbar.panel().h : province_bar.frame.h);
        pcam.clamp();
        int page_hovered = -1;
        const auto strip_hit = [&](int lx, int ly) {
            for (size_t i = 0; i < strip.tabs.size(); ++i)
                if (strip.tabs[i].contains(lx, ly)) return static_cast<int>(i);
            return -1;
        };
        // The tutorial's goal, a line above the control bar at the left of the city and province views once the step's
        // page has been read (empty when there is none to show), and its box.
        const auto tutorial_goal_text = [&]() -> std::string {
            if (!tutorial_running() || !tutorial_page_seen || (screen != Screen::City && screen != Screen::Province))
                return std::string();
            return viewer::tutorial_line(settings.tutorial_step, tutorial_census);
        };
        const auto tutorial_reserve_text = [&]() -> std::string {
            if (tutorial_goal_text().empty()) return std::string();
            return viewer::tutorial_reserve_line(settings.tutorial_step, tutorial_census);
        };
        const auto tutorial_goal_box = [&](const std::string& line) {
            const int text_w = have_font ? ui::game_text_width(line.c_str(), 1, game_font) : ui::text_width(line.c_str(), 1);
            const int floor_y = static_cast<int>((screen == Screen::Province ? pcam : cam).visible_h);
            return ui::Rect{4, floor_y - 14, text_w + 10, 12};
        };
        // The Highway in hand frames its junction in gold, which may sit at the map's edge: its cell on the screen, and
        // whether the province minimap would cover it (the minimap then stands aside).
        const auto highway_in_hand = [&]() {
            return province_armed && kProvinceCommands[province_command].id == viewer::kProvinceHighway;
        };
        const auto junction_under_minimap = [&]() {
            if (!highway_in_hand()) return false;
            const int cell = static_cast<int>(render::kProvincePx * pcam.zoom);
            for (const auto& [x, y] : viewer::province_marks(state, true, false, false)) {
                const int sx = static_cast<int>((x * render::kProvincePx - pcam.x) * pcam.zoom);
                const int sy = static_cast<int>((y * render::kProvincePx - pcam.y) * pcam.zoom);
                if (sx + cell > 0 && sy + cell > 0 && viewer::under_province_minimap(sx, sy)) return true;
            }
            return false;
        };
        // The message box, and whether it shows on this screen (the city,
        // province and maps views; the messages option DS:0x6C78 on).
        // With the game's art it is the original's: a stone panel at the top left corner (viewer/overlays.hpp); without
        // it a plain box below the strip.
        static constexpr ui::Rect kMessageBoxPlain{12, 16, 240, 28};
        static constexpr ui::Rect kMessageBoxOriginal{0, 0, viewer::kMessageW, viewer::kMessageH};
        const auto message_box = [&]() { return have_interface_art ? kMessageBoxOriginal : kMessageBoxPlain; };
        // Sound (Phase 9, findings section 45): the game's own driver and files
        // on an emulated Sound Blaster, mixed on SDL's audio thread. Without
        // the game's files, a device or with --mute / --screenshot, silence.
        audio::GameAudio game_audio;
        SDL_AudioDeviceID audio_device = 0;
        constexpr int kAudioRate = 44100;
        if (!mute && screenshot_path.empty() && !game_dir.empty() && SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
            if (!game_audio.load(game_dir)) std::printf("audio: no SAMPLE.AD in %s, effects only\n", game_dir.c_str());
            SDL_AudioSpec want{};
            want.freq = kAudioRate;
            want.format = AUDIO_S16SYS;
            want.channels = 1;
            want.samples = 1024;
            want.userdata = &game_audio;
            want.callback = [](void* user, Uint8* stream, int len) {
                static_cast<audio::GameAudio*>(user)->render(reinterpret_cast<int16_t*>(stream),
                                                            static_cast<size_t>(len) / 2, 44100);
            };
            game_audio.set_volumes(settings.music_volume, settings.effects_volume);
            audio_device = SDL_OpenAudioDevice(nullptr, 0, &want, nullptr, 0);
            if (audio_device == 0) std::printf("audio: %s\n", SDL_GetError());
            else SDL_PauseAudioDevice(audio_device, 0);
        }
        // The device is closed before game_audio goes: its thread renders from it.
        struct AudioDeviceCloser {
            SDL_AudioDeviceID& id;
            ~AudioDeviceCloser() {
                if (id != 0) SDL_CloseAudioDevice(id);
            }
        } audio_device_closer{audio_device};
        const auto play_effect = [&](int effect) {
            if (audio_device == 0) return;
            SDL_LockAudioDevice(audio_device);
            game_audio.play_effect(effect, game_options.effects());
            SDL_UnlockAudioDevice(audio_device);
        };
        const auto play_music = [&](const char* name) {
            if (audio_device == 0) return;
            SDL_LockAudioDevice(audio_device);
            game_audio.play_music(name, game_options.tunes());
            const bool started = game_audio.music_playing();
            SDL_UnlockAudioDevice(audio_device);
            if (started) std::printf("music: %s\n", name);
        };
        // The tune each screen starts as it opens: the title (0x0F6DC), the
        // game's start (0x0F7F9), the Forum (0x0A475), each advisor (findings
        // section 34.2), the options (0x0ECA3), promotion (0x291C3), Caesar's
        // offer (0x290DF) and dismissal (0x29310).
        const auto advisor_tune = [](viewer::ForumTab tab) -> const char* {
            switch (tab) {
                case viewer::kTreasurer: return "czarjin9.xmi";
                case viewer::kTribune: return "czarjin7.xmi";
                case viewer::kLegion: return "czarjin6.xmi";
                case viewer::kRatings: return "czarjinb.xmi";
                case viewer::kGovernor: return "czarjina.xmi";
                case viewer::kIndustry: return "czarjin5.xmi";
                case viewer::kHistory: return "czarjin4.xmi";
                default: return nullptr;
            }
        };
        Screen tune_screen = screen;
        viewer::ForumTab tune_tab = forum_tab;
        if (screen == Screen::Start) play_music("czartit.xmi");
        // The original's own opening, over its title tune: the Impressions logo, "presents", the Caesar picture and the
        // credits (viewer/original_intro.hpp).
        if (screen == Screen::Start && screenshot_path.empty() && !no_intro && run_months == 0 && !game_dir.empty()) {
            viewer::OriginalIntroArt intro_art;
            if (viewer::load_original_intro(game_dir, intro_art) && !viewer::run_original_intro(window, intro_art))
                running = false;
        }
        const auto screen_tunes = [&]() {
            if (screen == tune_screen && forum_tab == tune_tab) return;
            const Screen from = tune_screen;
            tune_screen = screen;
            const bool tab_changed = forum_tab != tune_tab;
            tune_tab = forum_tab;
            switch (screen) {
                case Screen::City:
                case Screen::Province:
                    if (from == Screen::Start) play_music("starter.xmi");
                    break;
                case Screen::ForumHall: play_music("czarjin8.xmi"); break;
                case Screen::Forum:
                    if (tab_changed || from == Screen::ForumHall || from == Screen::City || from == Screen::Province ||
                        from == Screen::Maps) {
                        if (const char* tune = advisor_tune(forum_tab)) play_music(tune);
                    }
                    break;
                case Screen::Settings:
                    // The original's Options screen tune (0x0ECA3).
                    if (from != Screen::Settings && from != Screen::Files) play_music("czarjin5.xmi");
                    break;
                case Screen::Promotion: play_music(promotion_to_caesar ? "emptune.xmi" : "czarjin1.xmi"); break;
                case Screen::Ending:
                    if (!ending_caesar) play_music("czarjin2.xmi");
                    break;
                default: break;
            }
        };

        const auto message_visible = [&]() {
            return (screen == Screen::City || screen == Screen::Province || screen == Screen::Maps) &&
                   sim.messages.showing() && model::global_word(state, 0x6C78) != 0;
        };
        const auto switch_to = [&](int i) {
            if (i == 4) {
                // The control panel's "Game Options" (command 40, 0x1739D ->
                // 0x0ECA3): Gaius's Settings screen, which holds the original's
                // options (apps/viewer/settings_page.hpp).
                if (screen != Screen::Settings) settings_return = screen;
                touch_preview_x = touch_preview_y = -1;  // a tap there must not leave a building's ghost behind
                settings_view.tab = viewer::kSettingsGame;
                settings_view.confirm = viewer::SettingsView::Confirm::None;
                settings_view.capturing = -1;
                screen = Screen::Settings;
                return;
            }
            screen = i == 0   ? Screen::City
                     : i == 1 ? Screen::Province
                     : i == 2 ? Screen::Maps
                              : (have_forum_picture ? Screen::ForumHall : Screen::Forum);
            order_cohort = patrol_x = patrol_y = -1;
            province_image_dirty = true;
            forum_from_map = false;
        };
        // The Select Forum Type / Select Industry Type menus: the chosen type becomes the command; Cancel leaves none.
        const auto choose_type = [&](int action) {
            screen = Screen::City;
            time_running = choice_time;
            const int option = action - viewer::kActionChoice;
            if (option < 0 || option > 7) return;
            const auto command = choice_forum ? systems::construction::CommandId::Forum : systems::construction::CommandId::Workshop;
            (choice_forum ? forum_grade : workshop_goods) = option;
            for (int k = 0; k < kBuildToolCount; ++k)
                if (kBuildTools[k] == command) tool_index = k;
            tool_armed = tool_remembered = true;
            toolbar.show_command(command);
            std::printf("tool: %s\n", tool_label().c_str());
            play_effect(0);
        };

        // The original screens' button tables: which one is running, and
        // what each button does (its handler).
        const auto buttons_key = [&]() -> int {
            if (!save_mode) return -1;
            if (original_start_screen()) return 300;  // DS:0x1472, and Gaius's two extras
            if (!original_forum_screen()) return -1;
            if (forum_tab == viewer::kGovernor) return 200 + static_cast<int>(governor_dialog);
            if (forum_tab == viewer::kTreasurer) return 1;
            if (forum_tab == viewer::kTribune) return 2;
            if (forum_tab == viewer::kLegion) return 3;
            return -1;
        };
        const auto buttons_for = [&](int key) -> std::vector<ui::Button> {
            if (key == 1) return ui::treasurer_buttons();
            if (key == 2) return ui::tribune_buttons();
            if (key == 3) return ui::legion_buttons();
            if (key == 200) return ui::governor_buttons();
            if (key == 300) return ui::start_buttons(true);
            if (key > 200) return ui::governor_dialog_buttons(static_cast<ui::GovernorDialog>(key - 200));
            if (key >= 100 && key < 200)
                return ui::options_buttons(static_cast<ui::OptionsDialog>(key - 100), game_options,
                                           model::global_word(state, 0x6C78) != 0);
            return {};
        };
        const auto options_changed = [&]() {
            sim.speed = std::clamp(game_options.speed() / 10 * 10, 0, 100);
            if (!game_options.tunes() && audio_device != 0) {  // 0x0F420
                SDL_LockAudioDevice(audio_device);
                game_audio.stop_music();
                SDL_UnlockAudioDevice(audio_device);
            }
            if (!options_path.empty() && !ui::save_options(options_path, game_options))
                std::printf("options: can't write %s\n", options_path.c_str());
        };
        const auto save_settings_now = [&]() {
            // Headless runs (--screenshot) never write the player's settings.
            if (!settings_path.empty() && screenshot_path.empty() && !ui::save_settings(settings_path, settings))
                std::printf("settings: can't write %s\n", settings_path.c_str());
        };
        // Gaius's settings take effect at once.
        const auto apply_settings = [&]() {
            if (screenshot_path.empty()) window.set_mode(window_mode_of(settings.window_mode));
            window.set_vsync(settings.frame_cap == 0);
            metrics = toolbar_metrics();
            const int bar_page = toolbar.bar_page();
            toolbar = ui::Toolbar(kBuildTools, kBuildToolCount, metrics, kLogicalW, kLogicalH, have_icons);
            if (toolbar.original_bar()) toolbar.set_bar_page(bar_page);
            else toolbar.show_command(kBuildTools[tool_index]);
            if (!toolbar.original_bar()) tool_armed = true;
            cam.visible_h = kLogicalH - toolbar.panel().h;
            cam.clamp();
            province_toolbar = ui::Toolbar(kBuildTools, kBuildToolCount, metrics, kLogicalW, kLogicalH, have_icons);
            if (province_toolbar.original_bar()) province_toolbar.set_bar_page(ui::kBarProvincePage);
            pcam.visible_h = kLogicalH - (province_orig() ? province_toolbar.panel().h : province_bar.frame.h);
            pcam.clamp();
            for (const ui::Catalog& c : languages)
                if (c.code == settings.language) ui::set_catalog(c);
            if (audio_device != 0) {
                SDL_LockAudioDevice(audio_device);
                game_audio.set_volumes(settings.music_volume, settings.effects_volume);
                SDL_UnlockAudioDevice(audio_device);
            }
            save_settings_now();
        };
        // The Settings screen's buttons and arrows (apps/viewer/settings_page.hpp).
        const auto on_settings_action = [&](int action) {
            using Confirm = viewer::SettingsView::Confirm;
            if (action >= viewer::kActionSettingsTab && action < viewer::kActionSettingsTab + viewer::kSettingsTabCount) {
                settings_view.tab = static_cast<viewer::SettingsTab>(action - viewer::kActionSettingsTab);
                settings_view.capturing = -1;
                platform::cancel_capture();
                return;
            }
            switch (action) {
                case viewer::kActionResume:  // 0x0F0CC
                    screen = settings_return;
                    return;
                case viewer::kActionCheatFunds: {
                    // Gaius's own cheat (the original has none for money): 1000 Dn, never past the treasury's cap.
                    if (settings_return == Screen::Start) return;
                    const int funds = model::global_word(state, systems::economy::kFunds);
                    model::set_global_word(state, systems::economy::kFunds,
                                           std::min(funds + viewer::kCheatFunds, systems::economy::kFundsCap));
                    systems::economy::clamp_funds(state);
                    return;
                }
                case viewer::kActionPause:  // 0x0F01E: the view without steps until a click or T
                    screen = settings_return;
                    time_running = false;
                    pause_until_click = true;
                    return;
                case viewer::kActionSettingsLoad:
                case viewer::kActionSettingsSave:
                    // 0x0EE07 / 0x0EE93: the original's file dialog (0x0C558);
                    // Gaius's slot page stands in for it.
                    files_return = Screen::Settings;
                    files_saving = action == viewer::kActionSettingsSave;
                    files_recover = false;
                    refresh_slots();
                    screen = Screen::Files;
                    return;
                case viewer::kActionRestart: settings_view.confirm = Confirm::Restart; return;  // 0x0F43F
                case viewer::kActionExit: settings_view.confirm = Confirm::Exit; return;        // 0x0ED2C
                case viewer::kActionYes:
                    if (settings_view.confirm == Confirm::Restart) {
                        screen = Screen::Start;
                        time_running = false;
                    } else if (settings_view.confirm == Confirm::Exit) {
                        running = false;
                    }
                    settings_view.confirm = Confirm::None;
                    return;
                case viewer::kActionNo: settings_view.confirm = Confirm::None; return;
                case viewer::kActionResetControls:
                    platform::reset_bindings();
                    viewer::store_bindings(settings);
                    save_settings_now();
                    return;
                case viewer::kActionControllerHelp:  // Settings > Keys: the controller page again
                    notice_return = Screen::Settings;
                    notice_is_pad_hints = true;
                    notice_manual = true;
                    screen = Screen::Notice;
                    return;
                case viewer::kActionImportGame: platform::import_game_folder(); return;
                case viewer::kActionFindGame: platform::search_device_for_game(); return;
                case viewer::kActionExportSaves:
                    // A zip of the saves folder, put where the player chooses (Android's "save as" page).
                    if (!platform::export_saves(saves_dir().string())) show_toast(ui::tr("No saves to export"));
                    return;
                case viewer::kActionRescanGame: return;  // the page looks each time it's drawn
                default: break;
            }
            bool messages_on = model::global_word(state, 0x6C78) != 0;
            int capture = -1;
            const ui::GameOptions before = game_options;
            const bool tutorial_before = settings.tutorial;
            if (viewer::adjust_setting(action, settings, game_options, messages_on, languages, &capture)) {
                model::set_global_word(state, 0x6C78, messages_on ? 1 : 0);
                if (game_options.words != before.words) options_changed();
                if (settings.tutorial && !tutorial_before) {  // switched on again: from its first page
                    tutorial_page_seen = tutorial_forum_visited = false;
                    tutorial_due = 0;
                }
                apply_settings();
            } else if (capture >= 0) {
                settings_view.capturing = capture;
                platform::capture_binding(platform::kBindable[capture / 2], capture % 2 != 0);
            }
        };
        const auto on_button = [&](int key, int index) {
            namespace forum = systems::forum;
            if (key == 300) {
                // The start screen's buttons (DS:0x1472): the arrows, the name dialog, Load, and OK, which shows
                // pressed for nine frames before the game begins (headless: at once); then Gaius's two.
                static constexpr int kArrowActions[4] = {viewer::kActionFundingDown, viewer::kActionFundingUp,
                                                         viewer::kActionDifficultyDown, viewer::kActionDifficultyUp};
                if (index >= ui::kStartFundingDown && index <= ui::kStartDifficultyUp) apply_page_action(kArrowActions[index]);
                if (index == ui::kStartChooseName) apply_page_action(viewer::kActionChooseName);
                if (index == ui::kStartLoad) apply_page_action(viewer::kActionOpenLoad);
                if (index == ui::kStartOk && start_ok_frames == 0) {
                    if (screenshot_path.empty())
                        start_ok_frames = ui::kStartOkFrames;
                    else
                        apply_page_action(viewer::kActionBegin);
                }
                if (index == ui::kStartTutorial) apply_page_action(viewer::kActionTutorialToggle);
                if (index == ui::kStartSettings) switch_to(4);
                return;
            }
            if (key == 1) {
                // DS:0x0404 (0x0E7AE-0x0E7E4).
                forum::adjust(state, index < 2 ? forum::Control::PopulationTax : forum::Control::IndustrialTax,
                              index % 2 == 0 ? 1 : -1);
            } else if (key == 2) {
                // DS:0x0494: welfare, a block whose handler returns, the duties.
                if (index < 2) forum::adjust(state, forum::Control::Welfare, index == 0 ? 1 : -1);
                if (index >= 3) {
                    const auto duty = static_cast<forum::Duty>((index - 3) / 2);
                    if ((index - 3) % 2 == 0)
                        forum::raise_duty(state, duty);
                    else
                        forum::lower_duty(state, duty);
                }
            } else if (key == 3) {
                // DS:0x0094.
                if (index == 0) forum::next_cohort(state);
                if (index == 1) forum::toggle_mobilized(state);
                if (index == 2) forum::previous_cohort(state);
                if (index == 3 || index == 4) forum::adjust(state, forum::Control::ArmyWages, index == 3 ? 1 : -1);
                if (index == 5 || index == 6) forum::adjust(state, forum::Control::Conscription, index == 5 ? 1 : -1);
            } else if (key == 200) {
                // DS:0x0444: the name, the requirements, the map, the salary, the donation.
                if (index == 0 && have_name_art) {
                    open_name_entry(governor_name);
                    name_return_to_forum = true;
                }
                if (index == 1) governor_dialog = ui::GovernorDialog::Requirements;
                if (index == 2 && have_empire_map && have_icons) {
                    empire_return = Screen::Forum;
                    screen = Screen::EmpireMap;
                }
                if (index == 3) governor_dialog = ui::GovernorDialog::Salary;
                if (index == 4) governor_dialog = ui::GovernorDialog::Donation;
            } else if (key > 200) {
                // DS:0x0144 / 0x0124.
                forum::adjust(state,
                              governor_dialog == ui::GovernorDialog::Salary ? forum::Control::Salary
                                                                            : forum::Control::Donation,
                              index == 0 ? 1 : -1);
            }
        };
        // A headless click on a button: held for a frame, then let go.
        const auto press_button_now = [&](int lx, int ly) {
            const int key = buttons_key();
            active_buttons = buttons_for(key);
            active_buttons_key = key;
            ui::ButtonTracker tracker;
            ui::Pointer p{lx, ly, true, false};
            int fired = ui::process_buttons(active_buttons, tracker, p);
            if (fired >= 0) on_button(key, fired);
            if (buttons_key() == key) {
                p.left_held = false;
                p.left_released = true;
                fired = ui::process_buttons(active_buttons, tracker, p);
                if (fired >= 0) on_button(key, fired);
            }
            active_buttons_key = -1;  // rebuilt on the next frame
        };

        // The Cohort 2 hand-over (0x2236D-0x223DD, then "csr.exe cohort",
        // findings section 44): the battle into its words, the game saved as
        // csr0.dat and cohort.csr naming it, both in the game's folder where
        // cohort.exe looks; the command runs; then the save cohort.csr names
        // is loaded and the result taken back (0x23272).
        const auto run_cohort2 = [&]() {
            namespace battle = systems::battle;
            battle::hand_over(state, battle_screen.cohort, battle_screen.army);
            const fs::path dir = game_dir;
            try {
                formats::save::write(model::serialize(state), (dir / battle::kHandoverSaveName).string());
                if (!battle::write_handover_file((dir / "cohort.csr").string()))
                    throw std::runtime_error("can't write cohort.csr");
                std::printf("Cohort 2: running %s\n", cohort_command.c_str());
                std::fflush(stdout);
                const int status = std::system(cohort_command.c_str());
                std::printf("Cohort 2: finished (%d)\n", status);
                std::string name = battle::read_handover_file((dir / "cohort.csr").string());
                if (name.empty()) name = battle::kHandoverSaveName;
                state = model::load(formats::save::load((dir / name).string()));
                adopt_state();
            } catch (const std::exception& e) {
                std::printf("Cohort 2: %s -- taking the battle back as it was\n", e.what());
            }
            battle::take_back(state);
            screen = battle_return;
            time_running = true;
            city_image_dirty = province_image_dirty = true;
        };

        // Dragging a drag-built command cell by cell (the mouse's SelectMove,
        // a finger's drag): the engine calls its handler for each cell the
        // cursor passes over.
        const auto select_move = [&](int px, int py) {
        // Dragging a drag-built command: the engine calls its
        // handler for each cell the cursor passes over, so step
        // one cell at a time from the last placed cell.
        if (save_mode && screen == Screen::Province) {
            // Clear, Road, Wall and Highway follow the pointer cell by cell.
            const int id = kProvinceCommands[province_command].id;
            if (province_drag_x < 0 || !(id == 35 || id == 36 || id == 37 || id == 42)) return;
            int lx = 0, ly = 0;
            if (!window.window_to_logical(px, py, &lx, &ly) || province_panel_contains(lx, ly))
                return;
            const int tx = static_cast<int>(pcam.x + lx / pcam.zoom) / render::kProvincePx;
            const int ty = static_cast<int>(pcam.y + ly / pcam.zoom) / render::kProvincePx;
            while (province_drag_x != tx || province_drag_y != ty) {
                const int ddx = tx - province_drag_x, ddy = ty - province_drag_y;
                if (std::abs(ddx) >= std::abs(ddy))
                    province_drag_x += ddx > 0 ? 1 : -1;
                else
                    province_drag_y += ddy > 0 ? 1 : -1;
                province_place(id, province_drag_x, province_drag_y, true);
            }
            return;
        }
        if (!save_mode || screen != Screen::City || drag_last_x < 0 || !tool_armed) return;
        const auto tool = kBuildTools[tool_index];
        // Housing is painted too: the original places a building on every cell the held button passes, and a
        // street of plots at a click each was the complaint of the first sessions. Other buildings stay a click each
        // here (a held button dragged over the map would spend hundreds of Dn).
        if (systems::construction::placement_spec(tool).kind != systems::construction::PlacementKind::DragAutoTiled &&
            tool != systems::construction::CommandId::Housing) {
            return;
        }
        int lx = 0, ly = 0;
        if (!window.window_to_logical(px, py, &lx, &ly) || toolbar.contains(lx, ly)) return;
        const int tx = static_cast<int>(cam.x + lx / cam.zoom) / city_cell_px;
        const int ty = static_cast<int>(cam.y + ly / cam.zoom) / city_cell_px;
        while (drag_last_x != tx || drag_last_y != ty) {
            const int ddx = tx - drag_last_x, ddy = ty - drag_last_y;
            if (std::abs(ddx) >= std::abs(ddy)) {
                drag_last_x += ddx > 0 ? 1 : -1;
            } else {
                drag_last_y += ddy > 0 ? 1 : -1;
            }
            if (place_tool(tool, drag_last_x, drag_last_y, true)) city_image_dirty = true;
        }
        return;
        };
        // The original's cancel for a drag-built command, and touch's Undo.
        // 0x0F855 / 0x0D650: the help of the command in hand (DS:0x6D0C; none is command 0), over the city or the
        // province. The original waits in it for a click, so time stands still.
        const auto open_help_for = [&](int command) {
            if (!save_mode || !have_interface_art || !have_sprites || help_command >= 0 ||
                viewer::help_kind(command) == 0)
                return false;
            help_command = command;
            help_resume = time_running;
            time_running = false;
            return true;
        };
        const auto open_help = [&]() {
            if (screen == Screen::City)
                open_help_for(tool_armed ? static_cast<int>(kBuildTools[tool_index]) : 0);
            else if (screen == Screen::Province)
                open_help_for(province_armed ? kProvinceCommands[province_command].id : 0);
        };
        const auto close_help = [&]() {
            help_command = -1;
            if (help_resume) time_running = true;
            help_resume = false;
        };
        const auto cancel_drag = [&]() {
        // The original's drag-cancel gesture (see DragUndoCell's
        // comment): put back every cell this drag touched and
        // refund what it cost. Does nothing outside an active
        // drag-built placement.
        if (!save_mode || drag_undo.empty()) return;
        for (const auto& u : drag_undo) {
            state.city.tile[u.y][u.x] = u.tile;
            state.city.operational_state[u.y][u.x] = u.op_state;
        }
        systems::economy::refund(state, drag_refund);
        std::printf("drag cancelled: refunded %d Dn\n", drag_refund);
        drag_undo.clear();
        drag_refund = 0;
        drag_last_x = drag_last_y = -1;
        city_image_dirty = true;
        return;
        };
        // Touch (platform/input.hpp): a one-finger drag builds with a road-like
        // tool and pans otherwise; after a built drag, an Undo button stands
        // in for the right button.
        bool touch_building = false;
        bool touch_undo = false;
        const auto drag_tool_here = [&]() {
            if (screen == Screen::City)
                return tool_armed && (systems::construction::placement_spec(kBuildTools[tool_index]).kind ==
                                          systems::construction::PlacementKind::DragAutoTiled ||
                                      kBuildTools[tool_index] == systems::construction::CommandId::Housing);
            if (screen == Screen::Province) {
                const int id = kProvinceCommands[province_command].id;
                return id == 35 || id == 36 || id == 37 || id == 42;
            }
            return false;
        };
        // One handler for "the primary action happened at this logical
        // point", shared by the real input path and --test-click. The
        // toolbar gets first refusal: a click on the panel selects a tool
        // and must NOT also fall through to the map underneath it.
        const auto go_to_message = [&]() {
            const systems::messages::Message m = sim.messages.current;
            sim.messages.timer = 0;
            sim.messages.current.place = systems::messages::Place::None;
            if (m.place == systems::messages::Place::City) {
                screen = Screen::City;
                cam.x = (m.x - 10) * city_cell_px;
                cam.y = (m.y - 5) * city_cell_px;
                cam.clamp();
                city_view_from_save = false;
            } else {
                screen = Screen::Province;
                pcam.x = (m.x - 10) * render::kProvincePx;
                pcam.y = (m.y - 5) * render::kProvincePx;
                pcam.clamp();
                province_view_from_save = false;
                province_image_dirty = true;
            }
            if (toolbar.original_bar()) toolbar.set_bar_page(0);
            tool_armed = false;
            province_armed = false;
            order_cohort = patrol_x = patrol_y = -1;
            city_image_dirty = true;
        };
        // A finger's slack, in pixels of the 320 x 200 picture.
        constexpr int kFingerSlop = 8;
        // A toast's line is 12 rows high: a finger gets six more on each side of it.
        const auto toast_hit = [&](int lx, int ly) {
            const int slack = has_touch ? 6 : 0;
            return ui::Rect{toast_box.x, toast_box.y - slack, toast_box.w, toast_box.h + 2 * slack}.contains(lx, ly);
        };
        auto handle_select_logical = [&](int lx, int ly, bool synthetic) {
            if (!save_mode) return;
            if (select_is_touch && buttons_key() >= 0)
                ui::snap_to_button(buttons_for(buttons_key()), kFingerSlop, lx, ly);
            if (pause_until_click) {
                pause_until_click = false;  // 0x0F070: a click ends the pause
                time_running = true;
                return;
            }
            touch_undo = false;
            drag_last_x = drag_last_y = -1;
            province_drag_x = province_drag_y = -1;
            drag_undo.clear();
            drag_refund = 0;
            if (const std::string goal = tutorial_goal_text(); !goal.empty() && tutorial_goal_box(goal).contains(lx, ly)) {
                open_tutorial_page();  // the step's page again
                return;
            }
            if (buttons_key() >= 0 && ui::button_at(buttons_for(buttons_key()), lx, ly) >= 0) {
                // The screen's buttons answer the mouse once a frame (the
                // per-frame pass below); a headless --test-click presses and
                // lets go at once.
                if (synthetic) press_button_now(lx, ly);
                return;
            }
            if (original_start_screen()) return;  // the original's start screen answers only its buttons
            if (original_forum_screen() && governor_dialog != ui::GovernorDialog::None) {
                // Any other click ends a governor dialog (the original ends
                // it on a right-click).
                close_governor_dialog();
                return;
            }
            if (original_forum_screen()) {
                // The original's advisor screens: a click that isn't a button
                // goes back to the Forum picture (the original leaves on a
                // right-click).
                if (forum_tab == viewer::kRatings) {
                    // 0x0CF12: a click among the columns asks for advice.
                    if (ly >= systems::forum::kRatingHintTop && ly < systems::forum::kRatingHintBottom) {
                        hint_cycle = systems::forum::next_hint_cycle(hint_cycle);
                        rating_hint = systems::forum::rating_hint(state, lx, hint_cycle, sim.linked_towns,
                                                                  sim.random.walk);
                        hint_frames = systems::forum::kRatingHintFrames;
                        return;
                    }
                }
                screen = have_forum_picture ? Screen::ForumHall : Screen::City;
                return;
            }
            if (screen == Screen::News) {
                leave_news();  // 0x09AFD waits for a click
                return;
            }
            if (screen == Screen::Choice && choice_overlay()) {
                const int item = viewer::type_menu_item(lx, ly);
                if (item >= 0) choose_type(viewer::kActionChoice + item);
                // A finger has no right button: a tap beside the menu calls it off.
                else if (select_is_touch && !viewer::type_menu_contains(lx, ly)) choose_type(viewer::kActionBack);
                return;
            }
            if (screen == Screen::Notice && have_interface_art && !hints_notice()) {
                apply_page_action(viewer::kActionContinue);  // 0x084B1 waits for a click
                return;
            }
            if (page_screen()) {
                const ui::Page page = current_page();
                const ui::PanelLayout lay = ui::layout(page, page_metrics, kLogicalW, kLogicalH);
                const int action = select_is_touch ? ui::hit_test_near(page, lay, lx, ly, kFingerSlop)
                                                   : ui::hit_test(page, lay, lx, ly);
                if (action >= 0) {
                    if (screen == Screen::Settings) {
                        on_settings_action(action);
                    } else if (screen == Screen::Choice) {
                        choose_type(action);
                    } else {
                        apply_page_action(action);
                    }
                }
                return;
            }
            if (screen == Screen::EmpireMap) {
                screen = empire_return;  // 0x0D174 waits for a click
                return;
            }
            if (screen == Screen::NameEntry) {
                if (ui::name_ok_hit(lx, ly)) {
                    finish_name_entry(false);  // Gaius's OK, as Enter
                    return;
                }
                ui::name_click(name_entry, lx, ly);
                return;
            }
            if (screen == Screen::Battle && have_battle_art && battle_screen.cohort2 != ui::Cohort2Offer::None) {
                if (ui::answer_cohort2(battle_screen, lx, ly, false) == ui::Cohort2Answer::Accepted)
                    run_cohort2();
                return;
            }
            if (screen == Screen::Battle && have_battle_art) {
                // 0x2250F's buttons, or the retreat dialog's; anything else
                // cuts a message short.
                if (battle_screen.confirming_retreat) {
                    ui::answer_retreat(battle_screen, state, battle_art, lx, ly);
                } else if (const int button = ui::button_at(battle_screen, lx, ly); button == ui::kRetreatButton) {
                    battle_screen.confirming_retreat = true;
                } else if (button >= 0) {
                    ui::play_round(battle_screen, state, battle_art, static_cast<systems::battle::Tactic>(button),
                                   sim.random);
                } else {
                    battle_clicked = true;
                }
                city_image_dirty = province_image_dirty = true;
                return;
            }
            if (const int tab = ((screen == Screen::City && toolbar.original_bar()) || (screen == Screen::Province && province_orig()))
                                    ? -1
                                    : strip_hit(lx, ly);
                tab >= 0) {
                switch_to(tab);
                return;
            }
            if (toast_live() && toast_place && (screen == Screen::City || screen == Screen::Province) &&
                toast_hit(lx, ly) && toast_city) {
                screen = Screen::City;
                cam.x = (toast_x - 10) * city_cell_px;
                cam.y = (toast_y - 5) * city_cell_px;
                cam.clamp();
                city_view_from_save = false;
                if (toolbar.original_bar()) toolbar.set_bar_page(0);
                tool_armed = false;
                city_image_dirty = true;
                toast_until = 0;
                toast_game_frames = 0;
                return;
            }
            if (toast_live() && toast_place && (screen == Screen::City || screen == Screen::Province) &&
                toast_hit(lx, ly)) {
                screen = Screen::Province;
                pcam.x = (toast_x - 10) * render::kProvincePx;
                pcam.y = (toast_y - 5) * render::kProvincePx;
                pcam.clamp();
                province_view_from_save = false;  // the save's scroll is not put back over it
                highway_was_in_hand = true;       // nor the junction's view, the Highway still in hand
                tool_armed = false;               // the province command stays: the news is often a gap to mend
                order_cohort = patrol_x = patrol_y = -1;
                province_image_dirty = true;
                toast_until = 0;
                toast_game_frames = 0;
                return;
            }
            if (message_visible() && message_box().contains(lx, ly)) {
                // A finger has no right button: its tap on a message with a place goes there.
                if (select_is_touch && sim.messages.current.place != systems::messages::Place::None) {
                    go_to_message();
                    return;
                }
                // 0x0F93A, the left button's release over the box (x < 256, y < 48): the message goes on the next
                // frame (DS:0x6C7A = 1) and forgets its place (DS:0x6C72 = 0). Going there is the right button's.
                sim.messages.timer = 1;
                sim.messages.current.place = systems::messages::Place::None;
                return;
            }
            if ((screen == Screen::City || screen == Screen::Province) && sim.year_banner > 0 && lx >= 256 && ly < 64) {
                // 0x0F95E: the same release over the new year's banner (x >= 256, y < 64) ends it (DS:0x6C7C = 1).
                sim.year_banner = 1;
                return;
            }
            if (screen == Screen::ForumHall && hall_bar.frame.contains(lx, ly)) {
                if (!hall_bar.buttons.empty() && hall_bar.buttons[0].contains(lx, ly)) switch_to(0);
                return;  // the rest of the bar: nothing, not the figure painted behind it
            }
            if (screen == Screen::ForumHall) {
                // 0x0DF57: the figure under the click opens its advisor
                // (findings section 34.2). Those Gaius has no page for say so.
                const int region = forum_clicks.region_at(lx, ly);
                // The statue opens after "c" then "B" (0x0DF9B reads the key
                // words 2EF9:0031 and 2EF9:002F), or with --cheats.
                const bool statue_keys = key_prev == 'c' && key_last == 'B';
                const int tab = region == 1   ? (cheats || statue_keys ? viewer::kStatue : -1)
                                : region == 2 ? viewer::kGovernor
                                : region == 3 ? viewer::kLegion
                                : region == 4 ? viewer::kHistory
                                : region == 5 ? viewer::kTreasurer
                                : region == 6 ? viewer::kRatings
                                : region == 7 ? viewer::kTribune
                                : region == 8 ? viewer::kIndustry
                                              : -1;
                if (tab >= 0) {
                    forum_tab = static_cast<viewer::ForumTab>(tab);
                    rating_hint = 0;
                    governor_dialog = ui::GovernorDialog::None;
                    if (forum_tab == viewer::kIndustry) systems::forum::open_industry_report(state);
                    screen = Screen::Forum;
                }
                return;
            }
            if (screen == Screen::Maps && have_maps_art) {
                // DS:0x0704's buttons, or a click on the map (0x0DCB4), which
                // takes the city view there.
                bool toggle_city = false;
                int map_x = 0, map_y = 0;
                if (ui::maps_button_at(lx, ly, toggle_city, map_mode)) {
                    if (toggle_city) map_shows_city = !map_shows_city;
                } else if (ui::maps_cell_at(lx, ly, map_x, map_y)) {
                    screen = Screen::City;
                    cam.x = (map_x - 10) * city_cell_px;
                    cam.y = (map_y - 5) * city_cell_px;
                    cam.clamp();
                }
                return;
            }
            if (screen == Screen::Maps) {
                for (size_t i = 0; i < overlay_bar.buttons.size(); ++i) {
                    if (overlay_bar.buttons[i].contains(lx, ly)) overlay = static_cast<int>(i);
                }
                return;
            }
            if (screen == Screen::Province) {
                if (province_orig()) {
                    // The original's bar: back to the city, the Forum, then the province commands.
                    if (const int hit = province_toolbar.hit_test(lx, ly); hit >= 0) {
                        const ui::BarButton button = province_toolbar.entry(hit);
                        play_effect(0);  // 0x0FFA5
                        if (button.kind == ui::BarKind::Back) {
                            switch_to(0);
                            return;
                        }
                        if (button.kind == ui::BarKind::Go) {
                            switch_to(3);
                            return;
                        }
                        for (int i = 0; i < kProvinceCommandCount; ++i)
                            if (kProvinceCommands[i].id == button.province) province_command = i;
                        province_armed = true;
                        order_cohort = patrol_x = patrol_y = -1;
                        std::printf("province command: %s\n", kProvinceCommands[province_command].label);
                        return;
                    }
                } else {
                    for (size_t i = 0; i < province_bar.buttons.size(); ++i) {
                        if (province_bar.buttons[i].contains(lx, ly)) {
                            province_command = static_cast<int>(i);
                            province_armed = true;
                            order_cohort = patrol_x = patrol_y = -1;
                            std::printf("province command: %s\n", kProvinceCommands[i].label);
                            play_effect(0);  // 0x0FFA5
                            return;
                        }
                    }
                }
                if (province_panel_contains(lx, ly)) return;
                if (province_orig() && have_interface_art && !message_visible() && sim.year_banner <= 0 && lx < 42 && ly < 42 &&
                    !junction_under_minimap()) {
                    // The minimap (one pixel a cell): Gaius takes the view there, centred.
                    pcam.x = (std::min(lx, 39) - 10) * render::kProvincePx;
                    pcam.y = (std::min(ly, 39) - 5) * render::kProvincePx;
                    pcam.clamp();
                    province_image_dirty = true;
                    return;
                }
                if (!province_armed) return;  // command mode: the map does nothing until a command is chosen
                province_px = static_cast<int>(pcam.x + lx / pcam.zoom);
                province_py = static_cast<int>(pcam.y + ly / pcam.zoom);
                province_click(province_px / render::kProvincePx, province_py / render::kProvincePx);
                province_px = province_py = -1;
                return;
            }
            if (toolbar.original_bar() && have_interface_art && screen == Screen::City && !message_visible() &&
                sim.year_banner <= 0 && lx < 27 && ly < 27) {
                // The minimap (one pixel a block of 4 x 4 cells): the view goes there, and nothing is built under it.
                cam.x = (std::clamp(lx - 1, 0, 24) * 4 + 2 - 10) * city_cell_px;
                cam.y = (std::clamp(ly - 1, 0, 24) * 4 + 2 - 5) * city_cell_px;
                cam.clamp();
                return;
            }
            int hit = toolbar.hit_test(lx, ly);
            if (hit == ui::kPreviousPage || hit == ui::kNextPage) {
                toolbar.turn_page(hit == ui::kNextPage ? 1 : -1);
                return;
            }
            if (hit >= 0) {
                const ui::BarButton button = toolbar.entry(hit);
                switch (button.kind) {
                    case ui::BarKind::Page:  // 0x26, 0x27: another page of the bar, and no command
                        toolbar.set_bar_page(button.page);
                        tool_armed = false;
                        play_effect(0);
                        return;
                    case ui::BarKind::Back:  // command 1, the main bar
                        toolbar.set_bar_page(0);
                        tool_armed = false;
                        play_effect(0);
                        return;
                    case ui::BarKind::Go:
                        play_effect(0);
                        switch_to(button.command == systems::construction::CommandId::GoToProvince ? 1
                                  : button.command == systems::construction::CommandId::Maps       ? 2
                                                                                                   : 3);
                        return;
                    case ui::BarKind::Files:
                        play_effect(0);
                        switch_to(4);
                        return;
                    case ui::BarKind::Tool:
                    case ui::BarKind::Province: break;
                }
                if (!button.available) {
                    std::printf("tool: %s isn't in Gaius yet\n", systems::construction::command_name(button.command));
                    return;
                }
                if (button.command == systems::construction::CommandId::Forum ||
                    button.command == systems::construction::CommandId::Workshop) {
                    // 0x1770D / 0x17931: the type menu opens, unless the limit of 30 is reached (then the button does nothing).
                    namespace msg = systems::messages;
                    const bool forum = button.command == systems::construction::CommandId::Forum;
                    if (model::global_word(state, forum ? 0x6CA0 : 0x6C9E) >= 30) {
                        sim.messages.post(msg::plain(forum ? msg::Id::NoForum : msg::Id::NoFactory));
                        return;
                    }
                    choice_forum = forum;
                    choice_time = time_running;
                    time_running = false;
                    screen = Screen::Choice;
                    play_effect(0);
                    return;
                }
                int picked = -1;
                for (int k = 0; k < kBuildToolCount; ++k)
                    if (kBuildTools[k] == button.command) picked = k;
                if (picked < 0) return;
                if (tool_armed && picked == tool_index && cycle_variant()) return;  // tapping the selected button again
                tool_index = picked;
                tool_armed = tool_remembered = true;
                touch_preview_x = touch_preview_y = -1;
                std::printf("tool: %s\n", systems::construction::command_name(kBuildTools[tool_index]));
                play_effect(0);  // 0x0FFA5
                return;
            }
            if (toolbar.contains(lx, ly)) return;  // panel background, not a button
            if (!tool_armed) return;               // no command chosen: the map does nothing

            int cell_x = static_cast<int>(cam.x + lx / cam.zoom) / city_cell_px;
            int cell_y = static_cast<int>(cam.y + ly / cam.zoom) / city_cell_px;
            auto tool = kBuildTools[tool_index];
            const auto spec = systems::construction::placement_spec(tool);
            if (select_is_touch) {
                // A finger cannot hover: the first tap shows what would be built there and what it costs (the ghost a
                // pointer draws), and a tap on that building builds it. A tap elsewhere moves the preview.
                using Kind = systems::construction::PlacementKind;
                const bool sized = spec.kind == Kind::MultiCell || spec.kind == Kind::VariantSelected;
                const int w = sized ? std::max(1, spec.width) : 1, h = sized ? std::max(1, spec.height) : 1;
                // The building as drawn, and a little round it, confirms: a cell is small under a finger.
                const auto on_screen = [&](int cell, double from) {
                    return static_cast<int>((cell * city_cell_px - from) * cam.zoom);
                };
                const bool on_preview =
                    touch_preview_x >= 0 && touch_preview_tool == tool_index &&
                    ui::confirm_hit(ui::Rect{on_screen(touch_preview_x, cam.x), on_screen(touch_preview_y, cam.y),
                                             static_cast<int>(w * city_cell_px * cam.zoom),
                                             static_cast<int>(h * city_cell_px * cam.zoom)},
                                    lx, ly, 5);
                if (!on_preview) {
                    // Centred on the finger: a footprint hung from its corner spread down and right onto the road.
                    touch_preview_x = std::max(0, cell_x - (w - 1) / 2);
                    touch_preview_y = std::max(0, cell_y - (h - 1) / 2);
                    touch_preview_tool = tool_index;
                    std::printf("preview %s at (%d,%d)\n", systems::construction::command_name(tool), cell_x, cell_y);
                    return;
                }
                cell_x = touch_preview_x;
                cell_y = touch_preview_y;
            }
            touch_preview_x = touch_preview_y = -1;
            bool ok = place_tool(tool, cell_x, cell_y);
            if (ok) city_image_dirty = true;
            drag_last_x = cell_x;
            drag_last_y = cell_y;
            std::printf("place %s at (%d,%d): %s\n", systems::construction::command_name(tool), cell_x, cell_y,
                        ok ? "OK" : "rejected (terrain not buildable / off grid)");
            // A road, wall, plaza or clearing laid by touch puts the tool away, so the next finger that lands scrolls
            // instead of laying more of it.
            if (select_is_touch && spec.kind == systems::construction::PlacementKind::DragAutoTiled) tool_armed = false;
        };

        if (save_mode && test_message > 0) {
            const auto id = static_cast<systems::messages::Id>(test_message);
            sim.messages.post(systems::messages::at(id, systems::messages::Place::City, 50, 50));
            if (model::global_word(state, 0x6C78) == 0) model::set_global_word(state, 0x6C78, 1);
        }
        if (save_mode && test_year_banner) sim.year_banner = 80;
        if (save_mode && (test_arrival == 1 || test_arrival == 2) && have_empire_map && have_icons && have_interface_art) {
            arrival_stage = test_arrival;
            arrival_until = SDL_GetTicks() + 600000;
            screen = Screen::Arrival;
            time_running = false;
        }
        if (save_mode && have_interface_art && have_sprites && viewer::help_kind(test_help) != 0) help_command = test_help;
        if (save_mode && test_promotion) {
            model::set_global_word(state, 0x6CA4, (model::global_word(state, 0x6CA6) + 1) % 50);
            sim.on_promotion(state, false);
        }
        if (save_mode && test_battle) {
            // A five-strong army on the first Cohort's cell, in the first free slot.
            int cohort = -1, army = -1;
            for (int i = 0; i < model::kActorCount; ++i) {
                const model::Actor& a = state.objects[static_cast<size_t>(i)];
                if (a.active() != 0 && a.type() == systems::province::kCohortType && cohort < 0) cohort = i;
                if (a.active() == 0 && army < 0) army = i;
            }
            if (cohort >= 0 && army >= 0) {
                model::Actor& a = state.objects[static_cast<size_t>(army)];
                a.raw = state.objects[static_cast<size_t>(cohort)].raw;
                a.raw[0x07] = systems::province::kArmyType;
                a.raw[0x08] = static_cast<uint8_t>(army);
                a.raw[0x09] = 0;
                a.raw[systems::battle::kArmySize] = 5;
                a.raw[0x31] = systems::province::kLinger;
                sim.on_battle(state, cohort, army);
            } else {
                std::printf("--test-battle: no Cohort or no free slot\n");
            }
        }
        for (const auto& c : test_clicks) {
            std::printf("--test-click (%d,%d): ", c.x, c.y);
            handle_select_logical(c.x, c.y, true);
        }
        if (test_hover_x >= 0) {
            pointer_lx = test_hover_x;
            pointer_ly = test_hover_y;
            hovered = screen == Screen::City ? toolbar.hit_test(pointer_lx, pointer_ly) : -1;
            province_hover = screen == Screen::Province && province_orig() ? province_toolbar.hit_test(pointer_lx, pointer_ly) : -1;
        }
        if (save_mode && test_notice_kind > 0 && sim.on_notice) sim.on_notice(test_notice_kind, test_notice_topic, test_notice_alt != 0);
        for (int action : test_actions) {
            std::printf("--test-action %d\n", action);
            if (save_mode && screen == Screen::Settings) {
                on_settings_action(action);
            } else if (save_mode && screen == Screen::Choice) {
                choose_type(action);
            } else if (save_mode && (page_screen() || original_start_screen())) {
                apply_page_action(action);
            }
        }

        // The touch hints, once, on a touch screen.
        if (save_mode && has_touch && !settings.touch_hints_seen && screenshot_path.empty()) {
            notice_return = screen;
            notice_is_hints = true;
            screen = Screen::Notice;
            time_running = false;
        } else if (save_mode && platform::gamepad_connected() && !settings.pad_hints_seen && screenshot_path.empty()) {
            // A gamepad and no touch screen: the controller page, once.
            notice_return = screen;
            notice_is_pad_hints = true;
            screen = Screen::Notice;
            time_running = false;
        }

        Uint32 last_step_ms = SDL_GetTicks();
        Uint32 last_pad_ms = SDL_GetTicks();
        Uint32 last_scroll_ms = SDL_GetTicks();
        Uint32 edge_since = 0;  // when the pointer reached the window's edge, 0 while it is not there
        Uint32 last_frame_ms = SDL_GetTicks();
        Uint32 last_capture_ms = 0;          // --capture-dir: when the last picture was written
        std::vector<uint8_t> last_capture;   // ... and what it showed
        int capture_count = 0;
        if (!capture_dir.empty()) {
            std::error_code capture_error;
            fs::create_directories(capture_dir, capture_error);
            std::printf("capture: a picture every %.1f s into %s\n", capture_every, capture_dir.c_str());
        }
        double pad_pointer_x = 0, pad_pointer_y = 0;
        bool pad_pointer_moved = false;
        bool click_latched = false;  // a left press this frame, even if the button is up again by the time it is polled
        // Touch (ui/touch_hud.hpp): the buttons beside the picture, as drawn last frame, and a finger held still.
        ui::HudLayout hud;
        ui::LongPress long_press;
        bool long_swallow = false;  // the held finger has done its work: what it does until it lifts is nothing
        bool hud_drag = false;      // a finger that went down on a button and slid: no map scroll
        std::vector<uint8_t> hud_stone;
        if (has_touch && have_interface_art) {
            formats::IndexedImage canvas = ui::blank_canvas();
            ui::draw_panel(canvas, interface_art, 0, 0, 2, 2);
            std::vector<uint8_t> whole;
            ui::canvas_to_rgb(canvas, interface_art.palette, whole);
            for (int y = 0; y < ui::kHudPicturePx; ++y)
                hud_stone.insert(hud_stone.end(), whole.begin() + y * canvas.width * 3,
                                 whole.begin() + (y * canvas.width + ui::kHudPicturePx) * 3);
        }
        // Where a finger has been held: a bar button's help, or the name of what is on the map. False: nothing there,
        // and the finger's lift is an ordinary tap.
        const auto held_finger = [&](int px, int py) {
            if (!save_mode || help_command >= 0 || ui::hud_hit(hud, px, py) >= 0) return false;
            int lx = 0, ly = 0;
            if (!window.window_to_logical(px, py, &lx, &ly)) return false;
            if (screen != Screen::City && screen != Screen::Province) return false;
            const bool city = screen == Screen::City;
            const ui::Toolbar& bar = city ? toolbar : province_toolbar;
            const bool original = city ? toolbar.original_bar() : province_orig();
            if (original ? bar.contains(lx, ly) : city ? toolbar.contains(lx, ly) : province_panel_contains(lx, ly)) {
                const int hit = !city && !original ? -1 : bar.hit_test(lx, ly);
                if (hit < 0) return false;
                if (!open_help_for(bar.plaque_id(hit))) show_toast(ui::tr(bar.label(hit)));
                return true;
            }
            if (message_visible() && message_box().contains(lx, ly)) return false;
            const Camera& c = city ? cam : pcam;
            const int cell = city ? city_cell_px : render::kProvincePx;
            const int x = static_cast<int>(c.x + lx / c.zoom) / cell, y = static_cast<int>(c.y + ly / c.zoom) / cell;
            const int w = city ? model::kCityW : systems::province::kMapW;
            const int h = city ? model::kCityH : systems::province::kMapW;
            if (x < 0 || y < 0 || x >= w || y >= h) return false;
            show_toast(ui::tr(city ? viewer::city_tile_name(state.city.tile[y][x])
                                   : viewer::province_tile_name(
                                         state.empire.cells[static_cast<size_t>(y) * systems::province::kMapW + x])),
                       2500);
            return true;
        };
        std::vector<viewer::ScriptStep> test_script;
        size_t test_script_next = 0;
        if (!test_script_path.empty()) {
            test_script = viewer::read_test_script(test_script_path);
            std::printf("--test-script: %zu step(s)\n", test_script.size());
        }
        viewer::ControlChannel control;
        bool control_mouse = false, control_left = false;  // the pointer as --control last put it (window pixels)
        int control_mx = 0, control_my = 0;
        control.dir = control_dir;
        // the steps that wait for the frame's end: (verb, argument)
        std::vector<std::pair<std::string, std::string>> control_end;
        if (control.on()) {
            std::error_code control_error;
            fs::create_directories(control.dir, control_error);
            std::printf("--control: reading %s/cmd.txt\n", control.dir.c_str());
        }
        while (running) {
            SDL_Event event;
            // --control: the next steps, each input step a frame of its own; `run` and `wait` hold the rest back.
            if (control.on()) {
                control.poll();
                if (control.wait_frames > 0) --control.wait_frames;
                control.tick_holds();
                while (control.idle() && control.has_next()) {
                    const std::string line = control.take();
                    std::istringstream ls(line);
                    std::string verb, arg;
                    ls >> verb;
                    std::getline(ls, arg);
                    if (!arg.empty() && arg.front() == ' ') arg.erase(0, 1);
                    if (verb == "run") {
                        control.budget = std::max(0L, std::atol(arg.c_str()));
                        break;
                    }
                    if (verb == "wait") {
                        control.wait_frames = std::max(0, std::atoi(arg.c_str()));
                        break;
                    }
                    if (verb == "hold") {  // hold KEY N: an arrow key held down for N drawn frames (the map scrolls)
                        std::istringstream hs(arg);
                        std::string name;
                        int frames = 0;
                        hs >> name >> frames;
                        const SDL_Scancode code = SDL_GetScancodeFromName(name.c_str());
                        if (code != SDL_SCANCODE_UNKNOWN) control.hold(static_cast<int>(code), std::max(0, frames));
                        control.wait_frames = std::max(0, frames);
                        break;
                    }
                    if (verb == "click") {
                        // A person's click lasts a few frames: down now, up two frames later (the polled buttons and
                        // the type menus see it pressed, as they would under a hand).
                        std::istringstream cs(arg);
                        int cx = 0, cy = 0;
                        cs >> cx >> cy;
                        control.insert_next({"down " + std::to_string(cx) + " " + std::to_string(cy), "wait 2",
                                             "up " + std::to_string(cx) + " " + std::to_string(cy)});
                        continue;
                    }
                    if (verb == "shot" || verb == "state" || verb == "save" || verb == "ack") {
                        control_end.emplace_back(verb, arg);
                        continue;
                    }
                    if (verb == "load") {
                        if (read_state(arg)) {
                            screen = Screen::City;
                            time_running = true;
                        }
                        continue;
                    }
                    std::istringstream one("0 " + line);
                    const std::vector<viewer::ScriptStep> steps = viewer::parse_test_script(one);
                    if (steps.empty()) continue;
                    const viewer::ScriptStep& st = steps.front();
                    if (st.kind == viewer::ScriptStep::Quit) {
                        running = false;
                        break;
                    }
                    if (st.kind == viewer::ScriptStep::Shot || st.kind == viewer::ScriptStep::WinShot) continue;
                    if (st.kind == viewer::ScriptStep::Sleep) {
                        SDL_Delay(static_cast<Uint32>(std::max(0, st.x)));
                        continue;
                    }
                    if (viewer::finger_step(st)) {
                        int fw = 0, fh = 0;
                        window.physical_size(&fw, &fh);
                        for (const SDL_Event& e :
                             viewer::script_events(st, 0, 0, SDL_GetWindowID(window.sdl_window()), fw, fh))
                            SDL_PushEvent(const_cast<SDL_Event*>(&e));
                        break;
                    }
                    int wx = 0, wy = 0;
                    window.logical_to_window(st.x, st.y, &wx, &wy);
                    if (st.kind != viewer::ScriptStep::Key && st.kind != viewer::ScriptStep::Text) {
                        // Told to the polled buttons below, not by moving the system's pointer: a browser does not let
                        // a page do that, and on a desktop it would take the player's own mouse.
                        control_mouse = true;
                        control_mx = wx;
                        control_my = wy;
                    }
                    for (const SDL_Event& e : viewer::script_events(st, wx, wy, SDL_GetWindowID(window.sdl_window())))
                        SDL_PushEvent(const_cast<SDL_Event*>(&e));
                    break;  // one input step a frame, as a person's clicks come
                }
            }
            // --test-script: this frame's steps become SDL events (pictures are taken at the frame's end).
            for (size_t k = test_script_next; k < test_script.size() && test_script[k].frame <= frame_count; ++k) {
                if (k == test_script_next) test_script_next = k + 1;
                const viewer::ScriptStep& st = test_script[k];
                if (st.kind == viewer::ScriptStep::Shot || st.kind == viewer::ScriptStep::WinShot) {
                    test_script_next = k;  // taken below, after this frame is drawn
                    break;
                }
                if (st.kind == viewer::ScriptStep::Sleep) {
                    SDL_Delay(static_cast<Uint32>(std::max(0, st.x)));
                    continue;
                }
                if (st.kind == viewer::ScriptStep::Quit) {
                    running = false;
                    continue;
                }
                if (viewer::finger_step(st)) {  // window pixels: the touch buttons lie outside the picture
                    int fw = 0, fh = 0;
                    window.physical_size(&fw, &fh);
                    for (const SDL_Event& e :
                         viewer::script_events(st, 0, 0, SDL_GetWindowID(window.sdl_window()), fw, fh))
                        SDL_PushEvent(const_cast<SDL_Event*>(&e));
                    continue;
                }
                int wx = 0, wy = 0;
                window.logical_to_window(st.x, st.y, &wx, &wy);
                // The polled interface buttons read SDL's own pointer (SDL_GetMouseState), which pushed events do
                // not move: put it there too. (A script is meant for SDL_VIDEODRIVER=dummy, where nothing else moves.)
                if (st.kind != viewer::ScriptStep::Key && st.kind != viewer::ScriptStep::Text)
                    SDL_WarpMouseInWindow(window.sdl_window(), wx, wy);
                for (const SDL_Event& e : viewer::script_events(st, wx, wy, SDL_GetWindowID(window.sdl_window())))
                    SDL_PushEvent(const_cast<SDL_Event*>(&e));
            }
            while (SDL_PollEvent(&event)) {
                if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT) click_latched = true;
                if (control_mouse && event.button.button == SDL_BUTTON_LEFT &&
                    (event.type == SDL_MOUSEBUTTONDOWN || event.type == SDL_MOUSEBUTTONUP))
                    control_left = event.type == SDL_MOUSEBUTTONDOWN;
                if (event.type == SDL_KEYDOWN) {
                    // 0x3029B: each key read moves the last one to 2EF9:0031.
                    const SDL_Keycode sym = event.key.keysym.sym;
                    char c = 0;
                    if (sym >= SDLK_a && sym <= SDLK_z) {
                        c = static_cast<char>('a' + (sym - SDLK_a));
                        if ((event.key.keysym.mod & KMOD_SHIFT) != 0) c = static_cast<char>(c - 'a' + 'A');
                    } else if (sym >= 32 && sym < 127) {
                        c = static_cast<char>(sym);
                    }
                    key_prev = key_last;
                    key_last = c;
                    if (pause_until_click && (c == 't' || c == 'T')) {
                        pause_until_click = false;  // 0x0F07E: T ends the pause too
                        time_running = true;
                    }
                }
                // Away from the game (alt-tab, another browser tab, a phone's home button): time stops, and runs
                // again when the player is back. Only time that was running stops, so a pause the player chose stays.
                {
                    bool left = false, back = false;
                    if (event.type == SDL_WINDOWEVENT) {
                        left = event.window.event == SDL_WINDOWEVENT_FOCUS_LOST ||
                               event.window.event == SDL_WINDOWEVENT_MINIMIZED ||
                               event.window.event == SDL_WINDOWEVENT_HIDDEN;
                        back = event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED ||
                               event.window.event == SDL_WINDOWEVENT_RESTORED ||
                               event.window.event == SDL_WINDOWEVENT_SHOWN;
                    } else if (event.type == SDL_APP_WILLENTERBACKGROUND) {
                        left = true;
                    } else if (event.type == SDL_APP_DIDENTERFOREGROUND) {
                        back = true;
                    }
                    if (left) write_away_save();
                    if (left && save_mode && settings.pause_unfocused && time_running && screenshot_path.empty() &&
                        !control.on()) {
                        time_running = false;
                        focus_paused = true;
                        std::printf("time: paused (away from the game)\n");
                    }
                    if (back && focus_paused) {
                        focus_paused = false;
                        time_running = true;
                        std::printf("time: running again\n");
                        last_step_ms = SDL_GetTicks();  // no catching up on the time away
                    }
                }
                // The original start screen's keys (Gaius's own; the original has only the mouse there): the arrows
                // move the funding (up is more money) and the skill level, Enter is OK, N names the governor, L loads
                // a game, T turns the tutorial on or off. Escape still opens Settings.
                if (event.type == SDL_KEYDOWN && original_start_screen() && !platform::text_entry() &&
                    start_ok_frames == 0) {
                    const SDL_Keycode sym = event.key.keysym.sym;
                    int button = -1;
                    if (sym == SDLK_UP) button = ui::kStartFundingUp;
                    if (sym == SDLK_DOWN) button = ui::kStartFundingDown;
                    if (sym == SDLK_LEFT) button = ui::kStartDifficultyDown;
                    if (sym == SDLK_RIGHT) button = ui::kStartDifficultyUp;
                    if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER) button = ui::kStartOk;
                    if (sym == SDLK_n) button = ui::kStartChooseName;
                    if (sym == SDLK_l) button = ui::kStartLoad;
                    if (sym == SDLK_t) button = ui::kStartTutorial;
                    if (button >= 0) {
                        // The button shows pressed as if clicked (0x0D41D's state), then acts.
                        if (active_buttons_key == 300 && button < static_cast<int>(active_buttons.size()))
                            active_buttons[static_cast<size_t>(button)].state = button_tracker.timer;
                        on_button(300, button);
                        continue;
                    }
                }
                int pw, ph;
                window.physical_size(&pw, &ph);
                if (event.type == SDL_FINGERDOWN || event.type == SDL_FINGERMOTION || event.type == SDL_FINGERUP) {
                    const float fx = event.tfinger.x * pw, fy = event.tfinger.y * ph;
                    if (event.type == SDL_FINGERDOWN) long_press.down(fx, fy, event.tfinger.timestamp);
                    if (event.type == SDL_FINGERMOTION && long_press.fingers == 1) long_press.move(fx, fy, 0.015f * pw);
                    if (event.type == SDL_FINGERUP) long_press.up();
                }
                auto cmd = platform::translate_event(event, pw, ph);
                if (long_swallow) {
                    if (long_press.fingers == 0) long_swallow = false;
                    if (cmd && cmd->touch) continue;
                }
                if (!cmd) continue;
                if (has_touch && save_mode) {
                    // A finger that slides off a touch button does not scroll the map; lifted on the button it
                    // started on, it pressed it after all.
                    if (cmd->type == platform::CommandType::PanBegin && ui::hud_hit(hud, cmd->x, cmd->y) >= 0) {
                        hud_drag = true;
                        continue;
                    }
                    if (hud_drag && cmd->touch) {
                        if (cmd->type == platform::CommandType::PanMove) continue;
                        if (cmd->type == platform::CommandType::PanEnd) {
                            hud_drag = false;
                            if (ui::hud_hit(hud, cmd->x, cmd->y) !=
                                ui::hud_hit(hud, static_cast<int>(long_press.x), static_cast<int>(long_press.y)))
                                continue;
                            cmd->type = platform::CommandType::Select;
                        }
                    }
                    const int pressed = cmd->type == platform::CommandType::Select && !cmd->from_gamepad
                                            ? ui::hud_hit(hud, cmd->x, cmd->y)
                                            : -1;
                    if (pressed >= 0) {
                        // The button becomes the command it stands for, and goes on as that.
                        cmd->x = cmd->y = -1;
                        switch (hud.items[static_cast<size_t>(pressed)].id) {
                            case ui::HudButton::Back:
                                touch_preview_x = touch_preview_y = -1;
                                cmd->type = platform::CommandType::Secondary;
                                break;
                            case ui::HudButton::Menu: cmd->type = platform::CommandType::Menu; break;
                            case ui::HudButton::Help: cmd->type = platform::CommandType::Help; break;
                            case ui::HudButton::Undo:
                                touch_undo = false;
                                cmd->type = platform::CommandType::CancelDrag;
                                break;
                            case ui::HudButton::Pause:
                                if (pause_until_click) {
                                    pause_until_click = false;
                                    time_running = false;  // toggled on below
                                }
                                cmd->type = platform::CommandType::ToggleTime;
                                break;
                            case ui::HudButton::Speed:
                                game_options.set(ui::kOptSpeed, ui::next_touch_speed(sim.speed));
                                options_changed();
                                continue;
                        }
                    }
                }
                if (save_mode && screen == Screen::Arrival) {
                    const platform::CommandType t = cmd->type;
                    if (t == platform::CommandType::Quit) running = false;
                    if (t == platform::CommandType::Select || t == platform::CommandType::Secondary ||
                        t == platform::CommandType::Menu || t == platform::CommandType::ToggleTime)
                        arrival_until = 0;  // the frame below moves on
                    continue;
                }
                if (help_command >= 0) {
                    // Opened by its key: a click or a key puts it away and does nothing else.
                    const platform::CommandType t = cmd->type;
                    if (t == platform::CommandType::Quit) running = false;
                    if (t == platform::CommandType::Select || t == platform::CommandType::Secondary ||
                        t == platform::CommandType::Menu || t == platform::CommandType::Help ||
                        t == platform::CommandType::ToggleTime || t == platform::CommandType::Quit) {
                        close_help();
                        last_step_ms = SDL_GetTicks();  // no catching up on the time it was open
                    }
                    continue;
                }

                // Android's Back acts as the right button where there is something to leave or a tool to put
                // away, and opens (or leaves) Settings where there is not.
                if (cmd->back) {
                    bool leaves = false;
                    if (save_mode) {
                        switch (screen) {
                            case Screen::News:
                            case Screen::Choice:
                            case Screen::Tutorial:
                            case Screen::Files:
                            case Screen::Maps:
                            case Screen::ForumHall:
                            case Screen::EmpireMap: leaves = true; break;
                            case Screen::Forum: leaves = original_forum_screen(); break;
                            case Screen::Notice: leaves = have_interface_art && !hints_notice(); break;
                            case Screen::City: leaves = tool_armed; break;
                            case Screen::Province: leaves = province_armed || order_cohort >= 0 || patrol_x >= 0; break;
                            default: break;
                        }
                        if (pause_until_click) leaves = true;
                    }
                    if (!leaves) cmd->type = platform::CommandType::Menu;
                }

                switch (cmd->type) {
                    case platform::CommandType::TextKey:
                        if (save_mode && screen == Screen::NameEntry) {
                            const ui::NameKey key = static_cast<ui::NameKey>(static_cast<int>(cmd->text_key));
                            // Escape or Enter: the dialog edits in place, so both keep the governor's name.
                            if (const int ended = ui::name_key(name_entry, key, cmd->ch); ended != 0)
                                finish_name_entry(ended == 1);
                        }
                        break;
                    case platform::CommandType::Quit:
                        running = false;
                        break;
                    case platform::CommandType::Menu:
                        // Escape, gamepad Start, Android's Back: the Settings
                        // screen, or back out of it.
                        if (!save_mode) {
                            running = false;
                        } else if (screen == Screen::News) {
                            leave_news();
                        } else if (screen == Screen::Choice) {
                            choose_type(viewer::kActionBack);
                        } else if (screen == Screen::Tutorial) {
                            apply_page_action(viewer::kActionContinue);
                        } else if (screen == Screen::Settings) {
                            if (settings_view.confirm != viewer::SettingsView::Confirm::None)
                                settings_view.confirm = viewer::SettingsView::Confirm::None;
                            else
                                screen = settings_return;
                        } else if (screen == Screen::NameEntry) {
                            finish_name_entry(true);  // Escape or Android's Back: a save is called off
                        } else {
                            switch_to(4);
                        }
                        break;
                    case platform::CommandType::Rebound:
                        settings_view.capturing = -1;
                        viewer::store_bindings(settings);
                        save_settings_now();
                        break;
                    case platform::CommandType::PreviousTool:
                        if (save_mode && screen == Screen::Province) {
                            province_command = (province_command + kProvinceCommandCount - 1) % kProvinceCommandCount;
                            province_armed = true;
                            order_cohort = patrol_x = patrol_y = -1;
                            play_effect(0);
                        } else if (save_mode && screen == Screen::City) {
                            tool_index = (tool_index + kBuildToolCount - 1) % kBuildToolCount;
                            tool_armed = tool_remembered = true;
                            toolbar.show_command(kBuildTools[tool_index]);
                            play_effect(0);
                        }
                        break;
                    case platform::CommandType::ToggleWindowMode: {
                        auto next = window.mode() == platform::WindowMode::Windowed ? platform::WindowMode::Borderless
                                    : window.mode() == platform::WindowMode::Borderless
                                        ? platform::WindowMode::Fullscreen
                                        : platform::WindowMode::Windowed;
                        window.set_mode(next);
                        break;
                    }
                    case platform::CommandType::CycleScreen:
                        if (save_mode && (!page_screen() || screen == Screen::Forum) && screen != Screen::Start)
                            switch_to(screen == Screen::City ? 1 : screen == Screen::Province ? 2
                                                              : screen == Screen::Maps    ? 3
                                                                                          : 0);
                        break;
                    case platform::CommandType::Secondary:
                        if (save_mode && pause_until_click) {
                            pause_until_click = false;
                            time_running = true;
                            break;
                        }
                        if (save_mode && screen == Screen::Settings) {
                            // DS:0x6D4C: a right click leaves the menu, or a
                            // question back to it.
                            if (settings_view.capturing >= 0) {
                                settings_view.capturing = -1;
                                platform::cancel_capture();
                            } else if (settings_view.confirm != viewer::SettingsView::Confirm::None) {
                                settings_view.confirm = viewer::SettingsView::Confirm::None;
                            } else {
                                screen = settings_return;
                            }
                            break;
                        }
                        if (save_mode && screen == Screen::News) {
                            leave_news();
                            break;
                        }
                        if (save_mode && screen == Screen::Choice) {
                            choose_type(viewer::kActionBack);  // no command chosen
                            break;
                        }
                        if (save_mode && screen == Screen::Tutorial) {
                            apply_page_action(viewer::kActionContinue);  // read: back to the game
                            break;
                        }
                        if (save_mode && screen == Screen::Notice && have_interface_art && !hints_notice()) {
                            apply_page_action(viewer::kActionContinue);  // 0x084B1: a click of either button
                            break;
                        }
                        if (save_mode && screen == Screen::Files) {
                            apply_page_action(viewer::kActionBack);
                            break;
                        }
                        if (save_mode && message_visible() &&
                            sim.messages.current.place != systems::messages::Place::None) {
                            // 0x0F982, the right button's release over the box of a message with a place
                            // (DS:0x6C72): the view goes there (its cell less 10 and 5, put there when it was
                            // posted), the message goes (DS:0x6C7A = 0), and the bar is back on page 0 with no
                            // command in hand (DS:0x6D0E, 0x6D12, 0x6D14, 0x6D0C = 0). Without a place the release
                            // is the ordinary right click (0x0FB6C, scroll mode / command mode).
                            int mx = 0, my = 0;
                            if (window.window_to_logical(cmd->x, cmd->y, &mx, &my) && message_box().contains(mx, my)) {
                                go_to_message();
                                break;
                            }
                        }
                        if (save_mode && screen == Screen::Maps) {
                            switch_to(0);  // the manual: right-click at any time exits the Maps panel
                            break;
                        }
                        if (save_mode && screen == Screen::ForumHall) {
                            screen = Screen::City;  // right-click leaves the Forum
                            break;
                        }
                        if (save_mode && screen == Screen::EmpireMap) {
                            screen = empire_return;
                            break;
                        }
                        if (save_mode && original_forum_screen() && governor_dialog != ui::GovernorDialog::None) {
                            close_governor_dialog();  // DS:0x6D4C
                            break;
                        }
                        if (save_mode && original_forum_screen()) {
                            screen = forum_from_map ? forum_map_return
                                     : have_forum_picture ? Screen::ForumHall : Screen::City;
                            forum_from_map = false;
                            break;
                        }
                        if (save_mode && screen == Screen::NameEntry) {
                            // 0x0C544: a right-click ends the dialog, keeping the name -- and for a save's name it is
                            // the confirmation (a two-finger tap or gamepad B is all a phone or a pad has once the
                            // keyboard is gone; Escape or Back calls the save off).
                            finish_name_entry(false);
                            break;
                        }
                        if (save_mode && screen == Screen::Battle && have_battle_art &&
                            battle_screen.cohort2 != ui::Cohort2Offer::None) {
                            ui::answer_cohort2(battle_screen, 0, 0, true);
                            break;
                        }
                        if (save_mode && screen == Screen::Battle && have_battle_art) {
                            battle_clicked = true;
                            break;
                        }
                        if (save_mode && screen == Screen::Province) {
                            // An order being given is forgotten first; otherwise the original's two modes (manual, "Scroll
                            // mode"): with a command up the right button goes back to command mode, with none it takes
                            // the last one up again.
                            if (order_cohort >= 0 || patrol_x >= 0) {
                                order_cohort = patrol_x = patrol_y = -1;
                            } else {
                                province_armed = !province_armed;
                                province_drag_x = province_drag_y = -1;
                            }
                            break;
                        }
                        if (save_mode && screen == Screen::City) {
                            // The original's two modes (manual, "Scroll mode"): with a command chosen the right button
                            // returns to command mode to pick a new icon; in command mode it takes the last command up again.
                            if (tool_armed) {
                                tool_armed = false;
                            } else if (tool_remembered) {
                                tool_armed = true;
                                toolbar.show_command(kBuildTools[tool_index]);
                            }
                            break;
                        }
                        break;
                    case platform::CommandType::CycleLayer:
                        if (save_mode && screen == Screen::City) {
                            // The developer view: the city picture, then each data layer, then back.
                            if (show_sprites) {
                                show_sprites = false;
                                layer = viewer::kSaveLayerOrder[0];
                            } else if (have_sprites && viewer::next_layer(layer) == viewer::kSaveLayerOrder[0]) {
                                show_sprites = true;
                            } else {
                                layer = viewer::next_layer(layer);
                            }
                            std::printf("layer: %s\n",
                                        show_sprites ? "city view (the game's sprites)" : viewer::layer_label(layer));
                        }
                        break;
                    case platform::CommandType::ToggleTime:
                        if (save_mode) {
                            time_running = !time_running;
                            std::printf("time: %s\n", time_running ? "running" : "paused");
                        }
                        break;
                    case platform::CommandType::QuickSave:
                    case platform::CommandType::QuickLoad: {
                        // F5 / F9: the quicksave slot, from the screens that have a city behind them (not the start
                        // screen, a battle or a promotion, which are mid-decision).
                        const bool has_city = screen == Screen::City || screen == Screen::Province ||
                                              screen == Screen::Maps || screen == Screen::ForumHall ||
                                              screen == Screen::Forum || screen == Screen::EmpireMap;
                        if (!save_mode || !has_city) break;
                        const std::string path = (saves_dir() / viewer::quicksave_file_name()).string();
                        if (cmd->type == platform::CommandType::QuickSave) {
                            show_toast(write_state(path) ? ui::tr("Quicksaved") : ui::tr("Could not save"));
                        } else if (!fs::exists(path)) {
                            show_toast(ui::tr("No quicksave yet"));
                        } else if (read_state(path)) {
                            screen = Screen::City;
                            time_running = true;
                            show_toast(ui::tr("Quickloaded"));
                        } else {
                            show_toast(ui::tr("Could not load"));
                        }
                        break;
                    }
                    case platform::CommandType::CycleVariant:
                        if (save_mode) cycle_variant();
                        break;
                    case platform::CommandType::CycleTool:
                        if (save_mode && screen == Screen::Province) {
                            province_command = (province_command + 1) % kProvinceCommandCount;
                            province_armed = true;
                            order_cohort = patrol_x = patrol_y = -1;
                            std::printf("province command: %s\n", kProvinceCommands[province_command].label);
                            play_effect(0);
                        } else if (save_mode && screen == Screen::City) {
                            tool_index = (tool_index + 1) % kBuildToolCount;
                            tool_armed = tool_remembered = true;
                            toolbar.show_command(kBuildTools[tool_index]);
                            std::printf("build tool: %s\n",
                                        systems::construction::command_name(kBuildTools[tool_index]));
                            play_effect(0);
                        }
                        break;
                    case platform::CommandType::Select: {
                        if (!save_mode) break;
                        // Physical click -> logical framebuffer -> toolbar or
                        // world -> grid cell, reusing the same camera math the
                        // renderer samples through, so mouse, touch tap and
                        // gamepad A all land on the same button or cell.
                        int lx = 0, ly = 0;
                        if (!window.window_to_logical(cmd->x, cmd->y, &lx, &ly)) break;
                        select_is_touch = cmd->touch;
                        handle_select_logical(lx, ly, false);
                        select_is_touch = false;
                        break;
                    }
                    case platform::CommandType::SelectMove: {
                        int lx = 0, ly = 0;
                        const bool inside = window.window_to_logical(cmd->x, cmd->y, &lx, &ly);
                        pointer_lx = inside ? lx : -1;
                        pointer_ly = inside ? ly : -1;
                        touch_preview_x = touch_preview_y = -1;  // a mouse is in use: the pointer previews
                        select_move(cmd->x, cmd->y);
                        break;
                    }
                    case platform::CommandType::CancelDrag:
                        // The right button while the left is held: a drag is taken back. (For a day it also opened
                        // the original's help when no drag was under way, as the original's two buttons do; in play it
                        // got in the way of putting a tool down, so the help is the H key's alone.)
                        cancel_drag();
                        break;
                    case platform::CommandType::Help:
                        open_help();
                        break;
                    // The original's keys on the two maps (0x2EA47).
                    case platform::CommandType::GoEmpire:
                        if (save_mode && (screen == Screen::City || screen == Screen::Province) && have_empire_map &&
                            have_icons) {
                            empire_return = screen;
                            screen = Screen::EmpireMap;
                        }
                        break;
                    // F2 and F3 also leave the Forum, the maps and the Empire's map for that view (0x2EDF6, the
                    // other screens' key routine; findings section 51). The battle holds them back (DS:0x719E).
                    case platform::CommandType::GoProvince:
                    case platform::CommandType::GoCity: {
                        const bool to_city = cmd->type == platform::CommandType::GoCity;
                        const bool other = screen == Screen::ForumHall || screen == Screen::Forum || screen == Screen::Maps ||
                                           screen == Screen::EmpireMap;
                        if (save_mode && (other || screen == (to_city ? Screen::Province : Screen::City)))
                            switch_to(to_city ? 0 : 1);
                        break;
                    }
                    case platform::CommandType::GoForum:
                        if (save_mode && (screen == Screen::City || screen == Screen::Province)) {
                            forum_from_map = false;
                            switch_to(3);
                        }
                        break;
                    case platform::CommandType::GoMaps:
                        if (save_mode && screen == Screen::City) switch_to(2);  // not from the province (DS:0x6CAE)
                        break;
                    case platform::CommandType::GoRatings:
                    case platform::CommandType::GoTribune:
                        if (save_mode && (screen == Screen::City || screen == Screen::Province)) {
                            forum_map_return = screen;
                            forum_from_map = true;
                            forum_tab = cmd->type == platform::CommandType::GoRatings ? viewer::kRatings : viewer::kTribune;
                            screen = Screen::Forum;
                        }
                        break;
                    case platform::CommandType::BarPage:
                        // DS:0x6D0E: the bar's page, and no command in hand.
                        if (save_mode && screen == Screen::City && toolbar.original_bar()) {
                            toolbar.set_bar_page(cmd->dx);
                            tool_armed = false;
                            play_effect(0);
                        }
                        break;
                    case platform::CommandType::Hover: {
                        if (!save_mode) break;
                        int lx = 0, ly = 0;
                        const bool inside = window.window_to_logical(cmd->x, cmd->y, &lx, &ly);
                        pointer_lx = inside ? lx : -1;
                        pointer_ly = inside ? ly : -1;
                        touch_preview_x = touch_preview_y = -1;  // a mouse is in use: the pointer previews
                        hovered = inside && screen == Screen::City ? toolbar.hit_test(lx, ly) : -1;
                        province_hover = inside && screen == Screen::Province && province_orig() ? province_toolbar.hit_test(lx, ly) : -1;
                        page_hovered = -1;
                        hall_hover = inside && screen == Screen::ForumHall ? forum_clicks.region_at(lx, ly) : 0;
                        if (inside && page_screen()) {
                            const ui::Page page = current_page();
                            page_hovered =
                                ui::hit_test(page, ui::layout(page, page_metrics, kLogicalW, kLogicalH), lx, ly);
                        }
                        break;
                    }
                    case platform::CommandType::PanBegin: {
                        if (!cmd->touch || cmd->fingers != 1 || !save_mode || !drag_tool_here()) break;
                        int lx = 0, ly = 0;
                        if (!window.window_to_logical(cmd->x, cmd->y, &lx, &ly)) break;
                        if (screen == Screen::City && toolbar.contains(lx, ly)) break;
                        touch_building = true;
                        touch_undo = false;
                        handle_select_logical(lx, ly, false);
                        break;
                    }
                    case platform::CommandType::PanEnd:
                        if (cmd->touch && cmd->fingers >= 2 && (screen == Screen::City || screen == Screen::Province)) {
                            // A pinch ends on a whole zoom, about the middle of the view, so the pixels stay square.
                            Camera& c = screen == Screen::Province ? pcam : cam;
                            const double mid_x = c.x + kLogicalW / c.zoom / 2, mid_y = c.y + c.visible_h / c.zoom / 2;
                            c.zoom = ui::snap_zoom(c.zoom);
                            c.x = mid_x - kLogicalW / c.zoom / 2;
                            c.y = mid_y - c.visible_h / c.zoom / 2;
                            c.clamp();
                        }
                        if (touch_building) {
                            touch_undo = !drag_undo.empty();
                            // The road, wall, plaza or clearing is laid: the tool is put away, so the next finger that
                            // lands scrolls instead of laying more (two fingers or Undo reach the old state again).
                            if (screen == Screen::City) tool_armed = false;
                            else if (screen == Screen::Province) province_armed = false;
                        }
                        touch_building = false;
                        break;
                    case platform::CommandType::PanMove: {
                        if (touch_building && cmd->fingers == 1) {
                            select_move(cmd->x, cmd->y);
                            break;
                        }
                        Camera& c = screen == Screen::Province ? pcam : cam;
                        // The motion is in the window's pixels and the camera in the picture's (320 x 200 shown at
                        // several window pixels each): divided by that, the map follows the finger one to one. (Until
                        // 2026-11-17 it was not, and a phone's swipe threw the map three to five times as far.)
                        int ppw = 0, pph = 0;
                        window.physical_size(&ppw, &pph);
                        const double per_pixel =
                            std::max(1.0, std::min(ppw / static_cast<double>(kLogicalW), pph / static_cast<double>(kLogicalH)));
                        c.x -= cmd->dx / per_pixel / c.zoom;
                        c.y -= cmd->dy / per_pixel / c.zoom;
                        if (cmd->zoom_delta != 0) c.zoom *= std::pow(1.1, cmd->zoom_delta);  // a pinch
                        c.clamp();
                        break;
                    }
                    case platform::CommandType::Zoom: {
                        Camera& c = screen == Screen::Province ? pcam : cam;
                        c.zoom *= std::pow(1.1, cmd->zoom_delta);
                        c.clamp();
                        break;
                    }
                    default:
                        break;
                }
            }

            // A finger held still long enough.
            // A lift still waiting in the queue (a slow frame) is a tap, not a hold.
            SDL_PumpEvents();
            if (!SDL_HasEvent(SDL_FINGERUP) && long_press.poll(SDL_GetTicks()) && has_touch &&
                held_finger(static_cast<int>(long_press.x), static_cast<int>(long_press.y)))
                long_swallow = true;

            if (save_mode) {
                // The original screens' buttons, once a frame (0x0D41D).
                const int key = buttons_key();
                if (key != active_buttons_key) {
                    active_buttons = buttons_for(key);
                    button_tracker = ui::ButtonTracker{};
                    if (key == 300) button_tracker.timer = ui::kStartButtonTimer;  // DS:0x6D62 = 0x19 (0x27DF0)
                    active_buttons_key = key;
                }
                int wx = 0, wy = 0, lx = -1, ly = -1;
                const Uint32 mouse = SDL_GetMouseState(&wx, &wy);
                if (control_mouse) {
                    wx = control_mx;
                    wy = control_my;
                }
                if (!window.window_to_logical(wx, wy, &lx, &ly) || ui::hud_hit(hud, wx, wy) >= 0) lx = ly = -1;
                if (has_touch && key >= 0) ui::snap_to_button(active_buttons, kFingerSlop, lx, ly);
                pointer.x = lx;
                pointer.y = ly;
                // The buttons are polled once a frame, so a click (or a touch's tap) that begins and ends between two
                // polls still gets its pressed frame: the latch holds it, and the release comes on the next frame.
                pointer.left_held = (!control_mouse && (mouse & SDL_BUTTON_LMASK) != 0) || control_left || click_latched ||
                                    platform::gamepad_button_down(platform::button_for(platform::CommandType::Select));
                click_latched = false;
                pointer.left_released = pointer_was_held && !pointer.left_held;
                pointer_was_held = pointer.left_held;
                if (key >= 0 && !active_buttons.empty()) {
                    const int fired = ui::process_buttons(active_buttons, button_tracker, pointer);
                    if (fired >= 0) on_button(key, fired);
                }
                // 0x27F38-0x27F4A: after OK the screen runs on, OK pressed, until the count is out.
                if (start_ok_frames > 0 && --start_ok_frames == 0 && screen == Screen::Start)
                    apply_page_action(viewer::kActionBegin);
            }

            // Scrolling the map: the arrow keys (not WASD: S is the original's Tribune key), and the mouse resting at the window's edge (after a short
            // pause, so passing over the edge on the way to a button or the title bar does nothing), at the scroll
            // speed of the original's options. Held buttons (a drag, a build) keep the pointer from scrolling.
            {
                const Uint32 scroll_now = SDL_GetTicks();
                const double scroll_dt = std::min(0.1, (scroll_now - last_scroll_ms) / 1000.0);
                last_scroll_ms = scroll_now;
                double sx = 0, sy = 0;
                const bool map_view = screen == Screen::City || screen == Screen::Province;
                const bool focused = (SDL_GetWindowFlags(window.sdl_window()) & SDL_WINDOW_INPUT_FOCUS) != 0;
                if (map_view && focused && !platform::text_entry()) {
                    const Uint8* keys = SDL_GetKeyboardState(nullptr);
                    if (keys[SDL_SCANCODE_LEFT]) sx -= 1;
                    if (keys[SDL_SCANCODE_RIGHT]) sx += 1;
                    if (keys[SDL_SCANCODE_UP]) sy -= 1;
                    if (keys[SDL_SCANCODE_DOWN]) sy += 1;
                }
                if (map_view && control.on() && !platform::text_entry()) {  // --control's `hold`, focused or not
                    if (control.held(SDL_SCANCODE_LEFT)) sx -= 1;
                    if (control.held(SDL_SCANCODE_RIGHT)) sx += 1;
                    if (control.held(SDL_SCANCODE_UP)) sy -= 1;
                    if (control.held(SDL_SCANCODE_DOWN)) sy += 1;
                }
                if (map_view && focused && !platform::text_entry()) {
                    double ex = 0, ey = 0;
                    int mx = 0, my = 0, pw_edge = 0, ph_edge = 0;
                    const Uint32 mouse = SDL_GetMouseState(&mx, &my);
                    window.physical_size(&pw_edge, &ph_edge);
                    constexpr int kEdgePx = 6;
                    if (settings.edge_scroll && !has_touch && !control.on() && mouse == 0 && SDL_GetMouseFocus() == window.sdl_window()) {
                        if (mx <= kEdgePx) ex = -1;
                        else if (mx >= pw_edge - 1 - kEdgePx) ex = 1;
                        if (my <= kEdgePx) ey = -1;
                        else if (my >= ph_edge - 1 - kEdgePx) ey = 1;
                    }
                    if (ex != 0 || ey != 0) {
                        if (edge_since == 0) edge_since = scroll_now;
                        if (scroll_now - edge_since >= 250) {
                            sx += ex;
                            sy += ey;
                        }
                    } else {
                        edge_since = 0;
                    }
                } else {
                    edge_since = 0;
                }
                if (sx != 0 || sy != 0) {
                    Camera& c = screen == Screen::Province ? pcam : cam;
                    const double speed = 120.0 + 4.0 * game_options.scroll_speed();  // logical pixels a second at zoom 1
                    const double norm = sx != 0 && sy != 0 ? 0.7071 : 1.0;
                    c.x += sx * norm * speed * scroll_dt / c.zoom;
                    c.y += sy * norm * speed * scroll_dt / c.zoom;
                    c.clamp();
                }
            }

            // Gamepads (Phase 9): the left stick moves the pointer -- the
            // mouse, so every screen answers it as it answers a mouse -- and
            // holding A drags; the right stick and the d-pad pan the map, the
            // triggers zoom. With the pointer off, the left stick pans too.
            if (platform::gamepad_connected()) {
                const Uint32 pad_now = SDL_GetTicks();
                const double dt = std::min(0.1, (pad_now - last_pad_ms) / 1000.0);
                last_pad_ms = pad_now;
                const platform::GamepadAxes axes = platform::gamepad_axes();
                double pan_x = axes.right_x, pan_y = axes.right_y;
                if (platform::gamepad_button_down(SDL_CONTROLLER_BUTTON_DPAD_LEFT)) pan_x = -1;
                if (platform::gamepad_button_down(SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) pan_x = 1;
                if (platform::gamepad_button_down(SDL_CONTROLLER_BUTTON_DPAD_UP)) pan_y = -1;
                if (platform::gamepad_button_down(SDL_CONTROLLER_BUTTON_DPAD_DOWN)) pan_y = 1;
                if (!settings.gamepad_cursor) {
                    pan_x += axes.left_x;
                    pan_y += axes.left_y;
                }
                const bool map_screen = screen == Screen::City || screen == Screen::Province;
                if (map_screen && (pan_x != 0 || pan_y != 0 || axes.left_trigger > 0 || axes.right_trigger > 0)) {
                    Camera& c = screen == Screen::Province ? pcam : cam;
                    constexpr double kPanPerSecond = 240.0;  // logical pixels at full tilt
                    c.x += pan_x * kPanPerSecond * dt / c.zoom;
                    c.y += pan_y * kPanPerSecond * dt / c.zoom;
                    c.zoom *= std::pow(2.0, (axes.right_trigger - axes.left_trigger) * dt);
                    c.clamp();
                }
                if (settings.gamepad_cursor && (axes.left_x != 0 || axes.left_y != 0)) {
                    int pw = 0, ph = 0;
                    window.physical_size(&pw, &ph);
                    int mx = 0, my = 0;
                    SDL_GetMouseState(&mx, &my);
                    // Half the screen's width a second at full tilt.
                    const double speed = pw * 0.5;
                    pad_pointer_x = std::clamp(pad_pointer_x + axes.left_x * speed * dt, 0.0, pw - 1.0);
                    pad_pointer_y = std::clamp(pad_pointer_y + axes.left_y * speed * dt, 0.0, ph - 1.0);
                    if (std::abs(static_cast<int>(pad_pointer_x) - mx) > 2 || std::abs(static_cast<int>(pad_pointer_y) - my) > 2) {
                        // Not where the mouse is: someone moved the mouse; start from it.
                        if (!pad_pointer_moved) {
                            pad_pointer_x = mx + axes.left_x * speed * dt;
                            pad_pointer_y = my + axes.left_y * speed * dt;
                        }
                    }
                    pad_pointer_moved = true;
                    const int nx = static_cast<int>(pad_pointer_x), ny = static_cast<int>(pad_pointer_y);
                    SDL_WarpMouseInWindow(window.sdl_window(), nx, ny);
                    // Holding the Select button drags, as a held mouse button does.
                    if (platform::gamepad_button_down(platform::button_for(platform::CommandType::Select))) {
                        SDL_Event motion{};
                        motion.type = SDL_MOUSEMOTION;
                        motion.motion.windowID = SDL_GetWindowID(window.sdl_window());
                        motion.motion.x = nx;
                        motion.motion.y = ny;
                        motion.motion.state = SDL_BUTTON_LMASK;
                        SDL_PushEvent(&motion);
                    }
                } else {
                    pad_pointer_moved = false;
                    int mx = 0, my = 0;
                    SDL_GetMouseState(&mx, &my);
                    pad_pointer_x = mx;
                    pad_pointer_y = my;
                }
            }

            if (save_mode && screen == Screen::Arrival && SDL_GetTicks() >= arrival_until) {
                if (arrival_stage == 1) {
                    arrival_stage = 2;
                    arrival_until = SDL_GetTicks() + 3000;
                } else {
                    arrival_stage = 0;
                    screen = Screen::City;
                    time_running = true;
                    last_step_ms = SDL_GetTicks();
                }
            }
            // Settings, the save and load page and the name dialog stop the clock while they are open, as the original's
            // Options screen does (on a phone an autosave and a year's turn once went by while the player was saving).
            const bool menu_open = screen == Screen::Settings || screen == Screen::Files || screen == Screen::NameEntry;
            if (menu_open) last_step_ms = SDL_GetTicks();  // no catching up when it closes
            platform::keep_screen_on(time_running && !menu_open);  // a phone may sleep while time is stopped
            if (control.on() && (!time_running || menu_open)) control.budget = 0;  // the game stopped time
            if (time_running && !menu_open) {
                const Uint32 now = SDL_GetTicks();
                // A battle or a promotion offer stops time mid-step. Under --control, time runs only through `run`,
                // 64 frames of the original a drawn frame.
                for (int budget = control.on() ? 64 : 8;
                     budget > 0 && time_running && (control.on() ? control.budget > 0 : now - last_step_ms >= step_ms());
                     --budget) {
                    if (control.on()) --control.budget;
                    const bool stepped = advance_step();
                    last_step_ms += step_ms();
                    // 0x0FFD4: the city sounds, from what the city view drew.
                    if (stepped && screen == Screen::City && !game_options.city_sounds_off()) {
                        const int col0 = static_cast<int>(cam.x) / city_cell_px;
                        const int row0 = static_cast<int>(cam.y) / city_cell_px;
                        const int cols = static_cast<int>(kLogicalW / cam.zoom) / city_cell_px + 1;
                        const int rows = static_cast<int>(cam.visible_h / cam.zoom) / city_cell_px + 1;
                        const int effect = systems::sounds::city_sound_effect(
                            sim.ticks % 512, render::city_sound_flags(state, col0, row0, cols, rows));
                        if (effect >= 0) systems::sounds::request(effect);
                    }
                    if (sim.funds_warning) {
                        // 0x0FAD3: the one full-screen warning, which waits for a click.
                        sim.funds_warning = false;
                        notice_return = screen;
                        screen = Screen::Notice;
                        time_running = false;
                    }
                    if (sim.dismissed) {
                        sim.dismissed = false;
                        ending_caesar = false;
                        screen = Screen::Ending;
                        time_running = false;
                        std::printf("dismissed: three tributes missed\n");
                    }
                }
                if (now - last_step_ms >= step_ms()) last_step_ms = now;  // behind: drop the backlog
            }
            {
                // Never over a full-screen page (the yearly news's picture, the Forum, a battle, a promotion): the line
                // waits, its time standing still, until the page is left.
                toasts_held = screen == Screen::News || screen == Screen::Notice || screen == Screen::Forum ||
                              screen == Screen::ForumHall || screen == Screen::Promotion || screen == Screen::Battle ||
                              screen == Screen::Ending || screen == Screen::Arrival || screen == Screen::EmpireMap ||
                              screen == Screen::Maps;
                const Uint32 now_ms = SDL_GetTicks();
                if (toasts_held && toast_live() && toast_until > toast_clock) toast_until += now_ms - toast_clock;
                toast_clock = now_ms;
            }
            if (autosave_toast_due && (screen == Screen::City || screen == Screen::Province) && !toast_live()) {
                autosave_toast_due = false;
                show_toast(ui::tr("Autosaved (find it under Load)"), 4000);
            }
            if (save_mode && screen != Screen::Start && screen != Screen::Arrival && screen != Screen::Ending) {
                watch_province(true);  // what the player laid or cleared since the last frame
                // Said where the arrows are pressed, and again each year on the map. A site without people has no unrest.
                const bool risk = viewer::unrest_risk(state) && model::global_word(state, 0x6C10) > 0;
                if (!risk) unrest_warned = false;
                if (risk && !unrest_warned && !(toast_live() && toast_news) && screenshot_path.empty() &&
                    (screen == Screen::City || screen == Screen::Province)) {  // not over a page's title
                    unrest_warned = true;
                    show_toast(ui::tr("Unrest - lower tax or conscription"), 6000);
                    toast_game_frames = kStickyToastFrames;
                    toast_news = true;  // or the month's losses, due in this same frame at a year's turn, replace it
                }
                // The first tents to fold: what to do about it, unless the tutorial has a page for it. Before the next
                // month's line, which would otherwise always be waiting when this one's has gone.
                if (tents_folded && !poor_land_told && !tutorial_running() && !toast_live() &&
                    screenshot_path.empty() && (screen == Screen::City || screen == Screen::Province)) {
                    poor_land_told = true;
                    show_toast(ui::tr(viewer::poor_land_text()), 8000);
                    toast_game_frames = kStickyToastFrames;
                    toast_news = true;
                }
                if (losses_due && tell_losses(screen == Screen::City || screen == Screen::Province)) losses_due = false;  // a month's account, at its end
                if (cap_due && !toast_live() && screenshot_path.empty() &&
                    (screen == Screen::City || screen == Screen::Province)) {
                    cap_due = false;
                    const viewer::RatingCap cap = viewer::rating_cap(state);
                    if (const char* words = viewer::rating_cap_text(cap)) {
                        show_toast(std::string(ui::tr(words)) + " " + std::to_string(cap.people), 6000);
                        toast_game_frames = kStickyToastFrames;
                        toast_news = true;
                    }
                }
            }
            // The automatic save a year's end or a promotion offer asked for (the step is over, so the city is whole).
            // Never on the start screen, and never from a headless capture.
            if (autosave_pending) {
                autosave_pending = false;
                if (save_mode && screenshot_path.empty() && screen != Screen::Start && screen != Screen::NameEntry &&
                    settings.autosave_years > 0)
                    write_autosave();
            }
            // The tutorial: what the city and the province hold decides the step, whatever order the player builds in.
            // A new step's page opens a moment later, on a map view and with no button held, so it never cuts a drag
            // short.
            if (save_mode && settings.tutorial && settings.tutorial_step >= viewer::kTutorialFinal && test_tutorial < 0 &&
                model::global_word(state, systems::administration::kRank) == 1)
                settings.tutorial_step = 0;  // a first rank again (an older save loaded): from the start
            if (tutorial_running()) {
                if ((screen == Screen::ForumHall || screen == Screen::Forum) &&
                    viewer::tutorial_step(settings.tutorial_step).goal == viewer::TutorialGoal::VisitForum)
                    tutorial_forum_visited = true;
                if (frame_count % 8 == 0) {
                    tutorial_census = viewer::tutorial_census(state);
                    // A capture stays on the step it asked for.
                    const int step = test_tutorial >= 0 ? settings.tutorial_step
                                                        : viewer::tutorial_progress(settings.tutorial_step, tutorial_census,
                                                                                    tutorial_forum_visited);
                    if (step != settings.tutorial_step) {
                        settings.tutorial_step = step;
                        tutorial_page_seen = tutorial_forum_visited = false;
                        tutorial_due = SDL_GetTicks() + 900;
                        store_tutorial();
                    }
                    tutorial_marks = viewer::tutorial_province_marks(state, settings.tutorial_step);
                }
                if (!tutorial_page_seen && (screen == Screen::City || screen == Screen::Province) &&
                    SDL_GetTicks() >= tutorial_due && !pointer.left_held && !touch_building)
                    open_tutorial_page();
                else if (tutorial_page_seen && test_tutorial < 0 && (screen == Screen::City || screen == Screen::Province) &&
                         !pointer.left_held && !touch_building) {
                    const viewer::TutorialAdvice advice = viewer::tutorial_advice_due(
                        tutorial_census, model::global_word(state, systems::economy::kFunds),
                        viewer::tutorial_reserve(settings.tutorial_step, tutorial_census), loss_years, tutorial_advised,
                        tents_folded && !poor_land_told);
                    if (advice != viewer::TutorialAdvice::None) {
                        if (advice == viewer::TutorialAdvice::PoorLand) poor_land_told = true;
                        open_advice_page(advice);
                    } else if (viewer::tutorial_step(settings.tutorial_step).goal == viewer::TutorialGoal::Promotion &&
                               viewer::tutorial_promotion_due(state)) {
                        // The tutorial's rule for the first promotion (tutorial.hpp): the average is enough.
                        systems::administration::pick_province(state, sim.random);
                        sim.on_promotion(state, false);
                    }
                }
            }
            if (screen != Screen::Province) highway_was_in_hand = false;  // back with it in hand: look again
            // The effects this frame asked for, in order: one sound at a time,
            // so the last is the one heard.
            for (const int effect : systems::sounds::take()) play_effect(effect);
            screen_tunes();

            const std::string tool_text = save_mode ? tool_label() : std::string();
            const std::string funds_text =
                save_mode ? std::string(ui::tr("Funds")) + " " + std::to_string(model::global_word(state, systems::economy::kFunds)) + " Dn"
                          : std::string();
            const ui::GameFont* font = have_font ? &game_font : nullptr;
            // A building command in hand over the province map: the frame and the price of the cell are drawn there.
            const bool province_pricing = [&]() {
                if (!save_mode || screen != Screen::Province || !province_armed || pointer_lx < 0) return false;
                const int id = kProvinceCommands[province_command].id;
                if (id >= 30 && id <= 33) return false;  // the Cohort orders cost nothing and have their own pointers
                if (pointer_ly >= static_cast<int>(pcam.visible_h) || province_panel_contains(pointer_lx, pointer_ly))
                    return false;
                if (message_visible() && message_box().contains(pointer_lx, pointer_ly)) return false;
                return !(province_orig() && have_interface_art && !message_visible() && sim.year_banner <= 0 &&
                         pointer_lx < viewer::kProvinceMinimapPx && pointer_ly < viewer::kProvinceMinimapPx &&
                         !junction_under_minimap());
            }();
            const bool start_art = original_start() && name_save_slot < 0 && !name_return_to_forum &&
                                   (screen == Screen::Start || screen == Screen::NameEntry);
            if (start_art) {
                // 0x27DDF: the original's start screen (ui/start_screen.hpp), with Gaius's Tutorial and Settings
                // buttons in the black band above its panel; the name dialog (0x0C41D) is drawn over it.
                const std::string tutorial_label =
                    std::string(ui::tr("Tutorial")) + " " + ui::tr(settings.tutorial ? "On" : "Off");
                const ui::StartExtras extras{tutorial_label.c_str(), ui::tr("Settings"), settings.tutorial};
                formats::IndexedImage start =
                    ui::compose_start_screen(interface_art, funding_level, start_difficulty, &extras);
                if (screen == Screen::Start && active_buttons_key == 300)
                    ui::draw_buttons(start, interface_art.blocks, active_buttons, button_tracker, pointer);
                ui::canvas_to_rgb(start, interface_art.palette, frame);
                if (screen == Screen::NameEntry) ui::compose_name_entry(name_entry, name_art, frame);
            } else if (save_mode && (page_screen() || screen == Screen::NameEntry)) {
                const ui::Page page = current_page();
                frame.assign(static_cast<size_t>(kLogicalW) * kLogicalH * 3, 0);
                ui::render(page, ui::layout(page, page_metrics, kLogicalW, kLogicalH), frame, kLogicalW, kLogicalH,
                           page_metrics, font, page_hovered);
                if (screen == Screen::NameEntry) ui::compose_name_entry(name_entry, name_art, frame);
                if (screen == Screen::Notice && have_interface_art && !hints_notice())
                    ui::canvas_to_rgb(ui::compose_funds_warning_screen(interface_art), interface_art.palette, frame);
                if (original_forum_screen()) {
                    // The advisors in the original's art.
                    formats::IndexedImage advisor =
                        forum_tab == viewer::kHistory     ? ui::compose_history_screen(state, interface_art)
                        : forum_tab == viewer::kIndustry  ? ui::compose_industry_screen(state, interface_art)
                        : forum_tab == viewer::kTribune   ? ui::compose_tribune_screen(state, interface_art)
                        : forum_tab == viewer::kRatings
                            ? ui::compose_ratings_screen(state, interface_art, ratings_art, rating_hint)
                        : forum_tab == viewer::kGovernor
                            ? ui::compose_governor_dialog(state, interface_art, governor_picture, governor_dialog)
                        : forum_tab == viewer::kLegion
                            ? ui::compose_legion_screen(state, interface_art, province_sprites.units,
                                                        static_cast<int>(sim.ticks))
                            : ui::compose_treasurer_screen(state, interface_art);
                    if (buttons_key() >= 0 && buttons_key() == active_buttons_key)
                        ui::draw_buttons(advisor, interface_art.blocks, active_buttons, button_tracker, pointer);
                    ui::canvas_to_rgb(advisor,
                                      forum_tab == viewer::kRatings ? ratings_art.palette : interface_art.palette, frame);
                    if (forum_tab == viewer::kRatings && hint_frames > 0 && --hint_frames == 0) rating_hint = 0;
                }
            } else if (save_mode && screen == Screen::Battle && have_battle_art &&
                       battle_screen.cohort2 != ui::Cohort2Offer::None) {
                // The offer and its question wait outside the battle's loop.
                ui::compose_battle(battle_screen, state, battle_art, frame);
            } else if (save_mode && screen == Screen::Battle && have_battle_art) {
                // 0x2244B, once a frame: the generator draws, then the screen.
                sim.random.advance();
                ui::battle_frame(battle_screen, state, battle_art, battle_clicked);
                battle_clicked = false;
                if (battle_screen.finished() ||
                    (battle_screen.ended() && battle_screen.closing == 0 && battle_screen.message_timer == 0)) {
                    screen = battle_return;
                    time_running = true;
                    city_image_dirty = province_image_dirty = true;
                }
                ui::compose_battle(battle_screen, state, battle_art, frame);
            } else if (save_mode && screen == Screen::News) {
                // 0x09AFD: the picture (ROME1 for news, ROME2 for advice) and the line at (0, 186) in the large font.
                formats::IndexedImage picture = news_kind == 1 ? rome_news : rome_advice;
                const char* line = news_kind == 1
                                       ? systems::administration::kNewsText[static_cast<size_t>(std::clamp(news_topic, 0, 15))]
                                       : systems::administration::kAdviceText[static_cast<size_t>(
                                             std::clamp(news_topic, 0, 4) * 2 + (news_alternate ? 1 : 0))];
                ui::draw_text(picture, interface_art, ui::Font::Font1, 0, 186, line);
                ui::canvas_to_rgb(picture, rome_palette, frame);
            } else if (save_mode && screen == Screen::Arrival && arrival_stage == 2) {
                ui::canvas_to_rgb(ui::compose_welcome_screen(state, interface_art), interface_art.palette, frame);
            } else if (save_mode && screen == Screen::Arrival) {
                // 0x0D1D3: the map, the provinces given and the status line.
                formats::IndexedImage empire;
                render::render_empire_map(empire_picture, toolbar_icons, empire_markers, state.table_50,
                                          model::global_word(state, 0x6CA6), empire);
                ui::draw_text(empire, interface_art, ui::Font::Font1, render::kGeneratingX, render::kGeneratingY,
                              render::kGeneratingText);
                ui::canvas_to_rgb(empire, empire_palette, frame);
            } else if (save_mode && screen == Screen::EmpireMap) {
                // 0x09276 + 0x0D21E: the map of the Empire and the provinces given.
                formats::IndexedImage empire;
                render::render_empire_map(empire_picture, toolbar_icons, empire_markers, state.table_50,
                                          model::global_word(state, 0x6CA6), empire);
                frame.resize(static_cast<size_t>(kLogicalW) * kLogicalH * 3);
                for (size_t i = 0; i < empire.pixels.size() && i * 3 + 2 < frame.size(); ++i) {
                    const formats::RGB c = empire_palette.colors[empire.pixels[i]];
                    frame[i * 3] = c.r;
                    frame[i * 3 + 1] = c.g;
                    frame[i * 3 + 2] = c.b;
                }
            } else if (save_mode && screen == Screen::ForumHall) {
                // The original's Forum picture, clicked through its own click map.
                frame.resize(static_cast<size_t>(kLogicalW) * kLogicalH * 3);
                for (size_t i = 0; i < forum_picture.pixels.size() && i * 3 + 2 < frame.size(); ++i) {
                    const formats::RGB c = forum_palette.colors[forum_picture.pixels[i]];
                    frame[i * 3] = c.r;
                    frame[i * 3 + 1] = c.g;
                    frame[i * 3 + 2] = c.b;
                }
                static constexpr const char* kFigures[] = {"Choose an advisor",       "The statue",
                                                            "The governor's affairs",  "The Military Advisor",
                                                            "The histories",           "The Treasurer",
                                                            "The ratings",             "The Tribune of the Plebs",
                                                            "Industry"};
                ui::render_bar(hall_buttons, -1, hall_bar, frame, kLogicalW, kLogicalH, page_metrics, font,
                               ui::tr(kFigures[std::clamp(hall_hover, 0, 8)]));
                ui::render_strip(screen_tabs, 3, strip, frame, kLogicalW, kLogicalH, page_metrics, font);
            } else if (save_mode && screen == Screen::Province) {
                if (province_view_from_save) {
                    // The original's scroll, in whole cells (0x066FE clamps it to 0-20 and 0-29); the DOSBox captures
                    // of 2026-12-12 show exactly these cells (dispatch findings, the province view against captures).
                    pcam.zoom = 1.0;
                    pcam.x = render::kProvincePx * std::clamp(model::global_word(state, kProvinceViewColumn), 0, 20);
                    pcam.y = render::kProvincePx * std::clamp(model::global_word(state, kProvinceViewRow), 0, 29);
                    pcam.clamp();
                    province_view_from_save = false;
                }
                // The Highway taken up with its junction off the screen, under the minimap or behind the goal lines: the
                // view goes to it, once, while there is still a Highway to lay.
                if (highway_in_hand() && !highway_was_in_hand && !viewer::tutorial_census(state).highway_linked) {
                    const std::string goal = tutorial_goal_text();
                    const int bottom = goal.empty() ? 0 : tutorial_reserve_text().empty() ? 14 : 27;
                    for (const auto& [x, y] : viewer::province_marks(state, true, false, false)) {
                        const double z = pcam.zoom;
                        const viewer::ProvinceView now{static_cast<int>(pcam.x * z), static_cast<int>(pcam.y * z)};
                        const viewer::ProvinceView to = viewer::junction_view(
                            now, x, y, static_cast<int>(render::kProvincePx * z), kLogicalW, static_cast<int>(pcam.visible_h),
                            bottom, static_cast<int>(systems::province::kMapW * render::kProvincePx * z));
                        if (to.x == now.x && to.y == now.y) continue;
                        pcam.x = to.x / z;
                        pcam.y = to.y / z;
                        pcam.clamp();
                    }
                }
                highway_was_in_hand = highway_in_hand();
                if (have_province_sprites) {
                    if (province_image_dirty) {
                        render::render_province(state.empire, province_sprites, state.objects, province_image);
                        province_image_dirty = false;
                    }
                    render_sprite_view(province_image, province_sprites.palette, pcam, frame);
                } else {
                    render_empire_frame(state.empire, pcam, frame);
                }
                // 0x21316: the price of the command in hand, doubled or quadrupled by the ground, written at the cell
                // over the dashed frame -- in the province as in the city (DS:0x6CAE = 1). Under the bar and the
                // minimap, which are drawn after it.
                if (province_pricing) {
                    const int cell_x = static_cast<int>(pcam.x + pointer_lx / pcam.zoom) / render::kProvincePx;
                    const int cell_y = static_cast<int>(pcam.y + pointer_ly / pcam.zoom) / render::kProvincePx;
                    const int sx = static_cast<int>((cell_x * render::kProvincePx - pcam.x) * pcam.zoom);
                    const int sy = static_cast<int>((cell_y * render::kProvincePx - pcam.y) * pcam.zoom);
                    const int size = static_cast<int>(render::kProvincePx * pcam.zoom);
                    const int floor_h = static_cast<int>(pcam.visible_h);
                    if (have_icons && have_province_sprites && toolbar_icons.frames.size() > 1)
                        viewer::draw_ghost_frame(frame, kLogicalW, floor_h, toolbar_icons.frames[1],
                                                 province_sprites.palette, sx, sy, pcam.zoom);
                    else
                        viewer::draw_dashed_frame(frame, kLogicalW, floor_h, sx, sy, size, size);
                    const int price = viewer::province_price(state, kProvinceCommands[province_command].id, cell_x, cell_y);
                    if (have_font && price > 0)
                        ui::draw_game_text(frame, kLogicalW, floor_h, sx, sy + 2, std::to_string(price).c_str(), 1,
                                           game_font);
                }
                if (province_orig()) {
                    // The original's minimap (0x21F86), bar and, with the pointer on a button, its name on the plaque
                    // -- all three confirmed by DOSBox captures (dispatch findings section 55).
                    if (have_interface_art && !message_visible() && sim.year_banner <= 0 && !junction_under_minimap())
                        viewer::draw_province_minimap(frame, kLogicalW, kLogicalH, state.empire, interface_art,
                                                      static_cast<int>(pcam.x) / render::kProvincePx,
                                                      static_cast<int>(pcam.y) / render::kProvincePx);
                    ui::render_original_bar(province_toolbar, province_selected_button(), have_bar_art ? &bar_art : nullptr,
                                            &toolbar_icons, &province_sprites.palette, have_font ? &game_font : nullptr,
                                            model::global_word(state, systems::economy::kFunds), frame, kLogicalW,
                                            kLogicalH);
                    // Between the icons the plaque reads "No action" (record 0; the DOSBox captures, findings section 55).
                    if (have_interface_art && province_hover >= 0)
                        viewer::draw_title_plaque(frame, kLogicalW, kLogicalH, interface_art, province_toolbar.plaque_label(province_hover));
                    else if (have_interface_art && province_toolbar.contains(pointer_lx, pointer_ly))
                        viewer::draw_title_plaque(frame, kLogicalW, kLogicalH, interface_art, ui::kPlaqueNames[0]);
                } else {
                    const std::string label = province_label();
                    ui::render_bar(province_buttons, province_armed ? province_command : -1, province_bar, frame, kLogicalW, kLogicalH,
                                   page_metrics, font, label.c_str());
                    ui::render_strip(screen_tabs, 1, strip, frame, kLogicalW, kLogicalH, page_metrics, font);
                }
            } else if (save_mode && screen == Screen::Maps && have_maps_art) {
                // 0x0B717: the original maps screen.
                ui::compose_maps_screen(state.city, map_mode, map_shows_city, maps_art, frame);
                ui::render_strip(screen_tabs, 2, strip, frame, kLogicalW, kLogicalH, page_metrics, font);
            } else if (save_mode && screen == Screen::Maps) {
                // The city under the overlay: cells it marks take its colour
                // over a third of the city's, the rest are dimmed.
                if (have_sprites) {
                    if (city_image_dirty) {
                        render::render_city(state.city, sprites, 0, 0, viewer::kCityW, viewer::kCityH, city_image,
                                            render_phase, &state.objects);
                        city_image_dirty = false;
                    }
                    render_sprite_view(city_image, sprites.palette, cam, frame);
                } else {
                    viewer::render_city_map_layer(state.city, viewer::SaveLayer::Tiles, city_cell_px, cam.x, cam.y,
                                                  cam.zoom, kLogicalW, kLogicalH, frame);
                }
                for (int vy = 0; vy < kLogicalH; ++vy) {
                    const int cy = static_cast<int>(cam.y + vy / cam.zoom) / city_cell_px;
                    for (int vx = 0; vx < kLogicalW; ++vx) {
                        const int cx = static_cast<int>(cam.x + vx / cam.zoom) / city_cell_px;
                        if (cx < 0 || cy < 0 || cx >= viewer::kCityW || cy >= viewer::kCityH) continue;
                        const size_t i = (static_cast<size_t>(vy) * kLogicalW + vx) * 3;
                        formats::RGB c;
                        if (viewer::overlay_color(state.city, static_cast<viewer::Overlay>(overlay), cx, cy, c)) {
                            frame[i] = static_cast<uint8_t>((frame[i] + 2 * c.r) / 3);
                            frame[i + 1] = static_cast<uint8_t>((frame[i + 1] + 2 * c.g) / 3);
                            frame[i + 2] = static_cast<uint8_t>((frame[i + 2] + 2 * c.b) / 3);
                        } else {
                            frame[i] = static_cast<uint8_t>(frame[i] / 3);
                            frame[i + 1] = static_cast<uint8_t>(frame[i + 1] / 3);
                            frame[i + 2] = static_cast<uint8_t>(frame[i + 2] / 3);
                        }
                    }
                }
                const std::string label = std::string("Maps - ") + viewer::kOverlayNames[overlay];
                ui::render_bar(overlay_buttons, overlay, overlay_bar, frame, kLogicalW, kLogicalH, page_metrics, font,
                               label.c_str());
                ui::render_strip(screen_tabs, 2, strip, frame, kLogicalW, kLogicalH, page_metrics, font);
            } else if (save_mode && show_sprites) {
                // The draw loop's animation (renderer findings section 6): the
                // water phase advances on each drawn frame while the 32-step
                // counter DS:0x6D3E is odd, and burning tiles blink on bit 2
                // of the 128-step counter DS:0x6D3A.
                if ((sim.ticks % 32) & 1) {
                    render_phase.water = (render_phase.water + 1) % 3;
                    city_image_dirty = true;
                }
                const int blink = ((sim.ticks % 128) >> 2) & 1;
                if (blink != render_phase.blink) {
                    render_phase.blink = blink;
                    city_image_dirty = true;
                }
                if (render_phase.ticks != sim.ticks || !render_phase.workshop_records) {
                    render_phase.ticks = sim.ticks;
                    render_phase.population_units = model::global_word(state, 0x6C10);
                    render_phase.housing_land_value_base = model::global_word(state, 0x6BF8);
                    render_phase.workshop_records = &state.table_720;
                    render_phase.barracks_records = &state.table_120;
                    city_image_dirty = true;
                }
                if (city_view_from_save) {
                    // The original's scroll in whole cells (0x066C9 clamps it to 0-80 and 0-89), as the save left it.
                    if (test_pan_x == 0 && test_pan_y == 0) {
                        cam.zoom = 1.0;
                        cam.x = city_cell_px * std::clamp(model::global_word(state, kCityViewColumn), 0, 80);
                        cam.y = city_cell_px * std::clamp(model::global_word(state, kCityViewRow), 0, 89);
                        cam.clamp();
                    }
                    city_view_from_save = false;
                }
                if (city_image_dirty) {
                    render::render_city(state.city, sprites, 0, 0, viewer::kCityW, viewer::kCityH, city_image,
                                        render_phase, &state.objects);
                    city_image_dirty = false;
                }
                render_sprite_view(city_image, sprites.palette, cam, frame);
                const int selected_button = tool_armed ? toolbar.index_of(kBuildTools[tool_index]) : -1;
                if (toolbar.original_bar()) {
                    // The original's own bar and what it draws over the city (viewer/overlays.hpp).
                    // 0x21EBF leaves the minimap out while a message or the new year's banner shows.
                    if (have_interface_art && screen == Screen::City && !message_visible() && sim.year_banner <= 0) {
                        const int col0 = static_cast<int>(cam.x) / city_cell_px, row0 = static_cast<int>(cam.y) / city_cell_px;
                        viewer::draw_minimap(frame, kLogicalW, kLogicalH, state.city, interface_art, col0, row0);
                    }
                    ui::render_original_bar(toolbar, selected_button, have_bar_art ? &bar_art : nullptr, &toolbar_icons,
                                            &sprites.palette, have_font ? &game_font : nullptr,
                                            model::global_word(state, systems::economy::kFunds), frame, kLogicalW,
                                            kLogicalH);
                    if (have_interface_art && screen == Screen::City && hovered >= 0)
                        viewer::draw_title_plaque(frame, kLogicalW, kLogicalH, interface_art, toolbar.plaque_label(hovered));
                    else if (have_interface_art && screen == Screen::City && toolbar.contains(pointer_lx, pointer_ly))
                        viewer::draw_title_plaque(frame, kLogicalW, kLogicalH, interface_art, ui::kPlaqueNames[0]);
                } else {
                    ui::render(toolbar, selected_button, hovered, viewer::heat_color, frame, kLogicalW, kLogicalH,
                               have_font ? &game_font : nullptr, have_icons ? &toolbar_icons : nullptr,
                               have_sprites ? &sprites.palette : nullptr, tool_text.c_str(), funds_text.c_str());
                }
                // Where a finger's first tap put the preview, if it did and it is still for this tool.
                const bool touch_preview = touch_preview_x >= 0 && touch_preview_tool == tool_index;
                if (screen == Screen::City && tool_armed &&
                    (touch_preview || (pointer_lx >= 0 && !toolbar.contains(pointer_lx, pointer_ly)))) {
                    // What the original draws at the pointer (overlays.hpp, findings section 49): the dashed frame for a
                    // command with no preview tile, else that tile's picture, and the cost at the cell.
                    const auto tool = kBuildTools[tool_index];
                    // All of it ends where the map does: nothing is drawn over the bar.
                    const int floor_h = static_cast<int>(cam.visible_h);
                    const int cell_x = touch_preview ? touch_preview_x
                                                     : static_cast<int>(cam.x + pointer_lx / cam.zoom) / city_cell_px;
                    const int cell_y = touch_preview ? touch_preview_y
                                                     : static_cast<int>(cam.y + pointer_ly / cam.zoom) / city_cell_px;
                    const int sx = static_cast<int>((cell_x * city_cell_px - cam.x) * cam.zoom);
                    const int sy = static_cast<int>((cell_y * city_cell_px - cam.y) * cam.zoom);
                    const viewer::GhostSeed seed = viewer::ghost_seed(tool, forum_grade, workshop_goods);
                    const formats::PL8Frame* picture = nullptr;
                    if (seed.tile == 0) {
                        if (have_icons && toolbar_icons.frames.size() > 1) picture = &toolbar_icons.frames[1];
                    } else {
                        const formats::PL8Sheet& sheet = seed.tile >= 0xC8 ? sprites.buildings : sprites.variants;
                        const size_t index = static_cast<size_t>(seed.tile >= 0xC8 ? seed.tile - 0xC8 : seed.tile);
                        if (index < sheet.frames.size()) picture = &sheet.frames[index];
                    }
                    if (picture)
                        viewer::draw_ghost_frame(frame, kLogicalW, floor_h, *picture, sprites.palette, sx,
                                                 std::max(0, sy - static_cast<int>(seed.rise * cam.zoom)), cam.zoom);
                    else if (seed.tile == 0)
                        viewer::draw_dashed_frame(frame, kLogicalW, floor_h, sx, sy, static_cast<int>(city_cell_px * cam.zoom),
                                                  static_cast<int>(city_cell_px * cam.zoom));
                    // Gaius's own (guidance.hpp): which cells of the footprint are in the way. A cell past the edge of
                    // the map is off the screen, so it shows as a red line along that edge instead.
                    const int size = static_cast<int>(city_cell_px * cam.zoom);
                    const int line = std::max(1, static_cast<int>(cam.zoom));
                    const auto on_bar = [&](int px, int py) { return toolbar.contains(px, py); };
                    for (const auto& [bx, by] : viewer::blocked_cells(state.city, tool, forum_grade, cell_x, cell_y)) {
                        const int in_x = std::clamp(bx, 0, model::kCityW - 1), in_y = std::clamp(by, 0, model::kCityH - 1);
                        int mx = static_cast<int>((in_x * city_cell_px - cam.x) * cam.zoom);
                        int my = static_cast<int>((in_y * city_cell_px - cam.y) * cam.zoom);
                        if (in_x == bx && in_y == by) {
                            viewer::draw_blocked_mark(frame, kLogicalW, floor_h, mx, my, size, line, on_bar);
                            continue;
                        }
                        // A filled strip, four lines thick, on the outer side of the map's last cell.
                        const int thick = 4 * line;
                        const int sw = bx != in_x ? thick : size, sh = by != in_y ? thick : size;
                        if (bx > in_x) mx += size - thick;
                        if (by > in_y) my += size - thick;
                        for (int oy = 0; oy < sh; oy += line)
                            for (int ox = 0; ox < sw; ox += line)
                                viewer::draw_blocked_mark(frame, kLogicalW, floor_h, mx + ox, my + oy, line, line,
                                                          on_bar);
                    }
                    // 0x2141D: the cost, 1 to 3 digits, at the cell's left two rows down (not for a Fort at the far right).
                    const std::string cost = std::to_string(systems::economy::construction_cost(tool, forum_grade));
                    if (have_font) ui::draw_game_text(frame, kLogicalW, floor_h, sx, sy + 2, cost.c_str(), 1, game_font);
                    // Gaius's own: the Forum type or goods chosen, under the footprint (above it near the bar).
                    std::string chosen = viewer::chosen_type_label(tool, forum_grade, workshop_goods);
                    if (tool == systems::construction::CommandId::Workshop)
                        chosen += viewer::made_suffix(viewer::workshops_made(state, workshop_goods),
                                                      ui::tr(viewer::made_word()));
                    if (!chosen.empty()) {
                        const ui::GameFont* label_font = have_font ? &game_font : nullptr;
                        const int bw = line_box_width(chosen, label_font);
                        const int side = static_cast<int>(viewer::command_footprint(tool, forum_grade).second * city_cell_px * cam.zoom);
                        int by = sy + side + 1;
                        if (by + 12 > static_cast<int>(cam.visible_h)) by = sy - static_cast<int>(seed.rise * cam.zoom) - 13;
                        draw_boxed_line(frame, {std::clamp(sx, 0, kLogicalW - bw), std::max(0, by), bw, 12}, chosen, label_font);
                    }
                }
                if (screen == Screen::Choice && choice_overlay()) {
                    const int hover_item =
                        pointer_lx >= 0 ? viewer::type_menu_item(pointer_lx, pointer_ly) : -1;
                    viewer::draw_type_menu(frame, kLogicalW, kLogicalH, interface_art, choice_forum, hover_item);
                }
            } else if (save_mode) {
                viewer::render_city_map_layer(state.city, layer, city_cell_px, cam.x, cam.y, cam.zoom, kLogicalW,
                                               kLogicalH, frame);
                // Toolbar draws over the map, as the original's panel does.
                // The map is still rendered full-frame so the click ->
                // world math stays a single uniform mapping; the panel
                // simply occludes the bottom, and handle_select_logical
                // keeps clicks there from reaching the occluded cells.
                ui::render(toolbar, tool_armed ? toolbar.index_of(kBuildTools[tool_index]) : -1, hovered,
                           viewer::heat_color, frame, kLogicalW, kLogicalH,
                           have_font ? &game_font : nullptr, have_icons ? &toolbar_icons : nullptr,
                           have_sprites ? &sprites.palette : nullptr, tool_text.c_str(), funds_text.c_str());
            } else {
                render_empire_frame(map, cam, frame);
            }
            if (save_mode && screen == Screen::City && !toolbar.original_bar())
                ui::render_strip(screen_tabs, 0, strip, frame, kLogicalW, kLogicalH, page_metrics, font);
            // Cells a drag passed over and left as a gap, framed in red until filled or a while has gone.
            if (save_mode && (screen == Screen::City || screen == Screen::Province) && !gap_marks.empty()) {
                const Uint32 now = SDL_GetTicks();
                const auto gone = std::remove_if(gap_marks.begin(), gap_marks.end(), [&](const GapMark& g) {
                    const uint8_t t = g.province
                                          ? state.empire.cells[static_cast<size_t>(g.y) * systems::province::kMapW + g.x] & 0x7F
                                          : state.city.tile[g.y][g.x];
                    return now >= g.until || t != g.tile;
                });
                gap_marks.erase(gone, gap_marks.end());
                const bool province = screen == Screen::Province;
                const Camera& view = province ? pcam : cam;
                const int px = province ? render::kProvincePx : city_cell_px;
                const int size = static_cast<int>(px * view.zoom);
                const int line = std::max(2, static_cast<int>(view.zoom) * 2);
                for (const GapMark& g : gap_marks) {
                    if (g.province != province) continue;
                    viewer::draw_blocked_mark(frame, kLogicalW, kLogicalH, static_cast<int>((g.x * px - view.x) * view.zoom),
                                              static_cast<int>((g.y * px - view.y) * view.zoom), size, line,
                                              [&](int sx, int sy) {
                                                  return province ? province_panel_contains(sx, sy) : toolbar.contains(sx, sy);
                                              });
                }
            }
            // The tutorial: a gold frame on the button to press next and on the province cells the step points at, and
            // the step's goal on a line above the bar.
            const std::string tutorial_goal = save_mode ? tutorial_goal_text() : std::string();
            const std::string tutorial_keep = save_mode ? tutorial_reserve_text() : std::string();
            // A road or the Highway in hand on the province map: where it can start and where it has to go, framed in
            // gold (a player led the Highway to a town, taking it for the city).
            if (save_mode && screen == Screen::Province && province_armed) {
                const int id = kProvinceCommands[province_command].id;
                if (id == viewer::kProvinceHighway || id == viewer::kProvinceRoad) {
                    const bool highway = id == viewer::kProvinceHighway;
                    const int cell = static_cast<int>(render::kProvincePx * pcam.zoom);
                    for (const auto& [cx, cy] : viewer::province_marks(state, highway, !highway, true)) {
                        const ui::Rect r{static_cast<int>((cx * render::kProvincePx - pcam.x) * pcam.zoom),
                                         static_cast<int>((cy * render::kProvincePx - pcam.y) * pcam.zoom), cell, cell};
                        viewer::draw_tutorial_frame(frame, kLogicalW, kLogicalH, r, (SDL_GetTicks() / 400) % 2 == 0, 2,
                                                    static_cast<int>(pcam.visible_h));
                        // The city by name: the native towns look much like it.
                        const uint8_t t = state.empire.cells[static_cast<size_t>(cy) * systems::province::kMapW + cx] & 0x7F;
                        if (t != systems::province::kCityTile || !font) continue;
                        const char* name = ui::tr("Your city");
                        const int tw = ui::game_text_width(name, 1, *font);
                        const int tx = std::clamp(r.x + cell / 2 - tw / 2, 2, kLogicalW - tw - 2);
                        const int ty = r.y >= 13 ? r.y - 12 : r.y + cell + 4;
                        if (r.x + cell > 0 && r.x < kLogicalW && ty >= 0 && ty + 10 <= static_cast<int>(pcam.visible_h))
                            ui::draw_game_text(frame, kLogicalW, kLogicalH, tx, ty, name, 1, *font);
                    }
                }
            }
            if (!tutorial_goal.empty()) {
                using Command = systems::construction::CommandId;
                const bool bright = (SDL_GetTicks() / 400) % 2 == 0;
                const Command want = viewer::tutorial_city_command(settings.tutorial_step, tutorial_census);
                const int province_want = viewer::tutorial_province_command(settings.tutorial_step);
                ui::Rect target{};
                if (screen == Screen::City) {
                    // Not once the command is the one in hand.
                    const bool chosen = tool_armed && kBuildTools[tool_index] == want;
                    const int button = chosen ? -1 : viewer::tutorial_bar_button(toolbar, want);
                    if (button >= 0)
                        target = toolbar.button(button);
                    else if (!toolbar.original_bar() && (want == Command::GoToProvince || want == Command::GoToForum) &&
                             strip.tabs.size() > 3)
                        target = strip.tabs[want == Command::GoToProvince ? 1 : 3];
                } else {
                    // The province view: the step's own command there, else the way to where the step is done.
                    const bool chosen = province_want != 0 && province_armed &&
                                        kProvinceCommands[province_command].id == province_want;
                    const bool wanted = !chosen && (province_want != 0 || want != Command::NoAction);
                    if (wanted && province_orig()) {
                        for (int i = 0; i < province_toolbar.count(); ++i) {
                            const ui::BarButton b = province_toolbar.entry(i);
                            const bool match = province_want != 0 ? b.kind == ui::BarKind::Province && b.province == province_want
                                               : want == Command::GoToForum ? b.kind == ui::BarKind::Go
                                                                            : b.kind == ui::BarKind::Back;
                            if (match) target = province_toolbar.button(i);
                        }
                    } else if (wanted && province_want != 0) {
                        for (int i = 0; i < kProvinceCommandCount && i < static_cast<int>(province_bar.buttons.size()); ++i)
                            if (kProvinceCommands[i].id == province_want) target = province_bar.buttons[static_cast<size_t>(i)];
                    } else if (wanted && strip.tabs.size() > 3) {
                        target = strip.tabs[want == Command::GoToForum ? 3 : 0];
                    }
                    const int cell = static_cast<int>(render::kProvincePx * pcam.zoom);
                    for (const auto& [cx, cy] : tutorial_marks)
                        viewer::draw_tutorial_frame(frame, kLogicalW, kLogicalH,
                                                    ui::Rect{static_cast<int>((cx * render::kProvincePx - pcam.x) * pcam.zoom),
                                                             static_cast<int>((cy * render::kProvincePx - pcam.y) * pcam.zoom), cell, cell},
                                                    bright, 2, static_cast<int>(pcam.visible_h));
                }
                if (target.w > 0) viewer::draw_tutorial_frame(frame, kLogicalW, kLogicalH, target, bright);
                const ui::Rect box = tutorial_goal_box(tutorial_goal);
                const bool over = pointer_lx >= 0 && box.contains(pointer_lx, pointer_ly);
                for (int y = box.y; y < box.y + box.h; ++y)
                    for (int x = box.x; x < box.x + box.w; ++x) {
                        if (x < 0 || y < 0 || x >= kLogicalW || y >= kLogicalH) continue;
                        const bool edge = y == box.y || x == box.x || y == box.y + box.h - 1 || x == box.x + box.w - 1;
                        const size_t i = (static_cast<size_t>(y) * kLogicalW + x) * 3;
                        // The pages' own ground under the game's font, which is drawn for it.
                        frame[i] = edge ? (over ? 255 : 212) : 74;
                        frame[i + 1] = edge ? (over ? 226 : 165) : 70;
                        frame[i + 2] = edge ? (over ? 110 : 55) : 52;
                    }
                if (font)
                    ui::draw_game_text(frame, kLogicalW, kLogicalH, box.x + 5, box.y + 2, tutorial_goal.c_str(), 1, *font);
                else
                    ui::draw_text(frame, kLogicalW, kLogicalH, box.x + 5, box.y + 2, tutorial_goal.c_str(), 1,
                                  formats::RGB{242, 210, 122});
                // What the steps ahead still cost, above it: red-edged once the treasury holds less.
                if (const std::string keep = tutorial_reserve_text(); !keep.empty()) {
                    ui::Rect above = tutorial_goal_box(keep);
                    above.y -= 13;
                    const bool is_short = model::global_word(state, systems::economy::kFunds) <
                                          viewer::tutorial_reserve(settings.tutorial_step, tutorial_census);
                    for (int y = above.y; y < above.y + above.h; ++y)
                        for (int x = above.x; x < above.x + above.w; ++x) {
                            if (x < 0 || y < 0 || x >= kLogicalW || y >= kLogicalH) continue;
                            const bool edge = y == above.y || x == above.x || y == above.y + above.h - 1 ||
                                              x == above.x + above.w - 1;
                            const size_t i = (static_cast<size_t>(y) * kLogicalW + x) * 3;
                            frame[i] = edge ? (is_short ? 224 : 150) : 74;
                            frame[i + 1] = edge ? (is_short ? 64 : 124) : 70;
                            frame[i + 2] = edge ? (is_short ? 48 : 60) : 52;
                        }
                    if (font)
                        ui::draw_game_text(frame, kLogicalW, kLogicalH, above.x + 5, above.y + 2, keep.c_str(), 1, *font);
                    else
                        ui::draw_text(frame, kLogicalW, kLogicalH, above.x + 5, above.y + 2, keep.c_str(), 1,
                                      formats::RGB{242, 210, 122});
                }
            }
            // 0x278A8: the new year's banner, under a message. The main loop (0xFA60) draws it on whichever of the two
            // maps is up, right after 0x21EBF has left that map's minimap out for it.
            if (save_mode && have_interface_art && sim.year_banner > 0 && (screen == Screen::City || screen == Screen::Province))
                viewer::draw_year_banner(frame, kLogicalW, kLogicalH, interface_art, sim.year);
            if (save_mode && message_visible()) {
                // 0x279AC: the message's two 28-character lines.
                const std::string& t = sim.messages.current.text;
                if (have_interface_art) {
                    viewer::draw_message_box(frame, kLogicalW, kLogicalH, interface_art, t);
                } else {
                    const ui::Rect box = kMessageBoxPlain;
                    for (int y = box.y; y < box.y + box.h; ++y) {
                        for (int x = box.x; x < box.x + box.w; ++x) {
                            const size_t i = (static_cast<size_t>(y) * kLogicalW + x) * 3;
                            const bool edge = y == box.y || x == box.x || y == box.y + box.h - 1 || x == box.x + box.w - 1;
                            frame[i] = edge ? 140 : 58;
                            frame[i + 1] = edge ? 132 : 55;
                            frame[i + 2] = edge ? 100 : 40;
                        }
                    }
                    const std::string line1 = viewer::message_line(t, 0), line2 = viewer::message_line(t, 1);
                    for (const auto& [line, y] : {std::pair<const std::string&, int>{line1, box.y + 3},
                                                  std::pair<const std::string&, int>{line2, box.y + 15}}) {
                        if (font)
                            ui::draw_game_text(frame, kLogicalW, kLogicalH, box.x + 4, y, line.c_str(), 1, *font);
                        else
                            ui::draw_text(frame, kLogicalW, kLogicalH, box.x + 4, y, line.c_str(), 1,
                                          formats::RGB{232, 226, 200});
                    }
                }
            }
            if (help_command >= 0)
                viewer::draw_help_box(frame, kLogicalW, kLogicalH, interface_art, sprites.buildings, help_command);
            // A line of feedback for a moment ("Quicksaved"), and the reason time is stopped while the player is away.
            // On a touch screen the keyboard covers the name dialog, so the name as typed is shown at the top too.
            const bool naming_on_touch = save_mode && screen == Screen::NameEntry && has_touch;
            // Not over a tutorial page's title; the line stands again once the page is read.
            if (save_mode && (naming_on_touch || focus_paused || (toast_live() && !toasts_held && screen != Screen::Tutorial))) {
                const std::string line = naming_on_touch ? ui::trimmed_name(ui::name_text(name_entry)) + "_"
                                         : focus_paused  ? std::string(ui::tr("Paused"))
                                                         : toast_text;
                                const bool on_map = screen == Screen::City || screen == Screen::Province;
                const int floor_y = on_map ? static_cast<int>((screen == Screen::Province ? pcam : cam).visible_h) : kLogicalH;
                // On a map above the bar (and above the tutorial's goal line when that is showing); on any other screen
                // at the top, where it cannot cover a page's buttons (an autosave's toast hid the promotion's Accept).
                const ui::Rect box = naming_on_touch || !on_map
                                         ? ui::Rect{4, 2, line_box_width(line, font), 12}
                                         : ui::Rect{4, floor_y - 14 - (tutorial_goal.empty() ? 0 : 14) - (tutorial_keep.empty() ? 0 : 13), line_box_width(line, font), 12};
                toast_box = box;
                draw_boxed_line(frame, box, line, font);
            }
            // The pointer. Gaius's is the system's (cursor.hpp). The original's, an orange arrow (POINTERS frame 0), is
            // drawn into the picture over everything, and the system's goes while it is there; with a command chosen the
            // cost ghost takes its place on the map (where the captures show no arrow).
            const bool original_cursor = settings.cursor == ui::CursorStyle::Original && have_icons && have_sprites;
            const bool ghost_cursor = province_pricing || (save_mode && have_sprites && screen == Screen::City &&
                                                          tool_armed && pointer_lx >= 0 &&
                                                          !toolbar.contains(pointer_lx, pointer_ly));
            const bool hide_system_cursor = pointer_lx >= 0 && (original_cursor || ghost_cursor);
            if (hide_system_cursor != system_cursor_hidden) {
                SDL_ShowCursor(hide_system_cursor ? SDL_DISABLE : SDL_ENABLE);
                system_cursor_hidden = hide_system_cursor;
            }
            if (save_mode && !original_cursor && !ghost_cursor && !screenshot_path.empty() && test_hover_x >= 0 &&
                pointer_lx >= 0) {
                // A headless capture has no system pointer: draw Gaius's at 16 pixels, to see where it is.
                const viewer::CursorImage c = viewer::render_cursor(16);
                for (int iy = 0; iy < c.size; ++iy)
                    for (int ix = 0; ix < c.size; ++ix) {
                        const uint8_t* p = &c.rgba[(static_cast<size_t>(iy) * c.size + ix) * 4];
                        const int x = pointer_lx - c.hot_x + ix, y = pointer_ly - c.hot_y + iy;
                        if (p[3] == 0 || x < 0 || y < 0 || x >= kLogicalW || y >= kLogicalH) continue;
                        uint8_t* d = &frame[(static_cast<size_t>(y) * kLogicalW + x) * 3];
                        for (int k = 0; k < 3; ++k) d[k] = static_cast<uint8_t>((p[k] * p[3] + d[k] * (255 - p[3])) / 255);
                    }
            }
            if (save_mode && original_cursor && !province_pricing && pointer_lx >= 0 &&
                (screenshot_path.empty() || test_hover_x >= 0) && !toolbar_icons.frames.empty() &&
                !toolbar_icons.frames[0].pixels.empty() && !(screen == Screen::City && tool_armed && !toolbar.contains(pointer_lx, pointer_ly))) {
                // On the province map in scroll mode the routine draws the dashed frame, or 0x2E / 0x2F while a
                // Cohort order waits for its Cohort / its destination (overlays.hpp, findings section 52), at the
                // pointer as it draws the arrow.
                size_t pointer_frame = 0;
                if (screen == Screen::Province) {
                    const bool over_bar = province_orig() ? province_toolbar.contains(pointer_lx, pointer_ly)
                                                          : province_bar.frame.contains(pointer_lx, pointer_ly);
                    const int id = kProvinceCommands[province_command].id;
                    const int stage = id >= 30 && id <= 33 ? (order_cohort < 0 ? 1 : 2) : 0;
                    pointer_frame = static_cast<size_t>(viewer::original_pointer_frame(province_armed && !over_bar, stage));
                    if (pointer_frame >= toolbar_icons.frames.size() || toolbar_icons.frames[pointer_frame].pixels.empty())
                        pointer_frame = 0;
                }
                const formats::PL8Frame& arrow = toolbar_icons.frames[pointer_frame];
                for (int iy = 0; iy < arrow.height; ++iy)
                    for (int ix = 0; ix < arrow.width; ++ix) {
                        const uint8_t idx = arrow.pixels[static_cast<size_t>(iy) * arrow.width + ix];
                        const int x = pointer_lx + ix, y = pointer_ly + iy;
                        if (idx == 0 || x >= kLogicalW || y >= kLogicalH) continue;
                        const formats::RGB c = sprites.palette.colors[idx];
                        const size_t i = (static_cast<size_t>(y) * kLogicalW + x) * 3;
                        frame[i] = c.r;
                        frame[i + 1] = c.g;
                        frame[i + 2] = c.b;
                    }
            }
            // The touch buttons for what is on show (they take effect on the next frame's taps).
            if (has_touch && save_mode) {
                ui::HudState h;
                h.map = help_command < 0 && (screen == Screen::City || screen == Screen::Province);
                h.running = time_running;
                h.speed = sim.speed;
                h.armed = h.map && (screen == Screen::City ? tool_armed : province_armed);
                h.undo = h.map && touch_undo && !drag_undo.empty();
                const bool previewing = touch_preview_x >= 0 && touch_preview_tool == tool_index;
                const bool own_page = screen == Screen::Forum || screen == Screen::Maps || screen == Screen::EmpireMap;
                const bool other_page = screen == Screen::ForumHall || screen == Screen::Files ||
                                        screen == Screen::Settings || screen == Screen::NameEntry ||
                                        screen == Screen::Tutorial || screen == Screen::Choice || screen == Screen::News;
                int ww = 0, wh = 0;
                window.physical_size(&ww, &wh);
                const bool beside = !ui::hud_layout(ww, wh, h).overlay;
                h.back = help_command >= 0 || own_page || (beside && other_page) || h.armed ||
                         (h.map && screen == Screen::City && previewing) ||
                         (screen == Screen::Province && (order_cohort >= 0 || patrol_x >= 0));
                hud = ui::hud_layout(ww, wh, h);
                window.set_margins(hud.margin_left, hud.margin_right);
                std::vector<platform::Patch> patches;
                const int held = long_press.fingers == 1
                                     ? ui::hud_hit(hud, static_cast<int>(long_press.x), static_cast<int>(long_press.y))
                                     : -1;
                for (size_t i = 0; i < hud.items.size(); ++i) {
                    const ui::HudItem& item = hud.items[i];
                    patches.push_back({item.r.x, item.r.y, item.r.w, item.r.h, ui::kHudPicturePx,
                                       ui::hud_picture(item.id, h, &hud_stone, static_cast<int>(i) == held)});
                }
                window.set_patches(std::move(patches));
            }
            std::vector<uint8_t> window_shot;
            if (test_script_next < test_script.size() && test_script[test_script_next].frame <= frame_count &&
                test_script[test_script_next].kind == viewer::ScriptStep::WinShot)
                window.capture_next(&window_shot);
            window.present_rgb24(frame);
            // --capture-dir: the picture just shown, every few seconds and only when it has changed.
            if (!capture_dir.empty() && !focus_paused && frame.size() == static_cast<size_t>(kLogicalW) * kLogicalH * 3 &&
                (capture_count == 0 || SDL_GetTicks() - last_capture_ms >= static_cast<Uint32>(capture_every * 1000.0)) &&
                frame != last_capture) {
                last_capture_ms = SDL_GetTicks();
                last_capture = frame;
                const std::time_t now = std::time(nullptr);
                char stamp[32];
                std::strftime(stamp, sizeof stamp, "%H%M%S", std::localtime(&now));
                char name[64];
                std::snprintf(name, sizeof name, "%s_%05d.png", stamp, capture_count++);
                stbi_write_png((fs::path(capture_dir) / name).string().c_str(), kLogicalW, kLogicalH, 3, frame.data(),
                               kLogicalW * 3);
            }
            platform::web::tick();  // the browser build: write the player's files and saves back now and then
            // Stopped because the player is away: no need to draw at the display's rate.
            if (focus_paused && screenshot_path.empty()) SDL_Delay(30);
#if defined(__ANDROID__)
            // Nobody touching the screen for a second: half the frames are plenty (the game steps by the clock,
            // the original's own frames are 66 ms), and the battery lasts longer.
            if (platform::ms_since_input() > 1000) SDL_Delay(16);
#endif
            // The Settings screen's frame rate: vsync, or a cap (SDL_Delay).
            if (settings.frame_cap > 0 && screenshot_path.empty()) {
                const Uint32 target = 1000 / static_cast<Uint32>(settings.frame_cap);
                const Uint32 spent = SDL_GetTicks() - last_frame_ms;
                if (spent < target) SDL_Delay(target - spent);
            }
            last_frame_ms = SDL_GetTicks();
            if (quit_requested) running = false;
            // --control: the steps that wait for the frame's end.
            for (const auto& [verb, arg] : control_end) {
                if (verb == "shot") {
                    stbi_write_png(arg.c_str(), kLogicalW, kLogicalH, 3, frame.data(), kLogicalW * 3);
                } else if (verb == "save") {
                    write_state(arg);
                } else if (verb == "ack") {
                    control.ack(arg);
                } else if (verb == "state") {
                    static const char* const kScreenNames[] = {
                        "City", "Province", "Maps", "ForumHall", "Forum", "Promotion", "Battle", "Ending", "Start",
                        "Files", "Notice", "EmpireMap", "NameEntry", "Settings", "Choice", "News", "Tutorial", "Arrival"};
                    const auto g = [&](uint16_t ds) { return static_cast<int>(model::global_word(state, ds)); };
                    namespace adm = systems::administration;
                    const auto quote = [](std::string s) {
                        std::string o = "\"";
                        for (char c : s) {
                            if (c == '"' || c == '\\') o += '\\';
                            if (static_cast<unsigned char>(c) >= 32) o += c;
                        }
                        return o + "\"";
                    };
                    std::ofstream js(arg + ".tmp", std::ios::binary);
                    js << "{\n  \"screen\": " << quote(kScreenNames[static_cast<int>(screen)])
                       << ",\n  \"frame\": " << frame_count << ",\n  \"time_running\": " << (time_running ? "true" : "false")
                       << ",\n  \"run_left\": " << control.budget << ",\n  \"year\": " << sim.year
                       << ",\n  \"month\": " << sim.month + 1 << ",\n  \"funds\": " << g(systems::economy::kFunds)
                       << ",\n  \"population\": " << 4 * sim.population_units << ",\n  \"rank\": " << g(adm::kRank)
                       << ",\n  \"ratings\": {\"peace\": " << g(adm::kPeace) << ", \"culture\": " << g(adm::kCulture)
                       << ", \"prosperity\": " << g(adm::kProsperity) << ", \"empire\": " << g(adm::kEmpire)
                       << ", \"average\": " << g(adm::kAverage) << "}"
                       << ",\n  \"speed\": " << sim.speed
                       << ",\n  \"message\": " << quote(sim.messages.showing() ? sim.messages.current.text : std::string())
                       << ",\n  \"toast\": " << quote(toast_live() ? toast_text : std::string())
                       << ",\n  \"tool\": " << quote(tool_armed ? systems::construction::command_name(kBuildTools[tool_index]) : "")
                       << ",\n  \"tutorial\": " << (settings.tutorial ? settings.tutorial_step : -1)
                       << ",\n  \"city_view\": {\"x\": " << static_cast<int>(cam.x) << ", \"y\": " << static_cast<int>(cam.y)
                       << ", \"zoom\": " << cam.zoom << ", \"cell_px\": " << city_cell_px
                       << ", \"visible_h\": " << static_cast<int>(cam.visible_h) << "}"
                       << ",\n  \"province_view\": {\"x\": " << static_cast<int>(pcam.x) << ", \"y\": "
                       << static_cast<int>(pcam.y) << ", \"zoom\": " << pcam.zoom << ", \"cell_px\": " << render::kProvincePx << "}"
                       << "\n}\n";
                    js.close();
                    std::error_code rename_error;
                    fs::rename(arg + ".tmp", arg, rename_error);
                }
            }
            control_end.clear();
            while (test_script_next < test_script.size() && test_script[test_script_next].frame <= frame_count &&
                   (test_script[test_script_next].kind == viewer::ScriptStep::Shot ||
                    test_script[test_script_next].kind == viewer::ScriptStep::WinShot)) {
                const std::string& shot = test_script[test_script_next].text;
                if (test_script[test_script_next].kind == viewer::ScriptStep::Shot) {
                    stbi_write_png(shot.c_str(), kLogicalW, kLogicalH, 3, frame.data(), kLogicalW * 3);
                } else {
                    int ww = 0, wh = 0;
                    window.physical_size(&ww, &wh);
                    if (window_shot.size() == static_cast<size_t>(ww) * wh * 3)
                        stbi_write_png(shot.c_str(), ww, wh, 3, window_shot.data(), ww * 3);
                }
                std::printf("--test-script: frame %d -> %s\n", frame_count, shot.c_str());
                ++test_script_next;
            }
            ++frame_count;

            if (screenshot_frames > 0 && frame_count >= screenshot_frames) {
                if (!screenshot_path.empty()) {
                    stbi_write_png(screenshot_path.c_str(), kLogicalW, kLogicalH, 3, frame.data(), kLogicalW * 3);
                    std::printf("wrote screenshot to %s after %d frame(s)\n", screenshot_path.c_str(), frame_count);
                }
                running = false;
            }
        }
        write_away_save();  // closing the window or Exit: what was built since the last save is not lost
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fatal: %s\n", e.what());
        SDL_Quit();
        return 4;
    }

    if (gaius_cursor) SDL_FreeCursor(gaius_cursor);
    platform::web::flush_storage();
    SDL_Quit();
    return 0;
}
