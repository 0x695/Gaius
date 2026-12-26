// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/window.hpp"

#include <SDL.h>

#include "platform/web.hpp"

#if defined(_WIN32)
#include <SDL_syswm.h>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace gaius::platform {

namespace {

#if defined(_WIN32)
// Whether Windows is set to dark mode for apps (Settings > Personalization > Colors).
bool windows_apps_use_dark_theme() {
    DWORD light = 1, size = sizeof(light);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size) != ERROR_SUCCESS)
        return false;
    return light == 0;
}

// The title bar follows the system's theme: DWMWA_USE_IMMERSIVE_DARK_MODE (20; 19 before Windows 10 20H1), asked of
// dwmapi at run time so older systems and other toolchains still link.
void follow_system_title_bar(SDL_Window* window) {
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (!SDL_GetWindowWMInfo(window, &info) || info.subsystem != SDL_SYSWM_WINDOWS) return;
    HWND hwnd = info.info.win.window;
    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    if (!dwm) return;
    using SetAttribute = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    auto set_attribute = reinterpret_cast<SetAttribute>(reinterpret_cast<void*>(GetProcAddress(dwm, "DwmSetWindowAttribute")));
    if (set_attribute) {
        const BOOL dark = windows_apps_use_dark_theme() ? TRUE : FALSE;
        if (FAILED(set_attribute(hwnd, 20, &dark, sizeof(dark)))) set_attribute(hwnd, 19, &dark, sizeof(dark));
        // Repaint the frame now rather than at the next resize.
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
    FreeLibrary(dwm);
}
#else
void follow_system_title_bar(SDL_Window*) {}
#endif

}  // namespace

void keep_screen_on(bool on) {
#if defined(__ANDROID__)
    if (on == (SDL_IsScreenSaverEnabled() == SDL_FALSE)) return;
    if (on) {
        SDL_DisableScreenSaver();
    } else {
        SDL_EnableScreenSaver();
    }
#else
    (void)on;
#endif
}

Window::Window(const std::string& title, int logical_w, int logical_h, int initial_w, int initial_h,
               WindowMode mode)
    : logical_w_(logical_w), logical_h_(logical_h), mode_(mode) {
    if (SDL_WasInit(SDL_INIT_VIDEO) == 0) {
        if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
            throw std::runtime_error(std::string("platform::Window: SDL_InitSubSystem failed: ") + SDL_GetError());
        }
    }

    uint32_t flags = SDL_WINDOW_RESIZABLE;
#if defined(__ANDROID__)
    // A phone has no windows: every screen, the first one included, is immersive (SDL hides the
    // status and navigation bars, sticky, for a fullscreen window), and Back comes to the game
    // as a key instead of closing the activity.
    mode_ = mode = WindowMode::Fullscreen;
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
#endif
    if (mode == WindowMode::Borderless) flags |= SDL_WINDOW_BORDERLESS;
    if (mode == WindowMode::Fullscreen) flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;

    window_ = SDL_CreateWindow(title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, initial_w, initial_h,
                                flags);
    if (!window_) throw std::runtime_error(std::string("platform::Window: SDL_CreateWindow failed: ") + SDL_GetError());
    follow_system_title_bar(window_);

    renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!renderer_) {
        // Fall back to software rendering -- important for headless/CI
        // environments (e.g. SDL_VIDEODRIVER=dummy) and low-end targets
        // like Raspberry Pi where an accelerated driver might not be
        // available at all.
        renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_SOFTWARE);
    }
    if (!renderer_) throw std::runtime_error(std::string("platform::Window: SDL_CreateRenderer failed: ") + SDL_GetError());

    texture_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGB24, SDL_TEXTUREACCESS_STREAMING, logical_w_, logical_h_);
    if (!texture_) throw std::runtime_error(std::string("platform::Window: SDL_CreateTexture failed: ") + SDL_GetError());

    recompute_viewport();
}

Window::~Window() {
    if (patch_texture_) SDL_DestroyTexture(patch_texture_);
    if (texture_) SDL_DestroyTexture(texture_);
    if (renderer_) SDL_DestroyRenderer(renderer_);
    if (window_) SDL_DestroyWindow(window_);
}

void Window::set_icon(const uint32_t* pixels, int size) {
    // SDL copies the pixels when it sets the icon, so the surface can go at once.
    SDL_Surface* surface = SDL_CreateRGBSurfaceFrom(const_cast<uint32_t*>(pixels), size, size, 32, size * 4, 0x000000FFu,
                                                    0x0000FF00u, 0x00FF0000u, 0xFF000000u);
    if (!surface) return;
    SDL_SetWindowIcon(window_, surface);
    SDL_FreeSurface(surface);
}

void Window::set_mode(WindowMode mode) {
    mode_ = mode;
    switch (mode) {
        case WindowMode::Windowed:
            SDL_SetWindowFullscreen(window_, 0);
            SDL_SetWindowBordered(window_, SDL_TRUE);
            break;
        case WindowMode::Borderless:
            SDL_SetWindowFullscreen(window_, 0);
            SDL_SetWindowBordered(window_, SDL_FALSE);
            break;
        case WindowMode::Fullscreen:
            SDL_SetWindowFullscreen(window_, SDL_WINDOW_FULLSCREEN_DESKTOP);
            break;
    }
    recompute_viewport();
}

