#include "settings/views/windows_view.hpp"
#include "settings/vaxp_ui.hpp"
#include "nisaba/canvas/paint.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace settings {

namespace {

struct WinSliderMeta {
    const char* label;
    float min_v;
    float max_v;
    bool is_int;
    int decimals;
    const char* unit;
};

constexpr std::array<WinSliderMeta, 29> kWinSliders = {{
    // Opacity & Snapping (0..5)
    {"Focused Window Opacity",    0.20f,   1.00f, false, 2, ""},
    {"Unfocused Window Opacity",  0.20f,   1.00f, false, 2, ""},
    {"Floating Snap Distance",    0.0f,   64.0f,  true,  0, "px"},
    {"Edge Snap Threshold",       4.0f,   64.0f,  true,  0, "px"},
    {"Edge Snap Corner Size",    16.0f,  160.0f,  true,  0, "px"},
    {"Snap Preview Alpha",        0.05f,   0.85f, false, 2, ""},
    // Window Animations (6..11)
    {"Open Duration",            50.0f,  800.0f,  true,  0, "ms"},
    {"Close Duration",           50.0f,  800.0f,  true,  0, "ms"},
    {"Morph / Move Duration",    50.0f,  800.0f,  true,  0, "ms"},
    {"Focus Transition",          0.0f,  600.0f,  true,  0, "ms"},
    {"Fade-In Start Opacity",     0.00f,   1.00f, false, 2, ""},
    {"Fade-Out Start Opacity",    0.00f,   1.00f, false, 2, ""},
    // Focus Timeout (12)
    {"Axis Bind Timeout",         0.0f,  500.0f,  true,  0, "ms"},
    // Gaps (13..18)
    {"Inner Horizontal Gap",      0.0f,   40.0f,  true,  0, "px"},
    {"Inner Vertical Gap",        0.0f,   40.0f,  true,  0, "px"},
    {"Outer Top Margin",          0.0f,   80.0f,  true,  0, "px"},
    {"Outer Bottom Margin",       0.0f,   80.0f,  true,  0, "px"},
    {"Outer Left Margin",         0.0f,   60.0f,  true,  0, "px"},
    {"Outer Right Margin",        0.0f,   60.0f,  true,  0, "px"},
    // Tiling / Dwindle / Scroller (19..23)
    {"Master Windows Count",      1.0f,    5.0f,  true,  0, ""},
    {"Master Split Ratio",        0.20f,   0.80f, false, 2, ""},
    {"Dwindle Split Ratio",       0.20f,   0.80f, false, 2, ""},
    {"Scroller Width Ratio",      0.20f,   1.00f, false, 2, ""},
    {"Scroller Single Ratio",     0.30f,   1.00f, false, 2, ""},
    // Overview, Scratchpad & Taskbar Previews (24..28)
    {"Hot Corner Size",           4.0f,   40.0f,  true,  0, "px"},
    {"Overview Inner Gap",        0.0f,   40.0f,  true,  0, "px"},
    {"Overview Outer Gap",        0.0f,   64.0f,  true,  0, "px"},
    {"Scratchpad Width Ratio",    0.30f,   1.00f, false, 2, ""},
    {"Taskbar Preview Delay",     0.0f, 1000.0f,  true,  0, "ms"},
}};

float val_to_norm(float v, float mn, float mx) {
    if (mx <= mn) return 0.0f;
    return std::clamp((v - mn) / (mx - mn), 0.0f, 1.0f);
}

float norm_to_val(float t, float mn, float mx) {
    return mn + std::clamp(t, 0.0f, 1.0f) * (mx - mn);
}

} // namespace

WindowsView::WindowsView(std::function<void(SectionId)> navigate_cb)
    : navigate_cb_(std::move(navigate_cb)) {
    sync_from_config();
}

