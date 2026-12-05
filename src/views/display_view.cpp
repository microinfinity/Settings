#include "settings/views/display_view.hpp"
#include "settings/vaxp_ui.hpp"
#include "settings/services/asgard_config_service.hpp"
#include "nisaba/canvas/paint.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace settings {

namespace {

std::string format_resolution(int32_t w, int32_t h) {
    return std::to_string(w) + " × " + std::to_string(h);
}

std::string format_refresh_hz(int32_t refresh_mHz) {
    double hz = static_cast<double>(refresh_mHz) / 1000.0;
    double nearest = std::round(hz);
    char buf[32];
    if (std::abs(hz - nearest) < 0.04) {
        std::snprintf(buf, sizeof(buf), "%.0f Hz", nearest);
    } else {
        std::snprintf(buf, sizeof(buf), "%.2f Hz", hz);
    }
    return buf;
}

std::string format_scale(double sc) {
    return std::to_string(static_cast<int>(std::lround(sc * 100.0))) + "%";
}

std::string format_rotation(services::DisplayTransform tr) {
    switch (tr) {
        case services::DisplayTransform::Rotate90:  return "90°";
        case services::DisplayTransform::Rotate180: return "180°";
        case services::DisplayTransform::Rotate270: return "270°";
        default:                                    return "Normal";
    }
}

std::string format_percent_int(float v) {
    return std::to_string(static_cast<int>(std::lround(v))) + "%";
}

} // namespace

DisplayView::DisplayView() {
    auto& br = services::BrightnessService::instance();
    br.init();
    int pct = br.brightness();
    if (pct >= 0) brightness_ = pct / 100.0f;

    auto& oms = services::OutputManagerService::instance();
    oms.init();
    oms.set_on_changed([this]() {
        sync_from_service();
    });

    sync_from_service();
}

void DisplayView::sync_from_service() {
    auto& oms = services::OutputManagerService::instance();
    heads_cache_ = oms.get_heads();

    if (heads_cache_.empty()) {
        selected_head_name_ = "eDP-1";
        selected_width_ = 1920;
        selected_height_ = 1080;
        selected_refresh_mHz_ = 60000;
        selected_scale_ = 1.0;
        selected_transform_ = services::DisplayTransform::Normal;
        preferred_width_ = 1920;
        preferred_height_ = 1080;
        preferred_refresh_mHz_ = 60000;
        available_res_ = {{1920, 1080}, {1600, 900}, {1280, 720}};
        available_hz_ = {60000, 120000, 144000};
        return;
    }

    const services::DisplayHeadInfo* active_head = nullptr;
    if (!selected_head_name_.empty()) {
        for (const auto& h : heads_cache_) {
            if (h.name == selected_head_name_) {
                active_head = &h;
                break;
            }
        }
    }

    if (!active_head) {
        auto prim = oms.get_primary_head();
        if (prim) {
            selected_head_name_ = prim->name;
            for (const auto& h : heads_cache_) {
                if (h.name == selected_head_name_) {
                    active_head = &h;
                    break;
                }
            }
        }
    }

    if (!active_head) {
        active_head = &heads_cache_.front();
        selected_head_name_ = active_head->name;
    }

    selected_scale_ = active_head->scale;
    selected_transform_ = active_head->transform;

    preferred_width_ = 0;
    preferred_height_ = 0;
    preferred_refresh_mHz_ = 0;
    for (const auto& m : active_head->modes) {
        if (m.is_preferred) {
            preferred_width_ = m.width;
            preferred_height_ = m.height;
            preferred_refresh_mHz_ = m.refresh_mHz;
            break;
        }
    }

    const auto* cur_mode = active_head->current_mode();
    if (cur_mode) {
        selected_width_ = cur_mode->width;
        selected_height_ = cur_mode->height;
        selected_refresh_mHz_ = cur_mode->refresh_mHz;
    }

    available_res_ = oms.get_available_resolutions(selected_head_name_);
    available_hz_ = oms.get_refresh_rates_for_resolution(selected_head_name_, selected_width_, selected_height_);
}

void DisplayView::update(float dt) {
    services::OutputManagerService::instance().update();
    scroll_y_ += (target_scroll_y_ - scroll_y_) * std::min(1.0f, dt * 15.0f);
}

