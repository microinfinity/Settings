#include "settings/views/effects_view.hpp"
#include "settings/vaxp_ui.hpp"
#include "settings/vector_icons.hpp"
#include "nisaba/canvas/paint.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <thread>

namespace settings {

namespace {

struct EffSliderMeta {
    const char* label;
    float min_v;
    float max_v;
    bool is_int;
    int decimals;
    const char* unit;
};

constexpr std::array<EffSliderMeta, 20> kEffSliders = {{
    {"Border Thickness",     0.0f,  10.0f, true,  0, "px"},
    {"Top Border Height",    0.0f,  48.0f, true,  0, "px"},
    {"Corner Radius",        0.0f,  32.0f, true,  0, "px"},
    {"Squircle Power",       1.0f,   5.0f, false, 1, ""},
    {"Pixel Art Scale",      1.0f,   8.0f, false, 1, "x"},
    {"Shadow Size",          0.0f,  64.0f, true,  0, "px"},
    {"Shadow Blur",          0.0f,  64.0f, false, 1, "px"},
    {"Shadow Offset X",    -32.0f,  32.0f, true,  0, "px"},
    {"Shadow Offset Y",    -32.0f,  32.0f, true,  0, "px"},
    {"Blur Radius",          0.0f,  16.0f, false, 1, "px"},
    {"Blur Passes",          1.0f,   6.0f, true,  0, ""},
    {"Blur Brightness",      0.40f,  1.60f, false, 2, ""},
    {"Blur Contrast",        0.40f,  1.60f, false, 2, ""},
    {"Frosted Grain Noise",  0.00f,  0.20f, false, 2, ""},
    {"Backdrop Vibrancy",    0.00f,  1.50f, false, 2, ""},
    {"Transition Speed",   150.0f, 900.0f, true,  0, "ms"},
    {"Cube Zoom",            1.00f,  1.60f, false, 2, "x"},
    {"Cube Tilt",            0.0f,  20.0f, false, 1, "deg"},
    {"Cube Deform",          0.0f,   1.0f, false, 2, ""},
    {"Cube Shading",         0.0f,   0.95f, false, 2, ""},
}};

const char* kColorPresets[] = {
    "#408cf2", "#8c59f2", "#38bdf8", "#34d399",
    "#f59e0b", "#f43f5e", "#e2e8f0", "#2e2930"
};

const char* kShadowPresets[] = {
    "#00000060", "#00000090", "#000000c0", "#000000e6",
    "#0f172aa0", "#1e3a8a88", "#4c1d9588", "#134e4a88"
};

float val_to_norm(float v, float mn, float mx) {
    if (mx <= mn) return 0.0f;
    return std::clamp((v - mn) / (mx - mn), 0.0f, 1.0f);
}

float norm_to_val(float t, float mn, float mx) {
    return mn + std::clamp(t, 0.0f, 1.0f) * (mx - mn);
}

std::string short_filename(const std::string& p) {
    if (p.empty()) return "None";
    std::string fn = std::filesystem::path(p).filename().string();
    if (fn.size() > 22) fn = fn.substr(0, 20) + "…";
    return fn;
}

} // namespace

EffectsView::EffectsView() {
    sync_from_config();
}

void EffectsView::sync_from_config() {
    cfg_ = services::AsgardConfigService::instance().get();
    auto s = [&](int i, float v) {
        if (dragging_slider_ != i) sliders_[i] = val_to_norm(v, kEffSliders[i].min_v, kEffSliders[i].max_v);
    };
    s(0,  static_cast<float>(cfg_.border.thickness));
    s(1,  static_cast<float>(cfg_.border.top_thickness));
    s(2,  static_cast<float>(cfg_.border.border_radius));
    s(3,  cfg_.border.squircle_power);
    s(4,  cfg_.border.pixel_scale);
    s(5,  static_cast<float>(cfg_.border.shadows_size));
    s(6,  cfg_.border.shadows_blur);
    s(7,  static_cast<float>(cfg_.border.shadows_position_x));
    s(8,  static_cast<float>(cfg_.border.shadows_position_y));
    s(9,  cfg_.blur.radius);
    s(10, static_cast<float>(cfg_.blur.passes));
    s(11, cfg_.blur.brightness);
    s(12, cfg_.blur.contrast);
    s(13, cfg_.blur.noise);
    s(14, cfg_.blur.vibrancy);
    s(15, static_cast<float>(cfg_.effects.workspace_transition_ms));
    s(16, cfg_.effects.workspace_cube_zoom);
    s(17, cfg_.effects.workspace_cube_tilt);
    s(18, cfg_.effects.workspace_cube_deform);
    s(19, cfg_.effects.workspace_cube_shading);
}

void EffectsView::update(float /*dt*/) {
    sync_from_config();
}

std::string EffectsView::get_status_badge() const {
    if (cfg_.blur.enabled) return "Blur On";
    return "Minimal";
}

void EffectsView::pick_shader_file(const std::string& section, const std::string& key) {
    if (picking_file_.exchange(true)) return;
    std::thread([this, section, key]() {
        FILE* pipe = popen(
            "zenity --file-selection --title='Choose GLSL Fragment Shader' "
            "--file-filter='GLSL Shaders | *.frag *.glsl *.fs' --file-filter='All files | *' 2>/dev/null",
            "r");
        std::string picked;
        if (pipe) {
            char buf[512];
            while (std::fgets(buf, sizeof(buf), pipe)) picked += buf;
            int rc = pclose(pipe);
            while (!picked.empty() && (picked.back() == '\n' || picked.back() == '\r')) picked.pop_back();
            if (rc == 0 && !picked.empty()) {
                services::AsgardConfigService::instance().set_key(section, key, picked);
            }
        }
        picking_file_.store(false);
    }).detach();
}

void EffectsView::commit_slider(int idx, bool force) {
    if (idx < 0 || idx >= kSliderCount) return;
    auto now = std::chrono::steady_clock::now();
    if (!force && (now - last_commit_) < std::chrono::milliseconds(90)) return;
    last_commit_ = now;

    auto& svc = services::AsgardConfigService::instance();
    float v = norm_to_val(sliders_[idx], kEffSliders[idx].min_v, kEffSliders[idx].max_v);
    switch (idx) {
        case 0:  svc.set_int("border", "thickness", static_cast<int>(std::lround(v))); break;
        case 1:  svc.set_int("border", "top_thickness", static_cast<int>(std::lround(v))); break;
        case 2:  svc.set_int("border", "corner_radius", static_cast<int>(std::lround(v))); break;
        case 3:  svc.set_float("border", "squircle_power", v, 1); break;
        case 4:  svc.set_float("border", "pixel_scale", v, 1); break;
        case 5:  svc.set_int("border", "shadows_size", static_cast<int>(std::lround(v))); break;
        case 6:  svc.set_float("border", "shadows_blur", v, 1); break;
        case 7:  svc.set_int("border", "shadows_position_x", static_cast<int>(std::lround(v))); break;
        case 8:  svc.set_int("border", "shadows_position_y", static_cast<int>(std::lround(v))); break;
        case 9:  svc.set_float("blur", "radius", v, 1); break;
        case 10: svc.set_int("blur", "passes", static_cast<int>(std::lround(v))); break;
        case 11: svc.set_float("blur", "brightness", v, 2); break;
        case 12: svc.set_float("blur", "contrast", v, 2); break;
        case 13: svc.set_float("blur", "noise", v, 2); break;
        case 14: svc.set_float("blur", "vibrancy", v, 2); break;
        case 15: svc.set_int("effects", "workspace_transition_ms", static_cast<int>(std::lround(v))); break;
        case 16: svc.set_float("effects", "workspace_cube_zoom", v, 2); break;
        case 17: svc.set_float("effects", "workspace_cube_tilt", v, 1); break;
        case 18: svc.set_float("effects", "workspace_cube_deform", v, 2); break;
        case 19: svc.set_float("effects", "workspace_cube_shading", v, 2); break;
        default: break;
    }
}

void EffectsView::render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) {
    last_content_rect_ = content_rect;
    rects_border_style_.clear();
    rects_blur_material_.clear();
    rects_active_colors_.clear();
    rects_inactive_colors_.clear();
    rects_accent_colors_.clear();
    rects_urgent_colors_.clear();
    rects_shadow_colors_.clear();
    rects_transition_.clear();

    const float u = scale.u;
    auto col = vaxp::compute_column(content_rect, u);
    const float cx = col.x;
    const float avail_w = col.w;
    const float start_y = content_rect.top() + 12.0f * u;
    float cy = start_y - scroll_y_;

    nisaba::Paint title_p(pal.ink);
    const float ix = cx + 16.0f * u;
    const float iw = avail_w - 32.0f * u;
    const float row_h = 44.0f * u;
    const float sl_row_h = 48.0f * u;
    const float sw_row_h = 52.0f * u;

    auto draw_inline_slider = [&](int idx, float ry, bool divider) {
        const auto& meta = kEffSliders[idx];
        float norm = std::clamp(sliders_[idx], 0.0f, 1.0f);
        float val = norm_to_val(norm, meta.min_v, meta.max_v);
        char vbuf[32];
        if (meta.is_int) std::snprintf(vbuf, sizeof(vbuf), "%d%s", static_cast<int>(std::lround(val)), meta.unit);
        else if (meta.decimals == 1) std::snprintf(vbuf, sizeof(vbuf), "%.1f%s", val, meta.unit);
        else std::snprintf(vbuf, sizeof(vbuf), "%.2f%s", val, meta.unit);
        rect_sliders_[idx] = vaxp::draw_inline_slider_row(canvas, cx, avail_w, ry, sl_row_h, meta.label, vbuf, norm, pal, u, divider);
    };

    auto draw_color_row = [&](float ry, const char* lbl, const std::string& cur_hex,
                              const char* const* presets, std::vector<PillHit>& out, bool divider) {
        canvas.draw_text(ix, ry + sw_row_h * 0.5f + 4.5f * u, lbl, title_p, 13.0f * u, "sans");
        float dot_r = 11.0f * u;
        float cell_w = 32.0f * u;
        float sx0 = cx + avail_w - 16.0f * u - 8.0f * cell_w + (cell_w - dot_r * 2.0f) * 0.5f;
        float ccy = ry + sw_row_h * 0.5f;
        for (int i = 0; i < 8; ++i) {
            float ccx = sx0 + i * cell_w + dot_r;
            auto r = *nisaba::Rect::from_xywh(ccx - 15.0f * u, ccy - 15.0f * u, 30.0f * u, 30.0f * u);
            nisaba::Color col_c = detail::hex_to_color(presets[i], pal.mint);
            bool sel = (cur_hex == presets[i]);
            bool hov = rect_contains(r, mouse_x_, mouse_y_);
            vaxp::draw_vaxp_color_swatch(canvas, ccx, ccy, dot_r, col_c, sel, hov, u);
            out.push_back({r, presets[i]});
        }
        if (divider) vaxp::draw_row_divider(canvas, cx, avail_w, ry + sw_row_h, pal, u);
    };

    // ── 1. Window Borders & Corners ──
    cy += vaxp::draw_section_header(canvas, cx, cy, "Window Borders & Corners", pal, u);
    {
        const float style_h = 52.0f * u;
        const float card_h = 3.0f * row_h + style_h + 5.0f * sl_row_h + 4.0f * sw_row_h;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);

        float iy = cy;
        rect_tog_border_enabled_   = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Enable window borders", cfg_.border.enabled, pal, u, true); iy += row_h;
        rect_tog_no_radius_single_ = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Square single window", cfg_.border.no_radius_when_single, pal, u, true); iy += row_h;
        rect_tog_no_border_single_ = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Hide border when single", cfg_.border.no_border_when_single, pal, u, true); iy += row_h;

        struct StyleOpt { const char* id; const char* label; };
        const StyleOpt styles[] = {
            {"none", "None"}, {"solid", "Solid"}, {"double", "Double"},
            {"gradient", "Grad"}, {"neon", "Neon"}, {"pixel_art", "Pixel"}, {"custom", "Custom"}
        };
        float tray_h = 30.0f * u;
        float tray_y = iy + (style_h - tray_h) * 0.5f;
        std::vector<std::string> slabels;
        int sel_s = -1;
        for (int i = 0; i < 7; ++i) {
            slabels.emplace_back(styles[i].label);
            if (cfg_.border.style == styles[i].id) sel_s = i;
        }
        auto srects = vaxp::draw_segmented_control(
            canvas, *nisaba::Rect::from_xywh(ix, tray_y, iw, tray_h),
            slabels, sel_s, mouse_x_, mouse_y_, pal, u, "seg:effects:border_style");
        for (int i = 0; i < 7 && i < static_cast<int>(srects.size()); ++i) {
            rects_border_style_.push_back({srects[i], styles[i].id});
        }
        iy += style_h;
        vaxp::draw_row_divider(canvas, cx, avail_w, iy, pal, u);

        for (int i = 0; i < 5; ++i) { draw_inline_slider(i, iy, true); iy += sl_row_h; }

        draw_color_row(iy, "Active border color",   cfg_.border.active_color,   kColorPresets, rects_active_colors_, true);   iy += sw_row_h;
        draw_color_row(iy, "Inactive border color", cfg_.border.inactive_color, kColorPresets, rects_inactive_colors_, true); iy += sw_row_h;
        draw_color_row(iy, "Accent border color",   cfg_.border.accent_color,   kColorPresets, rects_accent_colors_, true);   iy += sw_row_h;
        draw_color_row(iy, "Urgent border color",   cfg_.border.urgent_color,   kColorPresets, rects_urgent_colors_, false);
        cy += card_h + 24.0f * u;
    }

    // ── 2. Window Shadows (NEW: full border.shadows* controls) ──
    cy += vaxp::draw_section_header(canvas, cx, cy, "Window Shadows", pal, u);
    {
        const float card_h = 3.0f * row_h + 4.0f * sl_row_h + sw_row_h;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);
        float iy = cy;
        rect_tog_shadows_         = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Enable window shadows", cfg_.border.shadows, pal, u, true); iy += row_h;
        rect_tog_shadow_floating_ = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Floating windows only", cfg_.border.shadow_only_floating, pal, u, true); iy += row_h;
        rect_tog_layer_shadows_   = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Shadows on panels & overlays", cfg_.border.layer_shadows, pal, u, true); iy += row_h;
        for (int i = 5; i < 9; ++i) { draw_inline_slider(i, iy, true); iy += sl_row_h; }
        draw_color_row(iy, "Shadow color", cfg_.border.shadows_color, kShadowPresets, rects_shadow_colors_, false);
        cy += card_h + 24.0f * u;
    }

    // ── 3. Background Blur & Material ──
    cy += vaxp::draw_section_header(canvas, cx, cy, "Background Blur & Material", pal, u);
    {
        const float card_h = 5.0f * row_h + 6.0f * sl_row_h;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);
        float iy = cy;
        rect_tog_blur_enabled_ = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Enable background blur", cfg_.blur.enabled, pal, u, true); iy += row_h;
        rect_tog_blur_layer_   = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Blur panels, dock & popups", cfg_.blur.blur_layer, pal, u, true); iy += row_h;
        rect_tog_blur_opt_     = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Optimized blur caching", cfg_.blur.blur_optimized, pal, u, true); iy += row_h;
        rect_tog_blur_fp16_    = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "FP16 HDR backdrop buffer", cfg_.blur.fp16_backdrop, pal, u, true); iy += row_h;

        // Blur Material Segmented Control (`kawase` | `glass` | `frosted` | `crystal`)
        canvas.draw_text(ix, iy + row_h * 0.5f + 4.5f * u, "Blur Material", title_p, 13.0f * u, "sans");
        struct MatOpt { const char* id; const char* label; };
        const MatOpt mats[] = {{"kawase", "Kawase"}, {"glass", "Glass"}, {"frosted", "Frosted"}, {"crystal", "Crystal"}};
        float mw = 280.0f * u, mh = 30.0f * u;
        float mx = cx + avail_w - mw - 16.0f * u, my = iy + (row_h - mh) * 0.5f;
        int sel_m = 0;
        for (int i = 0; i < 4; ++i) if (cfg_.blur.material == mats[i].id) sel_m = i;
        auto mrects = vaxp::draw_segmented_control(
            canvas, *nisaba::Rect::from_xywh(mx, my, mw, mh),
            {"Kawase", "Glass", "Frosted", "Crystal"}, sel_m, mouse_x_, mouse_y_, pal, u, "seg:effects:blur_material");
        for (int i = 0; i < 4 && i < static_cast<int>(mrects.size()); ++i) {
            rects_blur_material_.push_back({mrects[i], mats[i].id});
        }
        iy += row_h;
        vaxp::draw_row_divider(canvas, cx, avail_w, iy, pal, u);

        for (int i = 9; i < 15; ++i) { draw_inline_slider(i, iy, i < 14); iy += sl_row_h; }
        cy += card_h + 24.0f * u;
    }

    // ── 4. 3D Workspace Transitions ──
    cy += vaxp::draw_section_header(canvas, cx, cy, "Workspace Transitions", pal, u);
    {
        const float card_h = row_h + 5.0f * sl_row_h;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);
        canvas.draw_text(ix, cy + row_h * 0.5f + 4.5f * u, "Transition Style", title_p, 13.0f * u, "sans");
        struct TrOpt { const char* id; const char* label; };
        const TrOpt trs[] = {{"cube", "3D Cube"}, {"none", "Instant"}};
        float tray_w = 186.0f * u, tray_h = 30.0f * u;
        float tray_x = cx + avail_w - tray_w - 16.0f * u, tray_y = cy + (row_h - tray_h) * 0.5f;
        int sel_tr = (cfg_.effects.workspace_transition == "none") ? 1 : 0;
        auto trects = vaxp::draw_segmented_control(
            canvas, *nisaba::Rect::from_xywh(tray_x, tray_y, tray_w, tray_h),
            {"3D Cube", "Instant"}, sel_tr, mouse_x_, mouse_y_, pal, u, "seg:effects:ws_transition");
        for (int i = 0; i < 2 && i < static_cast<int>(trects.size()); ++i) {
            rects_transition_.push_back({trects[i], trs[i].id});
        }
        vaxp::draw_row_divider(canvas, cx, avail_w, cy + row_h, pal, u);
        float iy = cy + row_h;
        for (int i = 15; i < 20; ++i) { draw_inline_slider(i, iy, i < 19); iy += sl_row_h; }
        cy += card_h + 24.0f * u;
    }

    // ── 5. Custom GLSL Shaders (Toggles + .frag File Pickers) ──
    cy += vaxp::draw_section_header(canvas, cx, cy, "Custom GLSL Shaders", pal, u);
    {
        const float sh_row_h = 50.0f * u;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, 5.0f * sh_row_h), pal, u);
        float iy = cy;

        auto draw_shader_row = [&](const char* label, const std::string& path, bool has_tog, bool tog_val,
                                   const char* tog_key, nisaba::Rect& out_tog, nisaba::Rect& out_pick, bool divider) {
            canvas.draw_text(ix, iy + 20.5f * u, label, title_p, 13.0f * u, "sans");
            canvas.draw_text(ix, iy + 37.5f * u, short_filename(path), nisaba::Paint(pal.faint), 11.2f * u, "sans");
            float right_x = cx + avail_w - 16.0f * u;
            if (has_tog) {
                float sw_w = 38.0f * u, sw_h = 20.0f * u;
                out_tog = *nisaba::Rect::from_xywh(right_x - sw_w, iy + (sh_row_h - sw_h) * 0.5f, sw_w, sw_h);
                vaxp::draw_switch(canvas, out_tog.left(), out_tog.top(), tog_val, pal, u, tog_key);
                right_x = out_tog.left() - 10.0f * u;
            } else {
                out_tog = {};
            }
            float bw = 82.0f * u, bh = 28.0f * u;
            out_pick = *nisaba::Rect::from_xywh(right_x - bw, iy + (sh_row_h - bh) * 0.5f, bw, bh);
            vaxp::draw_button(canvas, out_pick, "Choose…", rect_contains(out_pick, mouse_x_, mouse_y_), false, pal, u);
            if (divider) vaxp::draw_row_divider(canvas, cx, avail_w, iy + sh_row_h, pal, u);
            iy += sh_row_h;
        };

        nisaba::Rect dummy_tog{};
        draw_shader_row("Per-window shader",       cfg_.effects.window_shader, true,  cfg_.effects.window_shader_enabled, "tog:sh:win",   rect_tog_window_shader_, rect_pick_window_shader_, true);
        draw_shader_row("Screen post-processing",  cfg_.effects.screen_shader, true,  cfg_.effects.screen_shader_enabled, "tog:sh:scr",   rect_tog_screen_shader_, rect_pick_screen_shader_, true);
        draw_shader_row("Window open animation",   cfg_.effects.open_shader,   true,  cfg_.effects.open_shader_enabled,   "tog:sh:open",  rect_tog_open_shader_,   rect_pick_open_shader_,   true);
        draw_shader_row("Window close animation",  cfg_.effects.close_shader,  true,  cfg_.effects.close_shader_enabled,  "tog:sh:close", rect_tog_close_shader_,  rect_pick_close_shader_,  true);
        draw_shader_row("Custom border shader",    cfg_.border.custom_shader,  false, false,                              "",             dummy_tog,               rect_pick_border_shader_, false);
        cy += 5.0f * sh_row_h + 24.0f * u;
    }

    float total_h = (cy + scroll_y_) - start_y;
    float visible_h = content_rect.height() - 16.0f * u;
    max_scroll_ = std::max(0.0f, total_h - visible_h);
    scroll_y_ = std::clamp(scroll_y_, 0.0f, max_scroll_);
    vaxp::draw_scrollbar(canvas, content_rect, scroll_y_, max_scroll_, total_h, pal, u);
}

