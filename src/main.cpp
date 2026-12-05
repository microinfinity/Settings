/// @file main.cpp
/// @brief Obsidian Settings — Native C++20 GPU Wayland Settings Application on Nisaba.

#include "nisaba/gpu/gpu_device.hpp"
#include "nisaba/gpu/gpu_surface.hpp"
#include "nisaba/gpu/gpu_canvas.hpp"
#include "nisaba/color/color.hpp"
#include "nisaba/animation/ticker.hpp"

#ifdef NISABA_HAS_BACKEND_OS
#   include "nisaba/backend_os/platform.hpp"
#   include "nisaba/backend_os/window.hpp"
#endif

#ifdef NISABA_GLEW
#   include <GL/glew.h>
#else
#   include <GL/gl.h>
#endif

#include "settings/settings_app.hpp"
#include "settings/embedded_font.hpp"
#include "settings/services/asgard_config_service.hpp"
#include "settings/services/config_service.hpp"
#include "settings/services/power_service.hpp"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <thread>

using namespace nisaba;
using nisaba::gpu::GpuDevice;
using nisaba::gpu::GpuSurface;
using nisaba::gpu::GpuCanvas;

namespace {

std::optional<settings::SectionId> parse_section_arg(std::string raw) {
    while (!raw.empty() && raw.front() == '-') raw.erase(raw.begin());
    std::transform(raw.begin(), raw.end(), raw.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    using settings::SectionId;
    if (raw == "wifi" || raw == "wi-fi") return SectionId::Wifi;
    if (raw == "bluetooth" || raw == "bt") return SectionId::Bluetooth;
    if (raw == "ethernet" || raw == "wired") return SectionId::Ethernet;
    if (raw == "network" || raw == "net") return SectionId::Network;
    if (raw == "vpn") return SectionId::NetworkVpn;
    if (raw == "proxy") return SectionId::NetworkProxy;
    if (raw == "hotspot") return SectionId::NetworkHotspot;
    if (raw == "display" || raw == "displays") return SectionId::Display;
    if (raw == "obsidian" || raw == "appearance") return SectionId::Obsidian;
    if (raw == "capture" || raw == "screenshot" || raw == "recording") return SectionId::Capture;
    if (raw == "windows") return SectionId::Windows;
    if (raw == "effects") return SectionId::Effects;
    if (raw == "sound" || raw == "audio") return SectionId::Sound;
    if (raw == "mouse") return SectionId::Mouse;
    if (raw == "keyboard") return SectionId::Keyboard;
    if (raw == "shortcuts") return SectionId::Shortcuts;
    if (raw == "power" || raw == "battery") return SectionId::Power;
    if (raw == "accounts") return SectionId::Accounts;
    if (raw == "system") return SectionId::SystemPrefs;
    if (raw == "about") return SectionId::System;
    return std::nullopt;
}

} // namespace

int main(int argc, char** argv) {
    std::optional<settings::SectionId> initial_section;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i] ? argv[i] : "";
        if ((arg == "--section" || arg == "-s" || arg == "--page") && i + 1 < argc) {
            initial_section = parse_section_arg(argv[++i]);
        } else if (arg.rfind("--section=", 0) == 0) {
            initial_section = parse_section_arg(arg.substr(10));
        } else if (arg.rfind("--page=", 0) == 0) {
            initial_section = parse_section_arg(arg.substr(7));
        } else if (auto parsed = parse_section_arg(arg)) {
            initial_section = parsed;
        }
    }
    std::cout << "========================================================\n"
              << "   Obsidian Settings — Sovereign C++20 on Nisaba Engine  \n"
              << "========================================================\n";

#ifdef NISABA_HAS_BACKEND_OS
    auto plat_res = backend_os::Platform::create();
    if (!plat_res.isOk()) {
        std::cerr << "[-] Failed to initialize native OS platform\n";
        return 1;
    }
    auto platform = std::move(plat_res.value());

    uint32_t win_w = 1020;
    uint32_t win_h = 680;

    backend_os::WindowConfig wcfg;
    wcfg.title = "Settings";
    wcfg.app_id = "settings";
    wcfg.vsync = true;
    wcfg.transparent = true;
    wcfg.blur = true;
    wcfg.width = win_w;
    wcfg.height = win_h;
    wcfg.borderless = false;
    wcfg.csd = true;

    auto win_res = backend_os::Window::create(*platform, wcfg);
    if (!win_res.isOk()) {
        std::cerr << "[-] Failed to create native OS window\n";
        return 1;
    }
    auto window = std::move(win_res.value());
    window->makeCurrent();

#ifdef NISABA_GLEW
    glewExperimental = GL_TRUE;
    glewInit();
    while (glGetError() != GL_NO_ERROR) {}
