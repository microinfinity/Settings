#include "settings/views/obsidian_view.hpp"
#include "settings/vaxp_ui.hpp"
#include "settings/services/config_service.hpp"
#include "settings/vector_icons.hpp"
#include "nisaba/canvas/paint.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace settings {

ObsidianView::ObsidianView() {
    sync_from_config();
}

void ObsidianView::sync_from_config() {
    auto cfg = services::ConfigService::instance().get();
    bar_style_ = cfg.appearance.bar_style.empty() ? "frame" : cfg.appearance.bar_style;
    if (!cfg.appearance.theme.empty()) {
        if (cfg.appearance.theme == "glass") theme_mode_ = "dark";
        else if (cfg.appearance.theme == "retro") theme_mode_ = "light";
        else theme_mode_ = cfg.appearance.theme;
    }

    if (dragging_slider_ != 0) sliders_[0] = std::clamp(cfg.appearance.island_panel_opacity, 0.0f, 1.0f);
    if (dragging_slider_ != 1) sliders_[1] = std::clamp(cfg.appearance.island_capsule_opacity, 0.0f, 1.0f);
    if (dragging_slider_ != 2) sliders_[2] = std::clamp(cfg.appearance.island_window_opacity, 0.0f, 1.0f);
    if (dragging_slider_ != 3) sliders_[3] = std::clamp(cfg.appearance.island_dock_opacity, 0.0f, 1.0f);
    if (dragging_slider_ != 4) sliders_[4] = std::clamp(cfg.appearance.apps_opacity, 0.0f, 1.0f);
    if (dragging_slider_ != 5) sliders_[5] = std::clamp(cfg.appearance.launcher_blur_strength, 0.0f, 1.0f);
    if (dragging_slider_ != 6) sliders_[6] = std::clamp((cfg.dock.scale - 0.70f) / 0.70f, 0.0f, 1.0f);
    if (dragging_slider_ != 7) sliders_[7] = std::clamp((cfg.dock.icon_scale - 0.60f) / 0.75f, 0.0f, 1.0f);
    if (dragging_slider_ != 8) sliders_[8] = std::clamp(cfg.dock.hover_scale / 2.00f, 0.0f, 1.0f);

    dock_enabled_ = cfg.dock.enabled;
    dock_auto_hide_ = cfg.dock.auto_hide;
    dock_intelli_hide_ = cfg.dock.intelli_hide;
    dock_position_ = (cfg.dock.position == "left" || cfg.dock.position == "right") ? cfg.dock.position : "bottom";
    show_fraction_clock_ = cfg.widgets.show_fraction_clock;
    show_sysmon_ = cfg.widgets.show_sysmon;
    audio_visualizer_ = cfg.appearance.audio_visualizer;
    slideshow_enabled_ = cfg.wallpaper.slideshow;
    slideshow_interval_min_ = cfg.wallpaper.slideshow_interval_min;
    max_visible_notifications_ = std::clamp(cfg.notifications.max_visible, 1, 10);
}

void ObsidianView::update(float /*dt*/) {
    sync_from_config();
}

std::string ObsidianView::get_status_badge() const {
    if (bar_style_ == "island") return "Island";
    return "Frame";
}