void WindowsView::sync_from_config() {
    cfg_ = services::AsgardConfigService::instance().get();
    auto s = [&](int i, float v) {
        if (dragging_slider_ != i) sliders_[i] = val_to_norm(v, kWinSliders[i].min_v, kWinSliders[i].max_v);
    };
    const auto& w = cfg_.window;
    s(0,  w.focused_opacity);
    s(1,  w.unfocused_opacity);
    s(2,  static_cast<float>(w.snap_distance));
    s(3,  static_cast<float>(w.edge_snap_threshold));
    s(4,  static_cast<float>(w.edge_snap_corner_size));
    s(5,  w.edge_snap_preview_alpha);
    s(6,  static_cast<float>(w.anim_open_ms));
    s(7,  static_cast<float>(w.anim_close_ms));
    s(8,  static_cast<float>(w.anim_morph_ms));
    s(9,  static_cast<float>(w.animation_duration_focus));
    s(10, w.fadein_begin_opacity);
    s(11, w.fadeout_begin_opacity);
    s(12, static_cast<float>(cfg_.focus.axis_bind_apply_timeout_ms));
    s(13, static_cast<float>(w.gappih));
    s(14, static_cast<float>(w.gappiv));
    s(15, static_cast<float>(w.gap_outer_top));
    s(16, static_cast<float>(w.gap_outer_bottom));
    s(17, static_cast<float>(w.gap_outer_left));
    s(18, static_cast<float>(w.gap_outer_right));
    s(19, static_cast<float>(w.default_nmaster));
    s(20, w.default_mfact);
    s(21, w.dwindle_split_ratio);
    s(22, w.scroller_default_proportion);
    s(23, w.scroller_default_proportion_single);
    s(24, static_cast<float>(w.hotarea_size));
    s(25, static_cast<float>(w.overview_gappi));
    s(26, static_cast<float>(w.overview_gappo));
    s(27, w.scratchpad_width_ratio);
    s(28, static_cast<float>(w.taskbar_preview_delay_ms));
}

void WindowsView::update(float /*dt*/) {
    sync_from_config();
}

std::string WindowsView::get_status_badge() const {
    if (cfg_.window.default_layout.empty()) return "Floating";
    std::string s = cfg_.window.default_layout;
    if (!s.empty()) s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
    return s;
}

void WindowsView::commit_slider(int idx, bool force) {
    if (idx < 0 || idx >= kSliderCount) return;
    auto now = std::chrono::steady_clock::now();
    if (!force && (now - last_commit_) < std::chrono::milliseconds(90)) return;
    last_commit_ = now;

    auto& svc = services::AsgardConfigService::instance();
    float v = norm_to_val(sliders_[idx], kWinSliders[idx].min_v, kWinSliders[idx].max_v);
    int iv = static_cast<int>(std::lround(v));
    switch (idx) {
        case 0:  svc.set_float("window", "focused_opacity", v, 2); break;
        case 1:  svc.set_float("window", "unfocused_opacity", v, 2); break;
        case 2:  svc.set_int("window", "snap_distance", iv); break;
        case 3:  svc.set_int("window", "edge_snap_threshold", iv); break;
        case 4:  svc.set_int("window", "edge_snap_corner_size", iv); break;
        case 5:  svc.set_float("window", "edge_snap_preview_alpha", v, 2); break;
        case 6:  svc.set_int("window", "anim_open_ms", iv); break;
        case 7:  svc.set_int("window", "anim_close_ms", iv); break;
        case 8:  svc.set_int("window", "anim_morph_ms", iv); break;
        case 9:  svc.set_int("window", "animation_duration_focus", iv); break;
        case 10: svc.set_float("window", "fadein_begin_opacity", v, 2); break;
        case 11: svc.set_float("window", "fadeout_begin_opacity", v, 2); break;
        case 12: svc.set_int("focus", "axis_bind_apply_timeout_ms", iv); break;
        case 13: svc.set_int("window", "gap_inner_h", iv); break;
        case 14: svc.set_int("window", "gap_inner_v", iv); break;
        case 15: svc.set_int("window", "gap_outer_top", iv); break;
        case 16: svc.set_int("window", "gap_outer_bottom", iv); break;
        case 17: svc.set_int("window", "gap_outer_left", iv); break;
        case 18: svc.set_int("window", "gap_outer_right", iv); break;
        case 19: svc.set_int("window", "default_nmaster", iv); break;
        case 20: svc.set_float("window", "default_mfact", v, 2); break;
        case 21: svc.set_float("window", "dwindle_split_ratio", v, 2); break;
        case 22: svc.set_float("window", "scroller_default_proportion", v, 2); break;
        case 23: svc.set_float("window", "scroller_default_proportion_single", v, 2); break;
        case 24: svc.set_int("window", "hotarea_size", iv); break;
        case 25: svc.set_int("window", "overview_gappi", iv); break;
        case 26: svc.set_int("window", "overview_gappo", iv); break;
        case 27: svc.set_float("window", "scratchpad_width_ratio", v, 2); break;
        case 28: svc.set_int("window", "taskbar_preview_delay_ms", iv); break;
        default: break;
    }
}