#endif

    auto device = GpuDevice::create();
    if (!device) {
        std::cerr << "[-] Failed to create GPU device\n";
        return 1;
    }

    const char* font_candidates[] = {
        "/usr/share/obsidian_shell/fonts/Inter-Regular.ttf",
        "/usr/local/share/obsidian_shell/fonts/Inter-Regular.ttf",
        "fonts/Inter-Regular.ttf",
        "../fonts/Inter-Regular.ttf",
        "/usr/share/fonts/truetype/inter/Inter-Regular.ttf",
        "/usr/share/fonts/TTF/Inter-Regular.ttf"
    };

    auto register_font = [&](GpuCanvas& c) {
        for (const char* fpath : font_candidates) {
            if (c.create_font("sans", fpath) >= 0) return true;
        }
        if (c.create_font_mem("sans", settings::EmbeddedFont::inter_regular_data(), settings::EmbeddedFont::inter_regular_size()) >= 0) {
            return true;
        }
        return false;
    };

    auto sz = window->getDrawableSize();
    if (sz.width > 0 && sz.height > 0) {
        win_w = static_cast<uint32_t>(sz.width);
        win_h = static_cast<uint32_t>(sz.height);
    }

    auto win_surface = GpuSurface::from_screen(device, win_w, win_h, 0);
    auto win_canvas = std::make_unique<GpuCanvas>(win_surface);
    register_font(*win_canvas);

    settings::services::ConfigService::instance().init();
    settings::services::AsgardConfigService::instance().init();
    settings::services::PowerService::instance().init();
    settings::SettingsApp app(static_cast<float>(win_w), static_cast<float>(win_h));
    if (initial_section) {
        app.open_section(*initial_section);
    }
    app.set_window_and_platform(window.get(), platform.get());
    bool running = true;

    window->onClose().connect([&]() {
        running = false;
    });

    auto apply_resize = [&](uint32_t nw, uint32_t nh) {
        if (nw == 0 || nh == 0) return;
        if (nw == win_w && nh == win_h) return;
        win_w = nw;
        win_h = nh;
        win_canvas->resize(win_w, win_h);
        app.resize(static_cast<float>(win_w), static_cast<float>(win_h));
    };

    window->onResize().connect([&](int w, int h) {
        auto dsz = window->getDrawableSize();
        uint32_t nw = static_cast<uint32_t>(dsz.width > 0 ? dsz.width : w);
        uint32_t nh = static_cast<uint32_t>(dsz.height > 0 ? dsz.height : h);
        apply_resize(nw, nh);
    });

    float cur_mouse_x = 0.0f;
    float cur_mouse_y = 0.0f;

    platform->onMouseMove().connect([&](int x, int y) {
        cur_mouse_x = static_cast<float>(x);
        cur_mouse_y = static_cast<float>(y);
        app.handle_mouse_move(cur_mouse_x, cur_mouse_y);
    });

    platform->onMouseDown().connect([&](int x, int y, int button) {
        cur_mouse_x = static_cast<float>(x);
        cur_mouse_y = static_cast<float>(y);
        app.handle_mouse_down(cur_mouse_x, cur_mouse_y, button);
    });

    platform->onMouseUp().connect([&](int x, int y, int button) {
        cur_mouse_x = static_cast<float>(x);
        cur_mouse_y = static_cast<float>(y);
        app.handle_mouse_up(cur_mouse_x, cur_mouse_y, button);
    });

    platform->onScroll().connect([&](float /*dx*/, float dy) {
        app.handle_scroll(cur_mouse_x, cur_mouse_y, dy);
    });

    platform->onTextInput().connect([&](std::string_view text) {
        app.handle_text_input(text);
    });

    platform->onKeyDown().connect([&](int key, int mods) {
        const bool has_ctrl = (mods & static_cast<int>(nisaba::backend_os::KeyMod::Ctrl)) != 0;
        const bool has_shift = (mods & static_cast<int>(nisaba::backend_os::KeyMod::Shift)) != 0;
        const bool is_paste = (has_ctrl && (key == 'v' || key == 'V' || key == 47 || key == 22)) ||
                              (has_shift && (key == 0xff63 || key == 110));
        if (is_paste) {
            std::string clip = platform->getClipboardText();
            while (!clip.empty() && (clip.back() == '\n' || clip.back() == '\r')) {
                clip.pop_back();
            }
            std::string sanitized;
            sanitized.reserve(clip.size());
            for (unsigned char ch : clip) {
                if (ch == '\r') continue;
                if (ch == '\n' || ch == '\t') sanitized.push_back(' ');
                else if (ch >= 32 && ch != 127) sanitized.push_back(static_cast<char>(ch));
            }
            if (!sanitized.empty() && app.handle_text_input(sanitized)) {
                return;
            }
        }
        if (app.handle_key_down(key, mods)) {
            return;
        }
        if (key == 27) { // ESC
            running = false;
        }
    });

    auto prev_time = std::chrono::steady_clock::now();

    while (running) {
        if (!platform->pollEvents()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }

        auto now = std::chrono::steady_clock::now();
        float dt = std::chrono::duration<float>(now - prev_time).count();
        prev_time = now;
        if (dt > 0.1f) dt = 0.1f;

        auto dsz = window->getDrawableSize();
        if (dsz.width > 0 && dsz.height > 0) {
            apply_resize(static_cast<uint32_t>(dsz.width), static_cast<uint32_t>(dsz.height));
        }

        nisaba::animation::SchedulerBinding::instance().tick();
        app.update(dt);
        if (app.should_quit()) {
            running = false;
            break;
        }

        window->makeCurrent();
        win_canvas->clear(Color::from_rgba8(0, 0, 0, 0));
        app.render(*win_canvas);
        win_canvas->flush();
        window->swapBuffers();
    }
#endif

    settings::services::AsgardConfigService::instance().shutdown();
    settings::services::PowerService::instance().shutdown();
    std::cout << "[*] Obsidian Settings exited cleanly.\n";
    return 0;
}