std::string DisplayView::get_status_badge() const {
    if (selected_width_ > 0 && selected_height_ > 0) {
        double hz = static_cast<double>(selected_refresh_mHz_) / 1000.0;
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%dp %.0fHz", selected_height_, hz);
        return std::string(buf);
    }
    return "1080p";
}

bool DisplayView::handle_scroll(float x, float y, float dy) {
    // If a dropdown popup is open and pointer is inside it, scroll the menu list
    if (open_dropdown_ != DropdownId::None) {
        if (dropdown_menu_rect_.width() > 0.0f && rect_contains(dropdown_menu_rect_, x, y)) {
            if (dropdown_max_scroll_ > 0.5f) {
                float step = (std::abs(dy) > 10.0f) ? (dy * 1.8f) : (dy * 28.0f);
                dropdown_scroll_y_ = std::clamp(dropdown_scroll_y_ - step, 0.0f, dropdown_max_scroll_);
            }
            return true;
        }
        // Scrolling outside the open dropdown closes it cleanly so it never detaches
        open_dropdown_ = DropdownId::None;
        dropdown_menu_rect_ = {};
        dropdown_item_rects_.clear();
    }

    target_scroll_y_ = std::clamp(target_scroll_y_ - dy * 45.0f, 0.0f, max_scroll_y_);
    return true;
}

void DisplayView::open_or_toggle_dropdown(DropdownId id) {
    if (open_dropdown_ == id) {
        open_dropdown_ = DropdownId::None;
        dropdown_menu_rect_ = {};
        dropdown_item_rects_.clear();
        return;
    }
    open_dropdown_ = id;
    dropdown_scroll_y_ = 0.0f;
}

void DisplayView::apply_dropdown_selection(DropdownId id, int index) {
    if (index < 0) return;
    switch (id) {
        case DropdownId::Resolution: {
            if (index < static_cast<int>(available_res_.size())) {
                selected_width_ = available_res_[index].first;
                selected_height_ = available_res_[index].second;
                auto rates = services::OutputManagerService::instance().get_refresh_rates_for_resolution(
                    selected_head_name_, selected_width_, selected_height_);
                available_hz_ = rates;
                if (!rates.empty()) {
                    selected_refresh_mHz_ = rates.front();
                }
                services::OutputManagerService::instance().apply_mode(
                    selected_head_name_, selected_width_, selected_height_, selected_refresh_mHz_);
            }
            break;
        }
        case DropdownId::RefreshRate: {
            if (index < static_cast<int>(available_hz_.size())) {
                selected_refresh_mHz_ = available_hz_[index];
                services::OutputManagerService::instance().apply_mode(
                    selected_head_name_, selected_width_, selected_height_, selected_refresh_mHz_);
            }
            break;
        }
        case DropdownId::Scale: {
            if (index < static_cast<int>(scale_options_.size())) {
                selected_scale_ = scale_options_[index];
                services::OutputManagerService::instance().apply_scale(selected_head_name_, selected_scale_);
            }
            break;
        }
        case DropdownId::Rotation: {
            if (index < static_cast<int>(transform_options_.size())) {
                selected_transform_ = transform_options_[index];
                services::OutputManagerService::instance().apply_transform(selected_head_name_, selected_transform_);
            }
            break;
        }
        case DropdownId::BrightStep: {
            if (index < static_cast<int>(bright_step_options_.size())) {
                bright_step_percent_ = bright_step_options_[index];
                services::AsgardConfigService::instance().set_float("brightness", "step_percent", bright_step_percent_, 1);
            }
            break;
        }
        case DropdownId::MinBright: {
            if (index < static_cast<int>(min_bright_options_.size())) {
                min_brightness_ = min_bright_options_[index];
                services::AsgardConfigService::instance().set_float("brightness", "min_brightness", min_brightness_, 1);
            }
            break;
        }
        case DropdownId::None:
            break;
    }
}

