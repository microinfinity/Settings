#include "settings/views/mouse_view.hpp"
#include "settings/vaxp_ui.hpp"
#include "settings/vector_icons.hpp"
#include "nisaba/canvas/paint.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace settings {

MouseView::MouseView() {
    sync_from_config();
}

void MouseView::sync_from_config() {
    cfg_ = services::AsgardConfigService::instance().get().touchpad;
    if (dragging_slider_ != 0) sliders_[0] = std::clamp((cfg_.accel_speed + 1.0f) * 0.5f, 0.0f, 1.0f);
    if (dragging_slider_ != 1) sliders_[1] = std::clamp((cfg_.swipe_threshold - 20.0f) / 230.0f, 0.0f, 1.0f);
    if (dragging_slider_ != 2) sliders_[2] = std::clamp((cfg_.edge_width - 0.02f) / 0.23f, 0.0f, 1.0f);
    if (dragging_slider_ != 3) sliders_[3] = std::clamp((cfg_.edge_sensitivity - 0.2f) / 4.8f, 0.0f, 1.0f);
    if (dragging_slider_ != 4) sliders_[4] = std::clamp((cfg_.edge_step - 0.5f) / 19.5f, 0.0f, 1.0f);
}

void MouseView::update(float /*dt*/) {
    sync_from_config();
}

std::string MouseView::get_status_badge() const {
    if (cfg_.accel_profile == "flat") return "Flat";
    if (cfg_.accel_profile == "adaptive") return "Adaptive";
    return "Default";
}

void MouseView::commit_slider(int idx, bool force) {
    auto now = std::chrono::steady_clock::now();
    if (!force && (now - last_commit_) < std::chrono::milliseconds(90)) return;
    last_commit_ = now;

    auto& svc = services::AsgardConfigService::instance();
    if (idx == 0) {
        float speed = -1.0f + std::clamp(sliders_[0], 0.0f, 1.0f) * 2.0f;
        cfg_.accel_speed = speed;
        svc.set_float("touchpad", "accel_speed", speed, 2);
    } else if (idx == 1) {
        float thr = 20.0f + std::clamp(sliders_[1], 0.0f, 1.0f) * 230.0f;
        cfg_.swipe_threshold = thr;
        svc.set_float("touchpad", "swipe_threshold", std::round(thr), 1);
    } else if (idx == 2) {
        float ew = 0.02f + std::clamp(sliders_[2], 0.0f, 1.0f) * 0.23f;
        cfg_.edge_width = ew;
        svc.set_float("touchpad", "edge_width", ew, 2);
    } else if (idx == 3) {
        float es = 0.2f + std::clamp(sliders_[3], 0.0f, 1.0f) * 4.8f;
        cfg_.edge_sensitivity = es;
        svc.set_float("touchpad", "edge_sensitivity", es, 2);
    } else if (idx == 4) {
        float est = 0.5f + std::clamp(sliders_[4], 0.0f, 1.0f) * 19.5f;
        cfg_.edge_step = est;
        svc.set_float("touchpad", "edge_step", est, 1);
    }
}