void WindowsView::render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) {
    last_content_rect_ = content_rect;
    rects_layout_.clear();
    rects_anim_open_.clear();
    rects_anim_close_.clear();
    rects_hotarea_corner_.clear();

    const float u = scale.u;
    auto col = vaxp::compute_column(content_rect, u);
    const float cx = col.x;
    const float avail_w = col.w;
    const float start_y = content_rect.top() + 12.0f * u;
    float cy = start_y - scroll_y_;

    const float ix = cx + 16.0f * u;
    const float iw = avail_w - 32.0f * u;
    const float row_h = 44.0f * u;
    const float sl_row_h = 48.0f * u;

    auto draw_inline_slider = [&](int idx, float ry, bool divider) {
        const auto& meta = kWinSliders[idx];
        float norm = std::clamp(sliders_[idx], 0.0f, 1.0f);
        float val = norm_to_val(norm, meta.min_v, meta.max_v);
        char vbuf[32];
        if (meta.is_int) std::snprintf(vbuf, sizeof(vbuf), "%d%s", static_cast<int>(std::lround(val)), meta.unit);
        else std::snprintf(vbuf, sizeof(vbuf), "%.2f%s", val, meta.unit);
        rect_sliders_[idx] = vaxp::draw_inline_slider_row(canvas, cx, avail_w, ry, sl_row_h, meta.label, vbuf, norm, pal, u, divider);
    };

    // ── 0. Window, Tag & Layer Rules Entry Row ──
    if (navigate_cb_) {
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, row_h), pal, u);
        rect_nav_rules_ = vaxp::draw_navigation_row(
            canvas, cx, avail_w, cy, row_h, "Window, Tag & Layer Rules", "Manage rules",
            false, mouse_x_, mouse_y_, pal, u, false);
        cy += row_h + 18.0f * u;
    } else {
        rect_nav_rules_ = {};
    }

    // ── 1. Layout, Opacity & Snapping ──
    cy += vaxp::draw_section_header(canvas, cx, cy, "Layout, Opacity & Snapping", pal, u);
    {
        const float seg_h = 52.0f * u;
        const float card_h = seg_h + 4.0f * row_h + 6.0f * sl_row_h;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);

        float iy = cy;
        struct LOpt { const char* id; const char* label; };
        const LOpt layouts[] = {
            {"floating", "Floating"}, {"tile", "Tile"}, {"dwindle", "Dwindle"},
            {"scroller", "Scroller"}, {"vertical_scroller", "Vertical"}
        };
        std::vector<std::string> llabels;
        int sel_l = 0;
        for (int i = 0; i < 5; ++i) {
            llabels.emplace_back(layouts[i].label);
            if (cfg_.window.default_layout == layouts[i].id) sel_l = i;
        }
        auto lrects = vaxp::draw_segmented_control(
            canvas, *nisaba::Rect::from_xywh(ix, iy + 11.0f * u, iw, 30.0f * u),
            llabels, sel_l, mouse_x_, mouse_y_, pal, u, "seg:windows:layout");
        for (int i = 0; i < 5 && i < static_cast<int>(lrects.size()); ++i) rects_layout_.push_back({lrects[i], layouts[i].id});
        iy += seg_h;
        vaxp::draw_row_divider(canvas, cx, avail_w, iy, pal, u);

        rect_tog_edge_snap_     = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Edge snap (drag to screen edges)", cfg_.window.edge_snap, pal, u, true); iy += row_h;
        rect_tog_floating_snap_ = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Snap floating windows together", cfg_.window.enable_floating_snap, pal, u, true); iy += row_h;
        rect_tog_drag_tile_     = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Drag tile-to-tile swap", cfg_.window.drag_tile_to_tile, pal, u, true); iy += row_h;
        rect_tog_drag_small_    = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Shrink dragged tile preview", cfg_.window.drag_tile_small, pal, u, true); iy += row_h;
        for (int i = 0; i < 6; ++i) { draw_inline_slider(i, iy, i < 5); iy += sl_row_h; }
        cy += card_h + 24.0f * u;
    }

    // ── 2. Window Animations (NEW: all window.anim* / animation_* properties) ──
    cy += vaxp::draw_section_header(canvas, cx, cy, "Window Animations", pal, u);
    {
        const float card_h = 5.0f * row_h + 6.0f * sl_row_h;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);
        float iy = cy;

        rect_tog_animations_ = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Enable window animations", cfg_.window.animations, pal, u, true); iy += row_h;

        auto draw_anim_type_row = [&](const char* lbl, const std::string& cur, const char* key_id, std::vector<PillHit>& out) {
            canvas.draw_text(ix, iy + row_h * 0.5f + 4.5f * u, lbl, nisaba::Paint(pal.ink), 13.0f * u, "sans");
            const char* ids[3] = {"slide", "zoom", "fade"};
            int sel = 0;
            for (int i = 0; i < 3; ++i) if (cur == ids[i]) sel = i;
            float tw = 216.0f * u, th = 30.0f * u;
            auto rs = vaxp::draw_segmented_control(
                canvas, *nisaba::Rect::from_xywh(cx + avail_w - 16.0f * u - tw, iy + (row_h - th) * 0.5f, tw, th),
                {"Slide", "Zoom", "Fade"}, sel, mouse_x_, mouse_y_, pal, u, key_id);
            for (int i = 0; i < 3 && i < static_cast<int>(rs.size()); ++i) out.push_back({rs[i], ids[i]});
            iy += row_h;
            vaxp::draw_row_divider(canvas, cx, avail_w, iy, pal, u);
        };
        draw_anim_type_row("Open Animation Style",  cfg_.window.animation_type_open,  "seg:win:anim_open",  rects_anim_open_);
        draw_anim_type_row("Close Animation Style", cfg_.window.animation_type_close, "seg:win:anim_close", rects_anim_close_);

        rect_tog_anim_fade_in_  = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Fade in on window open", cfg_.window.animation_fade_in, pal, u, true); iy += row_h;
        rect_tog_anim_fade_out_ = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Fade out on window close", cfg_.window.animation_fade_out, pal, u, true); iy += row_h;
        for (int i = 6; i < 12; ++i) { draw_inline_slider(i, iy, i < 11); iy += sl_row_h; }
        cy += card_h + 24.0f * u;
    }

    // ── 3. Focus Policy (ALL 10 focus.* properties!) ──
    cy += vaxp::draw_section_header(canvas, cx, cy, "Focus & Cursor Policy", pal, u);
    {
        const float card_h = 9.0f * row_h + sl_row_h;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);
        float iy = cy;
        rect_tog_sloppyfocus_         = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Sloppy focus (focus follows mouse)", cfg_.focus.sloppy_focus, pal, u, true); iy += row_h;
        rect_tog_warp_cursor_         = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Warp cursor to focused window", cfg_.focus.warp_cursor, pal, u, true); iy += row_h;
        rect_tog_drag_warp_           = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Warp cursor during window drag", cfg_.focus.drag_warp_cursor, pal, u, true); iy += row_h;
        rect_tog_focus_cross_mon_     = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Focus windows across monitors", cfg_.focus.focus_cross_monitor, pal, u, true); iy += row_h;
        rect_tog_exchange_cross_mon_  = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Exchange windows across monitors", cfg_.focus.exchange_cross_monitor, pal, u, true); iy += row_h;
        rect_tog_focus_cross_tag_     = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Focus across workspaces", cfg_.focus.focus_cross_tag, pal, u, true); iy += row_h;
        rect_tog_view_back_           = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Re-toggle current workspace to go back", cfg_.focus.view_current_to_back, pal, u, true); iy += row_h;
        rect_tog_edge_scroller_focus_ = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Pointer focus at scroller edges", cfg_.focus.edge_scroller_pointer_focus, pal, u, true); iy += row_h;
        rect_tog_focus_activate_      = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Focus window on app activation", cfg_.focus.focus_on_activate, pal, u, true); iy += row_h;
        draw_inline_slider(12, iy, false);
        cy += card_h + 24.0f * u;
    }

    // ── 4. Window Gaps ──
    cy += vaxp::draw_section_header(canvas, cx, cy, "Window Gaps", pal, u);
    {
        const float card_h = 2.0f * row_h + 6.0f * sl_row_h;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);
        float iy = cy;
        rect_tog_enable_gaps_ = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Enable tiling gaps", cfg_.window.enable_gaps, pal, u, true); iy += row_h;
        rect_tog_smartgaps_   = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Smart gaps (no gap on single window)", cfg_.window.smartgaps, pal, u, true); iy += row_h;
        for (int i = 13; i < 19; ++i) { draw_inline_slider(i, iy, i < 18); iy += sl_row_h; }
        cy += card_h + 24.0f * u;
    }

    // ── 5. Tiling, Dwindle & Scroller ──
    cy += vaxp::draw_section_header(canvas, cx, cy, "Tiling, Dwindle & Scroller", pal, u);
    {
        const float card_h = 9.0f * row_h + 5.0f * sl_row_h;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);
        float iy = cy;
        rect_tog_new_master_            = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Insert new window as master", cfg_.window.new_is_master, pal, u, true); iy += row_h;
        rect_tog_dwindle_smart_         = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Dwindle smart split (follow pointer)", cfg_.window.dwindle_smart_split, pal, u, true); iy += row_h;
        rect_tog_dwindle_preserve_      = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Dwindle preserve split orientation", cfg_.window.dwindle_preserve_split, pal, u, true); iy += row_h;
        rect_tog_dwindle_resize_        = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Dwindle smart resize", cfg_.window.dwindle_smart_resize, pal, u, true); iy += row_h;
        rect_tog_dwindle_drop_          = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Dwindle simple split on drag-drop", cfg_.window.dwindle_drop_simple_split, pal, u, true); iy += row_h;
        rect_tog_scroller_focus_        = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Scroller always center focused column", cfg_.window.scroller_focus_center, pal, u, true); iy += row_h;
        rect_tog_scroller_prefer_       = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Scroller prefer center layout", cfg_.window.scroller_prefer_center, pal, u, true); iy += row_h;
        rect_tog_scroller_overspread_   = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Scroller fill screen width", cfg_.window.scroller_prefer_overspread, pal, u, true); iy += row_h;
        rect_tog_scroller_ignore_single_= vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Scroller ignore single-window ratio", cfg_.window.scroller_ignore_proportion_single, pal, u, true); iy += row_h;
        for (int i = 19; i < 24; ++i) { draw_inline_slider(i, iy, i < 23); iy += sl_row_h; }
        cy += card_h + 24.0f * u;
    }

    // ── 6. Overview, Scratchpad & Taskbar Previews ──
    cy += vaxp::draw_section_header(canvas, cx, cy, "Overview, Scratchpad & Previews", pal, u);
    {
        const float card_h = 7.0f * row_h + 5.0f * sl_row_h;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);
        float iy = cy;
        rect_tog_hotarea_ = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Hot corner triggers overview", cfg_.window.enable_hotarea, pal, u, true); iy += row_h;

        canvas.draw_text(ix, iy + row_h * 0.5f + 4.5f * u, "Hot Corner Position", nisaba::Paint(pal.ink), 13.0f * u, "sans");
        float cw = 216.0f * u, ch = 30.0f * u;
        auto crects = vaxp::draw_segmented_control(
            canvas, *nisaba::Rect::from_xywh(cx + avail_w - 16.0f * u - cw, iy + (row_h - ch) * 0.5f, cw, ch),
            {"TL", "TR", "BL", "BR"}, std::clamp(cfg_.window.hotarea_corner, 0, 3),
            mouse_x_, mouse_y_, pal, u, "seg:windows:hotcorner");
        for (int i = 0; i < 4 && i < static_cast<int>(crects.size()); ++i) rects_hotarea_corner_.push_back({crects[i], i});
        iy += row_h;
        vaxp::draw_row_divider(canvas, cx, avail_w, iy, pal, u);

        rect_tog_ov_tab_           = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Overview tab navigation mode", cfg_.window.ov_tab_mode, pal, u, true); iy += row_h;
        rect_tog_single_scratch_   = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Single scratchpad window at a time", cfg_.window.single_scratchpad, pal, u, true); iy += row_h;
        rect_tog_cross_scratch_    = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Scratchpad follows focus across monitors", cfg_.window.scratchpad_cross_monitor, pal, u, true); iy += row_h;
        rect_tog_preview_enabled_  = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Live taskbar window previews", cfg_.keyboard.taskbar_preview_enabled, pal, u, true); iy += row_h;
        rect_tog_preview_min_only_ = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Preview minimized windows only", cfg_.keyboard.taskbar_preview_minimized_only, pal, u, true); iy += row_h;
        for (int i = 24; i < 29; ++i) { draw_inline_slider(i, iy, i < 28); iy += sl_row_h; }
        cy += card_h + 24.0f * u;
    }

    float total_h = (cy + scroll_y_) - start_y;
    float visible_h = content_rect.height() - 16.0f * u;
    max_scroll_ = std::max(0.0f, total_h - visible_h);
    scroll_y_ = std::clamp(scroll_y_, 0.0f, max_scroll_);
    vaxp::draw_scrollbar(canvas, content_rect, scroll_y_, max_scroll_, total_h, pal, u);
}