void DisplayView::render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) {
    last_content_rect_ = content_rect;
    rects_screen_tabs_.clear();
    dropdown_item_rects_.clear();
    dropdown_menu_rect_ = {};

    {
        auto bcfg = services::AsgardConfigService::instance().get().brightness;
        brightness_keys_enabled_ = bcfg.enabled;
        brightness_backend_ = bcfg.backend.empty() ? "auto" : bcfg.backend;
        bright_step_percent_ = bcfg.step_percent;
        min_brightness_ = bcfg.min_brightness;
        gamma_fallback_ = bcfg.gamma_fallback;
    }

    const float u = scale.u;
    auto col = vaxp::compute_column(content_rect, u);
    const float cx = col.x;
    const float avail_w = col.w;
    const float start_y = content_rect.top() + 12.0f * u - scroll_y_;
    float cy = start_y;

    nisaba::Paint title_p(pal.ink);

    // ── 1. Screen Name (single monitor) OR SegmentedControl Tabs (multi-monitor)
    // Matches VAXP UI spec 1:1
    std::string active_screen_label = selected_head_name_.empty() ? "Screen" : selected_head_name_;
    for (const auto& h : heads_cache_) {
        if (h.name == selected_head_name_) {
            if (!h.description.empty()) active_screen_label = h.description;
            else if (!h.model.empty()) active_screen_label = h.make + " " + h.model + " (" + h.name + ")";
            else active_screen_label = h.name;
            break;
        }
    }

    if (heads_cache_.size() > 1) {
        const float tab_h = 34.0f * u;
        auto tray_r = *nisaba::Rect::from_xywh(cx, cy, avail_w, tab_h);
        std::vector<std::string> hlabels;
        int sel_h = 0;
        for (size_t i = 0; i < heads_cache_.size(); ++i) {
            hlabels.push_back(heads_cache_[i].name.empty() ? "Screen" : heads_cache_[i].name);
            if (heads_cache_[i].name == selected_head_name_) sel_h = static_cast<int>(i);
        }
        const float tab_mx = (open_dropdown_ == DropdownId::None) ? mouse_x_ : -1000.0f;
        const float tab_my = (open_dropdown_ == DropdownId::None) ? mouse_y_ : -1000.0f;
        auto hrects = vaxp::draw_segmented_control(
            canvas, tray_r, hlabels, sel_h, tab_mx, tab_my, pal, u, "seg:display:screens");
        for (size_t i = 0; i < hrects.size() && i < heads_cache_.size(); ++i) {
            rects_screen_tabs_.push_back({hrects[i], heads_cache_[i].name});
        }
        cy += tab_h + 12.0f * u;
    } else {
        cy += vaxp::draw_section_header(canvas, cx, cy, active_screen_label, pal, u);
    }

    // ── 2. Unified Display Modes Card (VAXP Card::Style::List: Brightness + 4 RowComboBoxes)
    {
        const float sl_row_h = 52.0f * u; // metrics::controlRowHeight = 52
        const float row_h = 44.0f * u;    // metrics::rowHeight = 44
        const float card_h = sl_row_h + row_h * 4.0f;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);

        // Row 1: Brightness (`HalfRow` — slider spans right half of the card)
        canvas.draw_text(cx + 16.0f * u, cy + sl_row_h * 0.5f + 4.5f * u, "Brightness", title_p, 13.0f * u, "sans");
        {
            float half_w = std::max(160.0f * u, (avail_w - 32.0f * u) * 0.50f);
            float sl_w = std::max(110.0f * u, half_w - 44.0f * u);
            float sl_x = cx + avail_w - 16.0f * u - 22.0f * u - sl_w;
            float sl_h = 22.0f * u;
            float sl_y = cy + (sl_row_h - sl_h) * 0.5f;
            vaxp::draw_sun(canvas, sl_x - 16.0f * u, cy + sl_row_h * 0.5f, 4.8f * u, pal.faint, u);
            rect_slider_bright_ = *nisaba::Rect::from_xywh(sl_x, sl_y, sl_w, sl_h);
            vaxp::draw_slider(canvas, sl_x, sl_y, sl_w, sl_h, brightness_, pal, u);
            vaxp::draw_sun(canvas, sl_x + sl_w + 15.0f * u, cy + sl_row_h * 0.5f, 7.0f * u, pal.faint, u);
        }
        vaxp::draw_row_divider(canvas, cx, avail_w, cy + sl_row_h, pal, u);

        const float eff_mx = (open_dropdown_ == DropdownId::None) ? mouse_x_ : -1000.0f;
        const float eff_my = (open_dropdown_ == DropdownId::None) ? mouse_y_ : -1000.0f;

        // Row 2: Resolution (VAXP RowComboBox)
        float ry = cy + sl_row_h;
        rect_dd_res_ = vaxp::draw_inline_dropdown_row(
            canvas, cx, avail_w, ry, row_h,
            "Resolution", format_resolution(selected_width_, selected_height_),
            open_dropdown_ == DropdownId::Resolution, eff_mx, eff_my, pal, u, true);

        // Row 3: Refresh rate (VAXP RowComboBox)
        ry += row_h;
        rect_dd_hz_ = vaxp::draw_inline_dropdown_row(
            canvas, cx, avail_w, ry, row_h,
            "Refresh rate", format_refresh_hz(selected_refresh_mHz_),
            open_dropdown_ == DropdownId::RefreshRate, eff_mx, eff_my, pal, u, true);

        // Row 4: Scale (VAXP RowComboBox)
        ry += row_h;
        rect_dd_scale_ = vaxp::draw_inline_dropdown_row(
            canvas, cx, avail_w, ry, row_h,
            "Scale", format_scale(selected_scale_),
            open_dropdown_ == DropdownId::Scale, eff_mx, eff_my, pal, u, true);

        // Row 5: Rotation (VAXP RowComboBox)
        ry += row_h;
        rect_dd_rot_ = vaxp::draw_inline_dropdown_row(
            canvas, cx, avail_w, ry, row_h,
            "Rotation", format_rotation(selected_transform_),
            open_dropdown_ == DropdownId::Rotation, eff_mx, eff_my, pal, u, false);

        cy += card_h + 24.0f * u;
    }

    // ── 3. Backlight & Hardware Keys (Asgard-specific features adapted to VAXP RowComboBox + Switch)
    rects_bright_backend_.clear();
    {
        cy += vaxp::draw_section_header(canvas, cx, cy, "Backlight & Hardware Keys", pal, u);
        const float row_h = 44.0f * u;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, row_h * 5.0f), pal, u);

        const float eff_mx = (open_dropdown_ == DropdownId::None) ? mouse_x_ : -1000.0f;
        const float eff_my = (open_dropdown_ == DropdownId::None) ? mouse_y_ : -1000.0f;

        rect_bright_keys_tog_ = vaxp::draw_inline_toggle_row(
            canvas, cx, avail_w, cy, row_h,
            "Compositor Brightness Keys", brightness_keys_enabled_, pal, u, true);

        rect_dd_bright_step_ = vaxp::draw_inline_dropdown_row(
            canvas, cx, avail_w, cy + row_h, row_h,
            "Brightness Key Step", format_percent_int(bright_step_percent_),
            open_dropdown_ == DropdownId::BrightStep, eff_mx, eff_my, pal, u, true);

        rect_dd_min_bright_ = vaxp::draw_inline_dropdown_row(
            canvas, cx, avail_w, cy + row_h * 2.0f, row_h,
            "Minimum Brightness Floor", format_percent_int(min_brightness_),
            open_dropdown_ == DropdownId::MinBright, eff_mx, eff_my, pal, u, true);

        rect_gamma_tog_ = vaxp::draw_inline_toggle_row(
            canvas, cx, avail_w, cy + row_h * 3.0f, row_h,
            "Software Gamma Fallback", gamma_fallback_, pal, u, true);

        float by_row = cy + row_h * 4.0f;
        canvas.draw_text(cx + 16.0f * u, by_row + row_h * 0.5f + 4.5f * u, "Backlight Backend", title_p, 13.0f * u, "sans");
        const char* bb_ids[4] = {"auto", "sysfs", "logind", "gamma"};
        int bbsel = 0;
        for (int i = 0; i < 4; ++i) if (brightness_backend_ == bb_ids[i]) bbsel = i;
        float bbw = 264.0f * u, bbh = 30.0f * u;
        auto bbrs = vaxp::draw_segmented_control(
            canvas, *nisaba::Rect::from_xywh(cx + avail_w - 16.0f * u - bbw, by_row + (row_h - bbh) * 0.5f, bbw, bbh),
            {"Auto", "Sysfs", "Logind", "Gamma"}, bbsel, eff_mx, eff_my, pal, u, "seg:disp:bbackend");
        for (int i = 0; i < 4 && i < static_cast<int>(bbrs.size()); ++i) {
            rects_bright_backend_.emplace_back(bbrs[i], bb_ids[i]);
        }

        cy += row_h * 5.0f + 24.0f * u;
    }

    // Page scrollbar
    float total_content_h = cy - start_y;
    max_scroll_y_ = std::max(0.0f, total_content_h - content_rect.height() + 24.0f * u);
    scroll_y_ = std::clamp(scroll_y_, 0.0f, max_scroll_y_);
    target_scroll_y_ = std::clamp(target_scroll_y_, 0.0f, max_scroll_y_);
    vaxp::draw_scrollbar(canvas, content_rect, scroll_y_, max_scroll_y_, total_content_h, pal, u);

    // ── 4. Topmost Floating VAXP Dropdown Popup Menu
    if (open_dropdown_ != DropdownId::None) {
        nisaba::Rect anchor{};
        std::vector<std::string> items;
        int sel_idx = -1;

        switch (open_dropdown_) {
            case DropdownId::Resolution: {
                anchor = rect_dd_res_;
                for (size_t i = 0; i < available_res_.size(); ++i) {
                    const auto [w, h] = available_res_[i];
                    std::string lbl = format_resolution(w, h);
                    if (w == preferred_width_ && h == preferred_height_) {
                        lbl += " (Recommended)";
                    }
                    items.push_back(std::move(lbl));
                    if (w == selected_width_ && h == selected_height_) {
                        sel_idx = static_cast<int>(i);
                    }
                }
                break;
            }
            case DropdownId::RefreshRate: {
                anchor = rect_dd_hz_;
                for (size_t i = 0; i < available_hz_.size(); ++i) {
                    std::string lbl = format_refresh_hz(available_hz_[i]);
                    if (selected_width_ == preferred_width_ && selected_height_ == preferred_height_ &&
                        std::abs(available_hz_[i] - preferred_refresh_mHz_) < 50) {
                        lbl += " (Recommended)";
                    }
                    items.push_back(std::move(lbl));
                    if (std::abs(available_hz_[i] - selected_refresh_mHz_) < 50) {
                        sel_idx = static_cast<int>(i);
                    }
                }
                break;
            }
            case DropdownId::Scale: {
                anchor = rect_dd_scale_;
                for (size_t i = 0; i < scale_options_.size(); ++i) {
                    std::string lbl = format_scale(scale_options_[i]);
                    if (std::abs(scale_options_[i] - 1.0) < 0.01) {
                        lbl += " (Recommended)";
                    }
                    items.push_back(std::move(lbl));
                    if (std::abs(scale_options_[i] - selected_scale_) < 0.05) {
                        sel_idx = static_cast<int>(i);
                    }
                }
                break;
            }
            case DropdownId::Rotation: {
                anchor = rect_dd_rot_;
                for (size_t i = 0; i < transform_options_.size(); ++i) {
                    items.push_back(format_rotation(transform_options_[i]));
                    if (transform_options_[i] == selected_transform_) {
                        sel_idx = static_cast<int>(i);
                    }
                }
                break;
            }
            case DropdownId::BrightStep: {
                anchor = rect_dd_bright_step_;
                for (size_t i = 0; i < bright_step_options_.size(); ++i) {
                    items.push_back(format_percent_int(bright_step_options_[i]));
                    if (std::abs(bright_step_options_[i] - bright_step_percent_) < 0.5f) {
                        sel_idx = static_cast<int>(i);
                    }
                }
                break;
            }
            case DropdownId::MinBright: {
                anchor = rect_dd_min_bright_;
                for (size_t i = 0; i < min_bright_options_.size(); ++i) {
                    items.push_back(format_percent_int(min_bright_options_[i]));
                    if (std::abs(min_bright_options_[i] - min_brightness_) < 0.5f) {
                        sel_idx = static_cast<int>(i);
                    }
                }
                break;
            }
            case DropdownId::None:
                break;
        }

        dropdown_menu_rect_ = vaxp::draw_dropdown_menu(
            canvas, anchor, content_rect, items, sel_idx,
            dropdown_scroll_y_, dropdown_max_scroll_, dropdown_item_rects_,
            mouse_x_, mouse_y_, pal, u);
    }
}