void ObsidianView::render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) {
    last_content_rect_ = content_rect;
    rects_bar_style_.clear();
    rects_theme_.clear();
    rects_slideshow_intervals_.clear();
    rects_notif_max_.clear();

    const float u = scale.u;
    auto col = vaxp::compute_column(content_rect, u);
    const float cx = col.x;
    const float avail_w = col.w;
    const float start_y = content_rect.top() + 12.0f * u; // metrics::pageTopMargin = 12
    float cy = start_y - scroll_y_;

    nisaba::Paint title_p(pal.ink);
    nisaba::Paint sub_p(pal.faint);
    const float row_h = 44.0f * u;    // metrics::rowHeight = 44
    const float sl_row_h = 48.0f * u; // metrics::controlRowHeight

    // ── 1. Exact VAXP Appearance Card (3 108x76 Preview Tiles: Light / Dark / Auto) ──
    cy += vaxp::draw_section_header(canvas, cx, cy, "Appearance", pal, u);
    {
        const float tile_card_h = 126.0f * u;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, tile_card_h), pal, u);

        struct ThemeOpt {
            std::string id;
            const char* label;
        };
        const ThemeOpt themes[] = {
            {"light", "Light"},
            {"dark",  "Dark"},
            {"live",  "Auto"}
        };

        const float th_w = 108.0f * u;
        const float th_h = 76.0f * u;
        const float th_gap = std::min(24.0f * u, std::max(8.0f * u, (avail_w - 32.0f * u - th_w * 3.0f) * 0.5f));
        const float tx0 = cx + 16.0f * u;
        const float th_y = cy + 14.0f * u;

        for (int i = 0; i < 3; ++i) {
            float tx = tx0 + static_cast<float>(i) * (th_w + th_gap);
            auto hit_r = *nisaba::Rect::from_xywh(tx, th_y, th_w, th_h + 24.0f * u);
            rects_theme_.push_back({hit_r, themes[i].id});

            bool sel = (theme_mode_ == themes[i].id);
            bool hov = rect_contains(hit_r, mouse_x_, mouse_y_);
            vaxp::draw_vaxp_theme_tile(canvas, tx, th_y, th_w, th_h,
                                            themes[i].id, themes[i].label, sel, hov, pal, u);
        }

        cy += tile_card_h + 14.0f * u;
    }

    // Separate VAXP Card for Shell Layout (Frame / Island)
    {
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, row_h), pal, u);
        canvas.draw_text(cx + 16.0f * u, cy + row_h * 0.5f + 4.5f * u, "Shell Layout", title_p, 13.0f * u, "sans");
        struct ModeOpt { std::string id; const char* label; };
        const ModeOpt modes[] = {{"frame", "Frame"}, {"island", "Island"}};
        float tray_w = 176.0f * u, tray_h = 30.0f * u;
        float tray_x = cx + avail_w - tray_w - 16.0f * u, tray_y = cy + (row_h - tray_h) * 0.5f;
        int sel_mode = (bar_style_ == "island") ? 1 : 0;
        auto mrects = vaxp::draw_segmented_control(
            canvas, *nisaba::Rect::from_xywh(tray_x, tray_y, tray_w, tray_h),
            {"Frame", "Island"}, sel_mode, mouse_x_, mouse_y_, pal, u, "seg:obsidian:shell_layout");
        for (int i = 0; i < 2 && i < static_cast<int>(mrects.size()); ++i) {
            rects_bar_style_.push_back({mrects[i], modes[i].id});
        }
        cy += row_h + 24.0f * u; // metrics::sectionSpacing = 24
    }

    // ── 2. Dock & Desktop (VAXP List Card) ─────────────────────────────
    cy += vaxp::draw_section_header(canvas, cx, cy, "Dock & Desktop", pal, u);
    {
        const float dock_h = 3.0f * sl_row_h + 4.0f * row_h;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, dock_h), pal, u);
        float dy = cy;

        float dscale = 0.70f + std::clamp(sliders_[6], 0.0f, 1.0f) * 0.70f;
        rects_sliders_[6] = vaxp::draw_inline_slider_row(canvas, cx, avail_w, dy, sl_row_h, "Size",
                                                          std::to_string(static_cast<int>(std::lround(dscale * 100.0f))) + "%",
                                                          sliders_[6], pal, u, true);
        dy += sl_row_h;

        float iscale = 0.60f + std::clamp(sliders_[7], 0.0f, 1.0f) * 0.75f;
        rects_sliders_[7] = vaxp::draw_inline_slider_row(canvas, cx, avail_w, dy, sl_row_h, "Icon Size",
                                                          std::to_string(static_cast<int>(std::lround(iscale * 100.0f))) + "%",
                                                          sliders_[7], pal, u, true);
        dy += sl_row_h;

        int hpct = static_cast<int>(std::lround(std::clamp(sliders_[8], 0.0f, 1.0f) * 200.0f));
        rects_sliders_[8] = vaxp::draw_inline_slider_row(canvas, cx, avail_w, dy, sl_row_h, "Magnification",
                                                          hpct == 0 ? "Off" : (std::to_string(hpct) + "%"),
                                                          sliders_[8], pal, u, true);
        dy += sl_row_h;

        canvas.draw_text(cx + 16.0f * u, dy + row_h * 0.5f + 4.5f * u, "Position on screen", title_p, 13.0f * u, "sans");
        {
            rects_dock_positions_.clear();
            struct PosOpt { const char* id; const char* label; };
            const PosOpt opts[3] = { {"left", "Left"}, {"bottom", "Bottom"}, {"right", "Right"} };
            float tray_w = 216.0f * u, tray_h = 30.0f * u;
            float tray_x = cx + avail_w - tray_w - 16.0f * u, tray_y = dy + (row_h - tray_h) * 0.5f;
            int sel_pos = 1;
            for (int i = 0; i < 3; ++i) if (dock_position_ == opts[i].id) sel_pos = i;
            auto prects = vaxp::draw_segmented_control(
                canvas, *nisaba::Rect::from_xywh(tray_x, tray_y, tray_w, tray_h),
                {"Left", "Bottom", "Right"}, sel_pos, mouse_x_, mouse_y_, pal, u, "seg:obsidian:dock_pos");
            for (int i = 0; i < 3 && i < static_cast<int>(prects.size()); ++i) {
                rects_dock_positions_.emplace_back(prects[i], opts[i].id);
            }
        }
        dy += row_h;
        vaxp::draw_row_divider(canvas, cx, avail_w, dy, pal, u);

        rect_dock_enabled_ = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, dy, row_h, "Show Application Dock", dock_enabled_, pal, u, true);
        dy += row_h;
        rect_dock_autohide_ = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, dy, row_h, "Automatically hide and show the Dock", dock_auto_hide_, pal, u, true);
        dy += row_h;
        rect_dock_intellihide_ = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, dy, row_h, "Smart hide on maximized windows", dock_intelli_hide_, pal, u, false);

        cy += dock_h + 24.0f * u;
    }

    // ── 3. Glass Opacity & Blur (VAXP List Card + Reset Button) ────────
    cy += vaxp::draw_section_header(canvas, cx, cy, "Glass Opacity & Blur", pal, u);
    {
        const float top_h = 46.0f * u;
        const float op_card_h = top_h + 6.0f * sl_row_h;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, op_card_h), pal, u);

        canvas.draw_text(cx + 16.0f * u, cy + top_h * 0.5f + 4.5f * u, "Surface Transparency", title_p, 13.0f * u, "sans");
        rect_reset_opacity_ = *nisaba::Rect::from_xywh(cx + avail_w - 114.0f * u, cy + (top_h - 28.0f * u) * 0.5f, 98.0f * u, 28.0f * u);
        vaxp::draw_button(canvas, rect_reset_opacity_, "Reset Defaults",
                           rect_contains(rect_reset_opacity_, mouse_x_, mouse_y_), false, pal, u);

        static const char* kSliderLabels[6] = {
            "Top Panel Opacity",
            "Bar Capsules Opacity",
            "Windows & Drawers Opacity",
            "Application Dock Opacity",
            "Apps Opacity",
            "Launcher Wallpaper Blur"
        };

        float sy = cy + top_h;
        vaxp::draw_row_divider(canvas, cx, avail_w, sy, pal, u);
        for (int i = 0; i < 6; ++i) {
            int pct = static_cast<int>(std::round(sliders_[i] * 100.0f));
            rects_sliders_[i] = vaxp::draw_inline_slider_row(canvas, cx, avail_w, sy, sl_row_h,
                                                              kSliderLabels[i], std::to_string(pct) + "%",
                                                              sliders_[i], pal, u, i + 1 < 6);
            sy += sl_row_h;
        }
        cy += op_card_h + 24.0f * u;
    }

    // ── 4. Widgets & Wallpaper ─────────────────────────────────────────────
    cy += vaxp::draw_section_header(canvas, cx, cy, "Widgets & Wallpaper", pal, u);
    {
        const float card_h = 6.0f * row_h;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);
        float wy = cy;

        rect_clock_widget_ = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, wy, row_h, "Desktop Fraction Clock", show_fraction_clock_, pal, u, true);
        wy += row_h;
        rect_sysmon_widget_ = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, wy, row_h, "Desktop System Monitor Card", show_sysmon_, pal, u, true);
        wy += row_h;
        rect_visualizer_ = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, wy, row_h, "Live Audio FFT Visualizer", audio_visualizer_, pal, u, true);
        wy += row_h;

        canvas.draw_text(cx + 16.0f * u, wy + row_h * 0.5f + 4.5f * u, "Max Visible Notifications", title_p, 13.0f * u, "sans");
        {
            static const int kNotifLimits[] = {2, 3, 4, 6, 8, 10};
            float tray_w = 224.0f * u, tray_h = 30.0f * u;
            float tray_x = cx + avail_w - tray_w - 16.0f * u, tray_y = wy + (row_h - tray_h) * 0.5f;
            std::vector<std::string> nlabels;
            int sel_n = -1;
            for (int i = 0; i < 6; ++i) {
                nlabels.push_back(std::to_string(kNotifLimits[i]));
                if (max_visible_notifications_ == kNotifLimits[i]) sel_n = i;
            }
            auto nrects = vaxp::draw_segmented_control(
                canvas, *nisaba::Rect::from_xywh(tray_x, tray_y, tray_w, tray_h),
                nlabels, sel_n, mouse_x_, mouse_y_, pal, u, "seg:obsidian:notif_max");
            for (int i = 0; i < 6 && i < static_cast<int>(nrects.size()); ++i) {
                rects_notif_max_.push_back({nrects[i], kNotifLimits[i]});
            }
        }
        wy += row_h;
        vaxp::draw_row_divider(canvas, cx, avail_w, wy, pal, u);

        rect_slideshow_toggle_ = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, wy, row_h, "Wallpaper Slideshow", slideshow_enabled_, pal, u, true);
        wy += row_h;

        canvas.draw_text(cx + 16.0f * u, wy + row_h * 0.5f + 4.5f * u, "Change Picture Every", title_p, 13.0f * u, "sans");
        {
            static const int kIntervals[] = {5, 10, 15, 30, 60};
            float tray_w = 240.0f * u, tray_h = 30.0f * u;
            float tray_x = cx + avail_w - tray_w - 16.0f * u, tray_y = wy + (row_h - tray_h) * 0.5f;
            std::vector<std::string> ilabels;
            int sel_i = -1;
            for (int i = 0; i < 5; ++i) {
                ilabels.push_back(std::to_string(kIntervals[i]) + "m");
                if (slideshow_interval_min_ == kIntervals[i]) sel_i = i;
            }
            auto irects = vaxp::draw_segmented_control(
                canvas, *nisaba::Rect::from_xywh(tray_x, tray_y, tray_w, tray_h),
                ilabels, sel_i, mouse_x_, mouse_y_, pal, u, "seg:obsidian:slideshow_int");
            for (int i = 0; i < 5 && i < static_cast<int>(irects.size()); ++i) {
                rects_slideshow_intervals_.push_back({irects[i], kIntervals[i]});
            }
        }
        cy += card_h + 24.0f * u;
    }

    const float total_h = (cy + scroll_y_) - start_y + 16.0f * u;
    max_scroll_ = std::max(0.0f, total_h - content_rect.height());
    scroll_y_ = std::clamp(scroll_y_, 0.0f, max_scroll_);
    vaxp::draw_scrollbar(canvas, content_rect, scroll_y_, max_scroll_, total_h, pal, u);
}