void MouseView::render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) {
    last_content_rect_ = content_rect;
    rects_accel_profile_.clear();
    rects_scroll_method_.clear();
    rects_click_method_.clear();
    rects_tap_map_.clear();
    rects_send_events_.clear();

    const float u = scale.u;
    auto col = vaxp::compute_column(content_rect, u);
    const float cx = col.x;
    const float avail_w = col.w;
    const float start_y = content_rect.top() + 12.0f * u;
    float cy = start_y - scroll_y_;

    nisaba::Paint title_p(pal.ink);
    const float row_h = 44.0f * u;
    const float sl_row_h = 48.0f * u;

    auto draw_seg_row = [&](float ry, const char* title,
                            const std::vector<std::pair<const char*, const char*>>& opts,
                            const std::string& current, std::vector<PillHit>& out, bool divider) {
        canvas.draw_text(cx + 16.0f * u, ry + row_h * 0.5f + 4.5f * u, title, title_p, 13.0f * u, "sans");
        float tray_w = (opts.size() == 2 ? 190.0f : 264.0f) * u, tray_h = 30.0f * u;
        float tray_x = cx + avail_w - tray_w - 16.0f * u, tray_y = ry + (row_h - tray_h) * 0.5f;
        std::vector<std::string> labels;
        int sel_i = -1;
        for (size_t i = 0; i < opts.size(); ++i) {
            labels.emplace_back(opts[i].second);
            if (current == opts[i].first) sel_i = static_cast<int>(i);
        }
        auto rects = vaxp::draw_segmented_control(
            canvas, *nisaba::Rect::from_xywh(tray_x, tray_y, tray_w, tray_h),
            labels, sel_i, mouse_x_, mouse_y_, pal, u, std::string("seg:mouse:") + title);
        for (size_t i = 0; i < rects.size() && i < opts.size(); ++i) {
            out.push_back({rects[i], opts[i].first});
        }
        if (divider) vaxp::draw_row_divider(canvas, cx, avail_w, ry + row_h, pal, u);
    };

    // 1. Tracking & Profiles
    cy += vaxp::draw_section_header(canvas, cx, cy, "Tracking & Profiles", pal, u);
    {
        const float card_h = sl_row_h + 5.0f * row_h;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);

        float speed = -1.0f + sliders_[0] * 2.0f;
        char sbuf[32];
        std::snprintf(sbuf, sizeof(sbuf), "%+.2f", speed);
        rect_sliders_[0] = vaxp::draw_inline_slider_row(canvas, cx, avail_w, cy, sl_row_h, "Tracking speed", sbuf, sliders_[0], pal, u, true);

        float iy = cy + sl_row_h;
        draw_seg_row(iy, "Acceleration Profile", {{"default", "Default"}, {"flat", "Flat"}, {"adaptive", "Adaptive"}}, cfg_.accel_profile, rects_accel_profile_, true); iy += row_h;
        draw_seg_row(iy, "Scroll Method", {{"two_finger", "2-Finger"}, {"edge", "Edge"}, {"no_scroll", "Off"}}, cfg_.scroll_method, rects_scroll_method_, true); iy += row_h;
        draw_seg_row(iy, "Click Method", {{"default", "Default"}, {"button_areas", "Areas"}, {"clickfinger", "Fingers"}}, cfg_.click_method, rects_click_method_, true); iy += row_h;
        draw_seg_row(iy, "Tap Button Map", {{"lrm", "L / R / M"}, {"lmr", "L / M / R"}}, cfg_.tap_button_map, rects_tap_map_, true); iy += row_h;
        draw_seg_row(iy, "Touchpad Input", {{"enabled", "Always On"}, {"disabled_on_external_mouse", "Auto Off"}, {"disabled", "Disabled"}}, cfg_.send_events_mode, rects_send_events_, false);
        cy += card_h + 24.0f * u;
    }

    // 2. Point & Click
    cy += vaxp::draw_section_header(canvas, cx, cy, "Point & Click", pal, u);
    {
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, 6.0f * row_h), pal, u);
        float iy = cy;
        rect_natural_tog_   = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Natural scrolling", cfg_.natural_scroll, pal, u, true); iy += row_h;
        rect_tap_tog_       = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Tap to click", cfg_.tap_to_click, pal, u, true); iy += row_h;
        rect_tap_drag_tog_  = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Tap and drag", cfg_.tap_and_drag, pal, u, true); iy += row_h;
        rect_drag_lock_tog_ = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Drag lock", cfg_.drag_lock, pal, u, true); iy += row_h;
        rect_dwt_tog_       = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Disable touchpad while typing", cfg_.disable_while_typing, pal, u, true); iy += row_h;
        rect_mid_emul_tog_  = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Middle click emulation", cfg_.middle_emulation, pal, u, false);
        cy += 6.0f * row_h + 24.0f * u;
    }

    // 3. Multi-Finger Gestures
    cy += vaxp::draw_section_header(canvas, cx, cy, "Multi-Finger Gestures", pal, u);
    {
        const float card_h = 2.0f * row_h + sl_row_h;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);
        float iy = cy;
        rect_swipe_tog_      = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Multi-finger swipe gestures", cfg_.swipe_gestures, pal, u, true); iy += row_h;
        rect_swipe_cont_tog_ = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Continuous swipe tracking", cfg_.swipe_continuous, pal, u, true); iy += row_h;

        float thr = 20.0f + sliders_[1] * 230.0f;
        char tbuf[32];
        std::snprintf(tbuf, sizeof(tbuf), "%d px", static_cast<int>(std::lround(thr)));
        rect_sliders_[1] = vaxp::draw_inline_slider_row(canvas, cx, avail_w, iy, sl_row_h, "Swipe trigger threshold", tbuf, sliders_[1], pal, u, false);
        cy += card_h + 24.0f * u;
    }

    // 4. Touchpad Edge Swipes (NEW: all 6 touchpad.edge_* properties!)
    cy += vaxp::draw_section_header(canvas, cx, cy, "Edge Swipes (Brightness & Volume)", pal, u);
    {
        const float card_h = 3.0f * row_h + 3.0f * sl_row_h;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);
        float iy = cy;
        rect_edge_swipes_tog_ = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Enable touchpad edge swipes", cfg_.edge_swipes, pal, u, true); iy += row_h;
        rect_edge_left_tog_   = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Left edge adjusts brightness", cfg_.edge_left_brightness, pal, u, true); iy += row_h;
        rect_edge_right_tog_  = vaxp::draw_inline_toggle_row(canvas, cx, avail_w, iy, row_h, "Right edge adjusts volume", cfg_.edge_right_volume, pal, u, true); iy += row_h;

        char b2[32], b3[32], b4[32];
        std::snprintf(b2, sizeof(b2), "%d%%", static_cast<int>(std::lround((0.02f + sliders_[2] * 0.23f) * 100.0f)));
        std::snprintf(b3, sizeof(b3), "%.2fx", 0.2f + sliders_[3] * 4.8f);
        std::snprintf(b4, sizeof(b4), "%.1f%%", 0.5f + sliders_[4] * 19.5f);
        rect_sliders_[2] = vaxp::draw_inline_slider_row(canvas, cx, avail_w, iy, sl_row_h, "Edge zone width", b2, sliders_[2], pal, u, true); iy += sl_row_h;
        rect_sliders_[3] = vaxp::draw_inline_slider_row(canvas, cx, avail_w, iy, sl_row_h, "Edge swipe sensitivity", b3, sliders_[3], pal, u, true); iy += sl_row_h;
        rect_sliders_[4] = vaxp::draw_inline_slider_row(canvas, cx, avail_w, iy, sl_row_h, "Edge adjustment step", b4, sliders_[4], pal, u, false);
        cy += card_h + 24.0f * u;
    }

    float total_h = (cy + scroll_y_) - start_y;
    float visible_h = content_rect.height() - 16.0f * u;
    max_scroll_ = std::max(0.0f, total_h - visible_h);
    scroll_y_ = std::clamp(scroll_y_, 0.0f, max_scroll_);
    vaxp::draw_scrollbar(canvas, content_rect, scroll_y_, max_scroll_, total_h, pal, u);
}