bool DisplayView::handle_pointer_down(float x, float y) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) {
        open_dropdown_ = DropdownId::None;
        return false;
    }

    // 1. If a dropdown menu is open, handle menu item click or outside dismiss first
    if (open_dropdown_ != DropdownId::None) {
        for (const auto& [r, idx] : dropdown_item_rects_) {
            if (rect_contains(r, x, y)) {
                DropdownId active = open_dropdown_;
                open_dropdown_ = DropdownId::None;
                dropdown_menu_rect_ = {};
                dropdown_item_rects_.clear();
                apply_dropdown_selection(active, idx);
                return true;
            }
        }
        // Clicking inside menu chrome (e.g. margin/scrollbar) keeps it open
        if (dropdown_menu_rect_.width() > 0.0f && rect_contains(dropdown_menu_rect_, x, y)) {
            return true;
        }

        // Clicking another dropdown trigger switches directly to that dropdown
        auto check_trigger = [&](const nisaba::Rect& tr, DropdownId id) -> bool {
            if (tr.width() > 0.0f && rect_contains(tr, x, y)) {
                open_or_toggle_dropdown(id);
                return true;
            }
            return false;
        };
        if (check_trigger(rect_dd_res_, DropdownId::Resolution)) return true;
        if (check_trigger(rect_dd_hz_, DropdownId::RefreshRate)) return true;
        if (check_trigger(rect_dd_scale_, DropdownId::Scale)) return true;
        if (check_trigger(rect_dd_rot_, DropdownId::Rotation)) return true;
        if (check_trigger(rect_dd_bright_step_, DropdownId::BrightStep)) return true;
        if (check_trigger(rect_dd_min_bright_, DropdownId::MinBright)) return true;

        // Otherwise close the open dropdown cleanly
        open_dropdown_ = DropdownId::None;
        dropdown_menu_rect_ = {};
        dropdown_item_rects_.clear();
        return true;
    }

    // 2. Multi-monitor SegmentedControl tabs
    for (const auto& [r, hname] : rects_screen_tabs_) {
        if (rect_contains(r, x, y)) {
            selected_head_name_ = hname;
            sync_from_service();
            return true;
        }
    }

    // 3. Brightness slider
    if (rect_contains(rect_slider_bright_, x, y)) {
        dragging_brightness_ = true;
        float progress = (x - rect_slider_bright_.left()) / rect_slider_bright_.width();
        brightness_ = std::clamp(progress, 0.05f, 1.0f);
        services::BrightnessService::instance().set_brightness(static_cast<int>(brightness_ * 100.0f));
        return true;
    }

    // 4. VAXP RowComboBox dropdown triggers
    if (rect_contains(rect_dd_res_, x, y)) { open_or_toggle_dropdown(DropdownId::Resolution); return true; }
    if (rect_contains(rect_dd_hz_, x, y)) { open_or_toggle_dropdown(DropdownId::RefreshRate); return true; }
    if (rect_contains(rect_dd_scale_, x, y)) { open_or_toggle_dropdown(DropdownId::Scale); return true; }
    if (rect_contains(rect_dd_rot_, x, y)) { open_or_toggle_dropdown(DropdownId::Rotation); return true; }
    if (rect_contains(rect_dd_bright_step_, x, y)) { open_or_toggle_dropdown(DropdownId::BrightStep); return true; }
    if (rect_contains(rect_dd_min_bright_, x, y)) { open_or_toggle_dropdown(DropdownId::MinBright); return true; }

    // 5. Brightness Keys, Software Gamma Fallback & Backend
    if (rect_contains(rect_bright_keys_tog_, x, y)) {
        brightness_keys_enabled_ = !brightness_keys_enabled_;
        services::AsgardConfigService::instance().set_bool("brightness", "enabled", brightness_keys_enabled_);
        return true;
    }
    if (rect_contains(rect_gamma_tog_, x, y)) {
        gamma_fallback_ = !gamma_fallback_;
        services::AsgardConfigService::instance().set_bool("brightness", "gamma_fallback", gamma_fallback_);
        return true;
    }
    for (const auto& [br, bval] : rects_bright_backend_) {
        if (rect_contains(br, x, y)) {
            brightness_backend_ = bval;
            services::AsgardConfigService::instance().set_key("brightness", "backend", bval);
            return true;
        }
    }

    return false;
}

void DisplayView::handle_pointer_move(float x, float y) {
    mouse_x_ = x;
    mouse_y_ = y;
    if (dragging_brightness_) {
        float progress = (x - rect_slider_bright_.left()) / rect_slider_bright_.width();
        brightness_ = std::clamp(progress, 0.05f, 1.0f);
        services::BrightnessService::instance().set_brightness(static_cast<int>(brightness_ * 100.0f));
    }
}

void DisplayView::handle_pointer_up(float /*x*/, float /*y*/) {
    dragging_brightness_ = false;
}

} // namespace settings