bool EffectsView::handle_pointer_down(float x, float y) {
    mouse_x_ = x;
    mouse_y_ = y;
    auto& svc = services::AsgardConfigService::instance();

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

    if (check_pills(rects_border_style_,    cfg_.border.style,          "border",  "style")) return true;
    if (check_pills(rects_blur_material_,   cfg_.blur.material,         "blur",    "material")) return true;
    if (check_pills(rects_active_colors_,   cfg_.border.active_color,   "border",  "active_color")) return true;
    if (check_pills(rects_inactive_colors_, cfg_.border.inactive_color, "border",  "inactive_color")) return true;
    if (check_pills(rects_accent_colors_,   cfg_.border.accent_color,   "border",  "accent_color")) return true;
    if (check_pills(rects_urgent_colors_,   cfg_.border.urgent_color,   "border",  "urgent_color")) return true;
    if (check_pills(rects_shadow_colors_,   cfg_.border.shadows_color,  "border",  "shadows_color")) return true;
    if (check_pills(rects_transition_,      cfg_.effects.workspace_transition, "effects", "workspace_transition")) return true;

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

    if (check_toggle(rect_tog_border_enabled_,   cfg_.border.enabled,               "border",  "enabled")) return true;
    if (check_toggle(rect_tog_no_radius_single_, cfg_.border.no_radius_when_single, "border",  "no_radius_when_single")) return true;
    if (check_toggle(rect_tog_no_border_single_, cfg_.border.no_border_when_single, "border",  "no_border_when_single")) return true;
    if (check_toggle(rect_tog_shadows_,          cfg_.border.shadows,               "border",  "shadows")) return true;
    if (check_toggle(rect_tog_shadow_floating_,  cfg_.border.shadow_only_floating,  "border",  "shadow_only_floating")) return true;
    if (check_toggle(rect_tog_layer_shadows_,    cfg_.border.layer_shadows,         "border",  "layer_shadows")) return true;
    if (check_toggle(rect_tog_blur_enabled_,     cfg_.blur.enabled,                 "blur",    "enabled")) return true;
    if (check_toggle(rect_tog_blur_layer_,       cfg_.blur.blur_layer,              "blur",    "blur_layer")) return true;
    if (check_toggle(rect_tog_blur_opt_,         cfg_.blur.blur_optimized,          "blur",    "blur_optimized")) return true;
    if (check_toggle(rect_tog_blur_fp16_,        cfg_.blur.fp16_backdrop,           "blur",    "fp16_backdrop")) return true;
    if (check_toggle(rect_tog_window_shader_,    cfg_.effects.window_shader_enabled,"effects", "window_shader_enabled")) return true;
    if (check_toggle(rect_tog_screen_shader_,    cfg_.effects.screen_shader_enabled,"effects", "screen_shader_enabled")) return true;
    if (check_toggle(rect_tog_open_shader_,      cfg_.effects.open_shader_enabled,  "effects", "open_shader_enabled")) return true;
    if (check_toggle(rect_tog_close_shader_,     cfg_.effects.close_shader_enabled, "effects", "close_shader_enabled")) return true;

    if (rect_contains(rect_pick_window_shader_, x, y)) { pick_shader_file("effects", "window_shader"); return true; }
    if (rect_contains(rect_pick_screen_shader_, x, y)) { pick_shader_file("effects", "screen_shader"); return true; }
    if (rect_contains(rect_pick_open_shader_, x, y))   { pick_shader_file("effects", "open_shader"); return true; }
    if (rect_contains(rect_pick_close_shader_, x, y))  { pick_shader_file("effects", "close_shader"); return true; }
    if (rect_contains(rect_pick_border_shader_, x, y)) { pick_shader_file("border", "custom_shader"); return true; }

    return false;
}

void EffectsView::handle_pointer_move(float x, float y) {
    mouse_x_ = x;
    mouse_y_ = y;
    if (dragging_slider_ >= 0 && dragging_slider_ < kSliderCount) {
        float w = std::max(1.0f, rect_sliders_[dragging_slider_].width());
        sliders_[dragging_slider_] = std::clamp((x - rect_sliders_[dragging_slider_].left()) / w, 0.0f, 1.0f);
        commit_slider(dragging_slider_, false);
    }
}

void EffectsView::handle_pointer_up(float x, float y) {
    mouse_x_ = x;
    mouse_y_ = y;
    if (dragging_slider_ >= 0) {
        commit_slider(dragging_slider_, true);
        dragging_slider_ = -1;
    }
}

bool EffectsView::handle_scroll(float x, float y, float dy) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) return false;
    if (max_scroll_ <= 0.0f) return false;
    float step = (std::abs(dy) > 10.0f) ? (dy * 2.5f) : (dy * 36.0f);
    scroll_y_ = std::clamp(scroll_y_ - step, 0.0f, max_scroll_);
    return true;
}

} // namespace settings