void ObsidianView::commit_slider(int idx, float val) {
    auto& cfg = services::ConfigService::instance();
    switch (idx) {
        case 0: cfg.set_island_panel_opacity(val); break;
        case 1: cfg.set_island_capsule_opacity(val); break;
        case 2: cfg.set_island_window_opacity(val); break;
        case 3: cfg.set_island_dock_opacity(val); break;
        case 4: cfg.set_apps_opacity(val); break;
        case 5: cfg.set_launcher_blur_strength(val); break;
        case 6: cfg.set_dock_scale(0.70f + std::clamp(val, 0.0f, 1.0f) * 0.70f); break;
        case 7: cfg.set_dock_icon_scale(0.60f + std::clamp(val, 0.0f, 1.0f) * 0.75f); break;
        case 8: cfg.set_dock_hover_scale(std::clamp(val, 0.0f, 1.0f) * 2.00f); break;
        default: break;
    }
}

void ObsidianView::apply_slider_drag(int idx, float x, bool force_commit) {
    if (idx < 0 || idx >= 9 || rects_sliders_[idx].width() <= 1.0f) return;
    float progress = std::clamp((x - rects_sliders_[idx].left()) / rects_sliders_[idx].width(), 0.0f, 1.0f);
    sliders_[idx] = progress;

    if (idx == 4 && on_window_opacity_preview_) {
        on_window_opacity_preview_(progress);
    }

    auto now = std::chrono::steady_clock::now();
    if (force_commit || (now - last_commit_time_) >= std::chrono::milliseconds(80)) {
        last_commit_time_ = now;
        commit_slider(idx, progress);
    }
}

