// SPDX-License-Identifier: GPL-3.0-or-later
// Gaius — platform/window.hpp
//
// Thin SDL2 window/renderer wrapper implementing the resolution-
// independence architecture from GAIUS_MASTERPLAN.md section 5a:
// game/UI code always draws into a fixed-size LOGICAL framebuffer; this
// class is the only place that knows about the actual physical window
// size, scaling, and window mode. Nothing outside platform/ should ever
// call raw SDL windowing functions directly — this is the seam Phase 9
// (platform packaging) and any future renderer backend swap would need.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct SDL_Window;
struct SDL_Renderer;
struct SDL_Texture;

namespace gaius::platform {

enum class WindowMode {
    Windowed,
    Borderless,
    Fullscreen,
};

// A small picture drawn over the window itself, outside the logical framebuffer too: the touch buttons.
struct Patch {
    int x = 0, y = 0, w = 0, h = 0;  // where, in window pixels
    int src = 0;                     // the square source's side
    std::vector<uint8_t> rgb;        // src * src * 3
};

// A phone's screen stays on while this says so (Android; elsewhere it does nothing). SDL keeps it on
// from the start; the viewer lets it go while time is stopped.
void keep_screen_on(bool on);

class Window {
public:
    // logical_w/logical_h define the fixed coordinate space all drawing
    // happens in (see masterplan: "an internal logical-resolution
    // framebuffer... composited to an arbitrary physical window/display
    // size at draw time"). initial_w/initial_h are the starting physical
    // window size (ignored for Fullscreen).
    Window(const std::string& title, int logical_w, int logical_h, int initial_w, int initial_h,
           WindowMode mode = WindowMode::Windowed);
    ~Window();

    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    // The window's icon (taskbar, title bar, Alt+Tab): `size` x `size` pixels, one little-endian word each, bytes R, G, B, A.
    void set_icon(const uint32_t* pixels, int size);

    void set_mode(WindowMode mode);
    // Waiting for the display's refresh when presenting (on by default).
    void set_vsync(bool on);
    WindowMode mode() const { return mode_; }

    // No-op outside Windowed mode.
    void resize(int w, int h);

    int logical_width() const { return logical_w_; }
    int logical_height() const { return logical_h_; }

    // Uploads an RGB24 buffer (logical_w * logical_h * 3 bytes) as the
    // frame content, then presents it scaled to fit the current physical
    // window size with letterboxing (preserves aspect ratio -- never
    // stretches/distorts, per the "resolution independence" requirement).
    void present_rgb24(const std::vector<uint8_t>& rgb);
    // Window pixels the picture keeps clear of on the left and right (it is fitted and centred in what is left).
    void set_margins(int left, int right);
    // Drawn over every following frame until set again.
    void set_patches(std::vector<Patch> patches) { patches_ = std::move(patches); }
    // The next frame presented is also read back whole (RGB24, the window's size): --test-script's `winshot`.
    void capture_next(std::vector<uint8_t>* out) { capture_ = out; }

    // Converts a physical window coordinate (e.g. from a mouse/touch
    // event) into logical framebuffer coordinates, accounting for the
    // current letterbox scaling/offset. Returns false if the point falls
    // in the letterbox padding (outside the logical content area).
    bool window_to_logical(int win_x, int win_y, int* logical_x, int* logical_y) const;
    // The inverse: the window point at the middle of a logical pixel (scripted input, --test-script).
    void logical_to_window(int logical_x, int logical_y, int* win_x, int* win_y) const;

    void physical_size(int* w, int* h) const;

    SDL_Window* sdl_window() const { return window_; }

private:
    void recompute_viewport();

    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    SDL_Texture* texture_ = nullptr;
    SDL_Texture* patch_texture_ = nullptr;
    int patch_src_ = 0;
    std::vector<Patch> patches_;
    std::vector<uint8_t>* capture_ = nullptr;
    int margin_left_ = 0, margin_right_ = 0;
    int logical_w_, logical_h_;
    WindowMode mode_;

    // Cached letterbox viewport (physical pixels) recomputed on resize.
    int viewport_x_ = 0, viewport_y_ = 0, viewport_w_ = 0, viewport_h_ = 0;
};

}  // namespace gaius::platform