void Window::set_vsync(bool on) { SDL_RenderSetVSync(renderer_, on ? 1 : 0); }

void Window::resize(int w, int h) {
    if (mode_ != WindowMode::Windowed) return;  // fullscreen/borderless follow the desktop size
    SDL_SetWindowSize(window_, w, h);
    recompute_viewport();
}

void Window::physical_size(int* w, int* h) const { SDL_GetWindowSize(window_, w, h); }

void Window::recompute_viewport() {
    int pw, ph;
    physical_size(&pw, &ph);
    if (pw <= 0 || ph <= 0) return;

    // Letterbox: fit logical_w x logical_h into pw x ph preserving aspect ratio.
    const int usable = std::max(1, pw - margin_left_ - margin_right_);
    double scale = std::min(static_cast<double>(usable) / logical_w_, static_cast<double>(ph) / logical_h_);
    viewport_w_ = static_cast<int>(logical_w_ * scale);
    viewport_h_ = static_cast<int>(logical_h_ * scale);
    viewport_x_ = margin_left_ + (usable - viewport_w_) / 2;
    viewport_y_ = (ph - viewport_h_) / 2;
}

void Window::present_rgb24(const std::vector<uint8_t>& rgb) {
    // In the browser the page decides how big the canvas is; follow it.
    int page_w = 0, page_h = 0;
    if (web::page_canvas_size(&page_w, &page_h)) {
        int w = 0, h = 0;
        SDL_GetWindowSize(window_, &w, &h);
        if (w != page_w || h != page_h) SDL_SetWindowSize(window_, page_w, page_h);
    }
    recompute_viewport();  // cheap; handles window resizes without a separate event hookup

    void* pixels = nullptr;
    int pitch = 0;
    if (SDL_LockTexture(texture_, nullptr, &pixels, &pitch) != 0) {
        throw std::runtime_error(std::string("platform::Window: SDL_LockTexture failed: ") + SDL_GetError());
    }
    size_t row_bytes = static_cast<size_t>(logical_w_) * 3;
    for (int y = 0; y < logical_h_; ++y) {
        std::memcpy(static_cast<uint8_t*>(pixels) + static_cast<size_t>(y) * pitch, rgb.data() + y * row_bytes,
                    row_bytes);
    }
    SDL_UnlockTexture(texture_);

    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);  // letterbox bars
    SDL_RenderClear(renderer_);

    SDL_Rect dst{viewport_x_, viewport_y_, viewport_w_, viewport_h_};
    SDL_RenderCopy(renderer_, texture_, nullptr, &dst);
    for (const Patch& p : patches_) {
        if (p.src <= 0 || p.rgb.size() < static_cast<size_t>(p.src) * p.src * 3) continue;
        if (!patch_texture_ || patch_src_ != p.src) {
            if (patch_texture_) SDL_DestroyTexture(patch_texture_);
            patch_texture_ =
                SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGB24, SDL_TEXTUREACCESS_STATIC, p.src, p.src);
            patch_src_ = p.src;
        }
        if (!patch_texture_) break;
        SDL_UpdateTexture(patch_texture_, nullptr, p.rgb.data(), p.src * 3);
        const SDL_Rect at{p.x, p.y, p.w, p.h};
        SDL_RenderCopy(renderer_, patch_texture_, nullptr, &at);
    }
    if (capture_) {
        int pw = 0, ph = 0;
        physical_size(&pw, &ph);
        capture_->assign(static_cast<size_t>(pw) * ph * 3, 0);
        if (SDL_RenderReadPixels(renderer_, nullptr, SDL_PIXELFORMAT_RGB24, capture_->data(), pw * 3) != 0)
            capture_->clear();
        capture_ = nullptr;
    }
    SDL_RenderPresent(renderer_);
}

void Window::set_margins(int left, int right) {
    margin_left_ = left;
    margin_right_ = right;
    recompute_viewport();
}

bool Window::window_to_logical(int win_x, int win_y, int* logical_x, int* logical_y) const {
    if (win_x < viewport_x_ || win_y < viewport_y_ || win_x >= viewport_x_ + viewport_w_ ||
        win_y >= viewport_y_ + viewport_h_) {
        return false;  // in the letterbox padding
    }
    *logical_x = (win_x - viewport_x_) * logical_w_ / viewport_w_;
    *logical_y = (win_y - viewport_y_) * logical_h_ / viewport_h_;
    return true;
}

void Window::logical_to_window(int logical_x, int logical_y, int* win_x, int* win_y) const {
    *win_x = viewport_x_ + (logical_x * viewport_w_ + viewport_w_ / 2) / logical_w_;
    *win_y = viewport_y_ + (logical_y * viewport_h_ + viewport_h_ / 2) / logical_h_;
}

}  // namespace gaius::platform