bool MouseView::handle_pointer_down(float x, float y) {
    mouse_x_ = x;
    mouse_y_ = y;
    auto& svc = services::AsgardConfigService::instance();

    for (int i = 0; i < kSliderCount; ++i) {
        if (rect_contains(rect_sliders_[i], x, y)) {
            dragging_slider_ = i;
            float w = std::max(1.0f, rect_sliders_[i].width());
            sliders_[i] = std::clamp((x - rect_sliders_[i].left()) / w, 0.0f, 1.0f);
            commit_slider(i, true);
            return true;
        }
    }

    auto check_pills = [&](const std::vector<PillHit>& pills, std::string& field, const char* key) -> bool {
        for (const auto& p : pills) {
            if (rect_contains(p.rect, x, y)) {
                field = p.value;
                svc.set_key("touchpad", key, p.value);
                return true;
            }
        }
        return false;
    };
    if (check_pills(rects_accel_profile_, cfg_.accel_profile,    "accel_profile")) return true;
    if (check_pills(rects_scroll_method_, cfg_.scroll_method,    "scroll_method")) return true;
    if (check_pills(rects_click_method_,  cfg_.click_method,     "click_method")) return true;
    if (check_pills(rects_tap_map_,       cfg_.tap_button_map,   "tap_button_map")) return true;
    if (check_pills(rects_send_events_,   cfg_.send_events_mode, "send_events_mode")) return true;

    auto check_toggle = [&](const nisaba::Rect& r, bool& field, const char* key) -> bool {
        if (rect_contains(r, x, y)) {
            field = !field;
            svc.set_bool("touchpad", key, field);
            return true;
        }
        return false;
    };

    if (check_toggle(rect_natural_tog_,     cfg_.natural_scroll,       "natural_scroll")) return true;
    if (check_toggle(rect_tap_tog_,         cfg_.tap_to_click,         "tap_to_click")) return true;
    if (check_toggle(rect_tap_drag_tog_,    cfg_.tap_and_drag,         "tap_and_drag")) return true;
    if (check_toggle(rect_drag_lock_tog_,   cfg_.drag_lock,            "tap_drag_lock")) return true;
    if (check_toggle(rect_dwt_tog_,         cfg_.disable_while_typing, "disable_while_typing")) return true;
    if (check_toggle(rect_mid_emul_tog_,    cfg_.middle_emulation,     "middle_emulation")) return true;
    if (check_toggle(rect_swipe_tog_,       cfg_.swipe_gestures,       "swipe_gestures")) return true;
    if (check_toggle(rect_swipe_cont_tog_,  cfg_.swipe_continuous,     "swipe_continuous")) return true;
    if (check_toggle(rect_edge_swipes_tog_, cfg_.edge_swipes,          "edge_swipes")) return true;
    if (check_toggle(rect_edge_left_tog_,   cfg_.edge_left_brightness, "edge_left_brightness")) return true;
    if (check_toggle(rect_edge_right_tog_,  cfg_.edge_right_volume,    "edge_right_volume")) return true;

    return false;
}

void MouseView::handle_pointer_move(float x, float y) {
    mouse_x_ = x;
    mouse_y_ = y;
    if (dragging_slider_ >= 0 && dragging_slider_ < kSliderCount) {
        float w = std::max(1.0f, rect_sliders_[dragging_slider_].width());
        sliders_[dragging_slider_] = std::clamp((x - rect_sliders_[dragging_slider_].left()) / w, 0.0f, 1.0f);
        commit_slider(dragging_slider_, false);
    }
}

void MouseView::handle_pointer_up(float x, float y) {
    mouse_x_ = x;
    mouse_y_ = y;
    if (dragging_slider_ >= 0) {
        commit_slider(dragging_slider_, true);
        dragging_slider_ = -1;
    }
}

bool MouseView::handle_scroll(float x, float y, float dy) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) return false;
    if (max_scroll_ <= 0.0f) return false;
    float step = (std::abs(dy) > 10.0f) ? (dy * 2.5f) : (dy * 36.0f);
    scroll_y_ = std::clamp(scroll_y_ - step, 0.0f, max_scroll_);
    return true;
}

} // namespace settings