bool ObsidianView::handle_pointer_down(float x, float y) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) {
        return false;
    }

    auto& cfg = services::ConfigService::instance();

    for (const auto& [r, mode] : rects_bar_style_) {
        if (rect_contains(r, x, y)) {
            bar_style_ = mode;
            cfg.set_bar_style(mode);
            return true;
        }
    }

    for (const auto& [r, th] : rects_theme_) {
        if (rect_contains(r, x, y)) {
            theme_mode_ = th;
            if (on_theme_changed_) {
                on_theme_changed_(th);
            } else {
                cfg.set_theme(th);
            }
            return true;
        }
    }

    if (rect_contains(rect_reset_opacity_, x, y)) {
        sliders_[0] = 0.30f;
        sliders_[1] = 0.30f;
        sliders_[2] = 0.65f;
        sliders_[3] = 0.30f;
        sliders_[4] = 0.85f;
        sliders_[5] = 0.50f;
        for (int i = 0; i < 6; ++i) commit_slider(i, sliders_[i]);
        if (on_window_opacity_preview_) on_window_opacity_preview_(sliders_[4]);
        return true;
    }

    for (int i = 0; i < 9; ++i) {
        if (rect_contains(rects_sliders_[i], x, y)) {
            dragging_slider_ = i;
            apply_slider_drag(i, x, true);
            return true;
        }
    }

    if (rect_contains(rect_dock_enabled_, x, y)) {
        dock_enabled_ = !dock_enabled_;
        cfg.set_dock_enabled(dock_enabled_);
        return true;
    }

    if (rect_contains(rect_dock_autohide_, x, y)) {
        dock_auto_hide_ = !dock_auto_hide_;
        cfg.set_dock_auto_hide(dock_auto_hide_);
        return true;
    }

    if (rect_contains(rect_dock_intellihide_, x, y)) {
        dock_intelli_hide_ = !dock_intelli_hide_;
        cfg.set_dock_intelli_hide(dock_intelli_hide_);
        return true;
    }

    for (const auto& [r, pos] : rects_dock_positions_) {
        if (rect_contains(r, x, y)) {
            dock_position_ = pos;
            cfg.set_dock_position(pos);
            return true;
        }
    }

    if (rect_contains(rect_clock_widget_, x, y)) {
        show_fraction_clock_ = !show_fraction_clock_;
        cfg.set_show_fraction_clock(show_fraction_clock_);
        return true;
    }

    if (rect_contains(rect_sysmon_widget_, x, y)) {
        show_sysmon_ = !show_sysmon_;
        cfg.set_show_sysmon(show_sysmon_);
        return true;
    }

    if (rect_contains(rect_visualizer_, x, y)) {
        audio_visualizer_ = !audio_visualizer_;
        cfg.set_audio_visualizer(audio_visualizer_);
        return true;
    }

    if (rect_contains(rect_slideshow_toggle_, x, y)) {
        slideshow_enabled_ = !slideshow_enabled_;
        cfg.set_wallpaper_slideshow(slideshow_enabled_);
        return true;
    }

    for (const auto& [r, mins] : rects_slideshow_intervals_) {
        if (rect_contains(r, x, y)) {
            slideshow_interval_min_ = mins;
            cfg.set_wallpaper_slideshow_interval(mins);
            return true;
        }
    }

    for (const auto& [r, cnt] : rects_notif_max_) {
        if (rect_contains(r, x, y)) {
            max_visible_notifications_ = cnt;
            cfg.set_notifications_max_visible(cnt);
            return true;
        }
    }

    return false;
}

void ObsidianView::handle_pointer_move(float x, float y) {
    mouse_x_ = x;
    mouse_y_ = y;
    if (dragging_slider_ >= 0) {
        apply_slider_drag(dragging_slider_, x, false);
    }
}

void ObsidianView::handle_pointer_up(float x, float /*y*/) {
    if (dragging_slider_ >= 0) {
        apply_slider_drag(dragging_slider_, x, true);
        dragging_slider_ = -1;
    }
}

bool ObsidianView::handle_scroll(float x, float y, float dy) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) {
        return false;
    }
    if (max_scroll_ <= 0.0f) return false;
    float step = (std::abs(dy) > 10.0f) ? (dy * 2.5f) : (dy * 36.0f);
    scroll_y_ = std::clamp(scroll_y_ - step, 0.0f, max_scroll_);
    return true;
}

} // namespace settings