bool WindowsView::handle_pointer_down(float x, float y) {
    mouse_x_ = x;
    mouse_y_ = y;
    auto& svc = services::AsgardConfigService::instance();

    if (navigate_cb_ && rect_nav_rules_.width() > 0.0f && rect_contains(rect_nav_rules_, x, y)) {
        navigate_cb_(SectionId::WindowRules);
        return true;
    }

    auto check_pills = [&](const std::vector<PillHit>& pills, std::string& field, const char* sec, const char* key) -> bool {
        for (const auto& p : pills) {
            if (rect_contains(p.rect, x, y)) {
                field = p.value;
                svc.set_key(sec, key, p.value);
                return true;
            }
        }
        return false;
    };
    if (check_pills(rects_layout_,     cfg_.window.default_layout,       "window", "default_layout")) return true;
    if (check_pills(rects_anim_open_,  cfg_.window.animation_type_open,  "window", "animation_type_open")) return true;
    if (check_pills(rects_anim_close_, cfg_.window.animation_type_close, "window", "animation_type_close")) return true;

    for (const auto& p : rects_hotarea_corner_) {
        if (rect_contains(p.rect, x, y)) {
            cfg_.window.hotarea_corner = p.value;
            svc.set_int("window", "hotarea_corner", p.value);
            return true;
        }
    }

    for (int i = 0; i < kSliderCount; ++i) {
        if (rect_contains(rect_sliders_[i], x, y)) {
            dragging_slider_ = i;
            float w = std::max(1.0f, rect_sliders_[i].width());
            sliders_[i] = std::clamp((x - rect_sliders_[i].left()) / w, 0.0f, 1.0f);
            commit_slider(i, true);
            return true;
        }
    }

    auto check_toggle = [&](const nisaba::Rect& r, bool& field, const char* sec, const char* key) -> bool {
        if (rect_contains(r, x, y)) {
            field = !field;
            svc.set_bool(sec, key, field);
            return true;
        }
        return false;
    };

    if (check_toggle(rect_tog_animations_,           cfg_.window.animations,                        "window", "animations")) return true;
    if (check_toggle(rect_tog_anim_fade_in_,         cfg_.window.animation_fade_in,                 "window", "animation_fade_in")) return true;
    if (check_toggle(rect_tog_anim_fade_out_,        cfg_.window.animation_fade_out,                "window", "animation_fade_out")) return true;
    if (check_toggle(rect_tog_edge_snap_,            cfg_.window.edge_snap,                         "window", "edge_snap")) return true;
    if (check_toggle(rect_tog_floating_snap_,        cfg_.window.enable_floating_snap,              "window", "enable_floating_snap")) return true;
    if (check_toggle(rect_tog_drag_tile_,            cfg_.window.drag_tile_to_tile,                 "window", "drag_tile_to_tile")) return true;
    if (check_toggle(rect_tog_drag_small_,           cfg_.window.drag_tile_small,                   "window", "drag_tile_small")) return true;

    if (check_toggle(rect_tog_sloppyfocus_,          cfg_.focus.sloppy_focus,                       "focus",  "sloppy_focus")) return true;
    if (check_toggle(rect_tog_warp_cursor_,          cfg_.focus.warp_cursor,                        "focus",  "warp_cursor")) return true;
    if (check_toggle(rect_tog_drag_warp_,            cfg_.focus.drag_warp_cursor,                   "focus",  "drag_warp_cursor")) return true;
    if (check_toggle(rect_tog_focus_cross_mon_,      cfg_.focus.focus_cross_monitor,                "focus",  "focus_cross_monitor")) return true;
    if (check_toggle(rect_tog_exchange_cross_mon_,   cfg_.focus.exchange_cross_monitor,             "focus",  "exchange_cross_monitor")) return true;
    if (check_toggle(rect_tog_focus_cross_tag_,      cfg_.focus.focus_cross_tag,                    "focus",  "focus_cross_tag")) return true;
    if (check_toggle(rect_tog_view_back_,            cfg_.focus.view_current_to_back,               "focus",  "view_current_to_back")) return true;
    if (check_toggle(rect_tog_edge_scroller_focus_,  cfg_.focus.edge_scroller_pointer_focus,        "focus",  "edge_scroller_pointer_focus")) return true;
    if (check_toggle(rect_tog_focus_activate_,       cfg_.focus.focus_on_activate,                  "focus",  "focus_on_activate")) return true;

    if (check_toggle(rect_tog_enable_gaps_,          cfg_.window.enable_gaps,                       "window", "gaps_enabled")) return true;
    if (check_toggle(rect_tog_smartgaps_,            cfg_.window.smartgaps,                         "window", "smart_gaps")) return true;
    if (check_toggle(rect_tog_new_master_,           cfg_.window.new_is_master,                     "window", "new_is_master")) return true;
    if (check_toggle(rect_tog_dwindle_smart_,        cfg_.window.dwindle_smart_split,               "window", "dwindle_smart_split")) return true;
    if (check_toggle(rect_tog_dwindle_preserve_,     cfg_.window.dwindle_preserve_split,            "window", "dwindle_preserve_split")) return true;
    if (check_toggle(rect_tog_dwindle_resize_,       cfg_.window.dwindle_smart_resize,              "window", "dwindle_smart_resize")) return true;
    if (check_toggle(rect_tog_dwindle_drop_,         cfg_.window.dwindle_drop_simple_split,         "window", "dwindle_drop_simple_split")) return true;
    if (check_toggle(rect_tog_scroller_focus_,       cfg_.window.scroller_focus_center,             "window", "scroller_focus_center")) return true;
    if (check_toggle(rect_tog_scroller_prefer_,      cfg_.window.scroller_prefer_center,            "window", "scroller_prefer_center")) return true;
    if (check_toggle(rect_tog_scroller_overspread_,  cfg_.window.scroller_prefer_overspread,        "window", "scroller_prefer_overspread")) return true;
    if (check_toggle(rect_tog_scroller_ignore_single_, cfg_.window.scroller_ignore_proportion_single, "window", "scroller_ignore_proportion_single")) return true;

    if (check_toggle(rect_tog_hotarea_,              cfg_.window.enable_hotarea,                    "window", "enable_hotarea")) return true;
    if (check_toggle(rect_tog_ov_tab_,               cfg_.window.ov_tab_mode,                       "window", "ov_tab_mode")) return true;
    if (check_toggle(rect_tog_single_scratch_,       cfg_.window.single_scratchpad,                 "window", "single_scratchpad")) return true;
    if (check_toggle(rect_tog_cross_scratch_,        cfg_.window.scratchpad_cross_monitor,          "window", "scratchpad_cross_monitor")) return true;
    if (check_toggle(rect_tog_preview_enabled_,      cfg_.keyboard.taskbar_preview_enabled,         "window", "taskbar_preview_enabled")) return true;
    if (check_toggle(rect_tog_preview_min_only_,     cfg_.keyboard.taskbar_preview_minimized_only,  "window", "taskbar_preview_minimized_only")) return true;

    return false;
}

void WindowsView::handle_pointer_move(float x, float y) {
    mouse_x_ = x;
    mouse_y_ = y;
    if (dragging_slider_ >= 0 && dragging_slider_ < kSliderCount) {
        float w = std::max(1.0f, rect_sliders_[dragging_slider_].width());
        sliders_[dragging_slider_] = std::clamp((x - rect_sliders_[dragging_slider_].left()) / w, 0.0f, 1.0f);
        commit_slider(dragging_slider_, false);
    }
}

void WindowsView::handle_pointer_up(float x, float y) {
    mouse_x_ = x;
    mouse_y_ = y;
    if (dragging_slider_ >= 0) {
        commit_slider(dragging_slider_, true);
        dragging_slider_ = -1;
    }
}

bool WindowsView::handle_scroll(float x, float y, float dy) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) return false;
    if (max_scroll_ <= 0.0f) return false;
    float step = (std::abs(dy) > 10.0f) ? (dy * 2.5f) : (dy * 36.0f);
    scroll_y_ = std::clamp(scroll_y_ - step, 0.0f, max_scroll_);
    return true;
}

} // namespace settings
