#include "settings/views/system_region_view.hpp"
#include "settings/vaxp_ui.hpp"
#include "settings/services/config_service.hpp"
#include "nisaba/canvas/paint.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>

namespace settings {

namespace {

int days_in_month(int year, int month) {
    static const int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int m = std::clamp(month, 1, 12);
    int d = kDays[m - 1];
    if (m == 2 && ((year % 4 == 0 && year % 100 != 0) || (year % 400 == 0))) {
        d = 29;
    }
    return d;
}

std::string find_locale_display(const services::SystemPrefsState& st, const std::string& code) {
    for (const auto& loc : st.locales) {
        if (loc.code == code && !loc.display_name.empty()) {
            return loc.display_name;
        }
    }
    return code.empty() ? "Default" : code;
}

void draw_info_row(nisaba::gpu::GpuCanvas& canvas, float card_x, float card_w, float ry, float row_h,
                   const std::string& label, const std::string& value,
                   const Palette& pal, float u, bool divider) {
    float ty = ry + row_h * 0.5f + 4.5f * u;
    canvas.draw_text(card_x + 16.0f * u, ty, label, nisaba::Paint(pal.ink), 13.0f * u, "sans");
    float vw = static_cast<float>(value.size()) * 6.4f * u;
    canvas.draw_text(card_x + card_w - 16.0f * u - vw, ty, value, nisaba::Paint(pal.faint), 12.5f * u, "sans");
    if (divider) {
        vaxp::draw_row_divider(canvas, card_x, card_w, ry + row_h, pal, u);
    }
}

void draw_stepper(nisaba::gpu::GpuCanvas& canvas, float x, float y, float w, float h,
                  const std::string& label, const std::string& value,
                  nisaba::Rect& out_minus, nisaba::Rect& out_plus,
                  float mx, float my, const Palette& pal, float u) {
    canvas.draw_text(x, y - 5.0f * u, label, nisaba::Paint(pal.faint), 10.8f * u, "sans");
    auto box = *nisaba::Rect::from_xywh(x, y, w, h);
    canvas.fill_round_rect(box, 8.0f * u, 8.0f * u, nisaba::Paint(vaxp::recessed_fill(pal)));

    float btn_w = 24.0f * u;
    out_minus = *nisaba::Rect::from_xywh(x + 2.0f * u, y + 2.0f * u, btn_w, h - 4.0f * u);
    out_plus  = *nisaba::Rect::from_xywh(x + w - btn_w - 2.0f * u, y + 2.0f * u, btn_w, h - 4.0f * u);

    if (rect_contains(out_minus, mx, my)) {
        canvas.fill_round_rect(out_minus, 6.0f * u, 6.0f * u, nisaba::Paint(vaxp::hover_fill(pal)));
    }
    if (rect_contains(out_plus, mx, my)) {
        canvas.fill_round_rect(out_plus, 6.0f * u, 6.0f * u, nisaba::Paint(vaxp::hover_fill(pal)));
    }

    canvas.draw_text(out_minus.left() + 8.0f * u, y + h * 0.68f, "-", nisaba::Paint(pal.ink), 13.5f * u, "sans");
    canvas.draw_text(out_plus.left() + 7.0f * u, y + h * 0.68f, "+", nisaba::Paint(pal.ink), 13.5f * u, "sans");
    float vw = static_cast<float>(value.size()) * 6.5f * u;
    float vx = x + (w - vw) * 0.5f;
    canvas.draw_text(vx, y + h * 0.66f, value, nisaba::Paint(pal.ink), 12.2f * u, "sans");
}

} // namespace

SystemRegionView::SystemRegionView() {
    services::SystemPrefsService::instance().init();
    clock_24h_ = services::ConfigService::instance().get().widgets.clock_24h;
    sync_manual_fields_from_clock();
}

void SystemRegionView::sync_manual_fields_from_clock() {
    auto now = std::chrono::system_clock::now();
    std::time_t tt = std::chrono::system_clock::to_time_t(now);
    struct tm tm_buf{};
    localtime_r(&tt, &tm_buf);
    edit_year_ = tm_buf.tm_year + 1900;
    edit_month_ = tm_buf.tm_mon + 1;
    edit_day_ = tm_buf.tm_mday;
    edit_hour_ = tm_buf.tm_hour;
    edit_min_ = tm_buf.tm_min;
    manual_initialized_ = true;
}

void SystemRegionView::update(float /*dt*/) {
    clock_24h_ = services::ConfigService::instance().get().widgets.clock_24h;
}

std::string SystemRegionView::get_status_badge() const {
    auto now = std::chrono::system_clock::now();
    std::time_t tt = std::chrono::system_clock::to_time_t(now);
    struct tm tm_buf{};
    localtime_r(&tt, &tm_buf);
    char buf[16];
    if (clock_24h_) {
        std::snprintf(buf, sizeof(buf), "%02d:%02d", tm_buf.tm_hour, tm_buf.tm_min);
    } else {
        int h12 = tm_buf.tm_hour % 12;
        if (h12 == 0) h12 = 12;
        std::snprintf(buf, sizeof(buf), "%d:%02d%s", h12, tm_buf.tm_min, tm_buf.tm_hour >= 12 ? "p" : "a");
    }
    return buf;
}

std::vector<std::string> SystemRegionView::build_timezone_list(const services::SystemPrefsState& st) const {
    if (!st.timezones.empty()) {
        return st.timezones;
    }
    std::vector<std::string> fallback = {
        "Asia/Baghdad", "Asia/Riyadh", "Asia/Dubai", "Asia/Amman", "Asia/Kuwait",
        "Africa/Cairo", "Europe/London", "Europe/Berlin", "Europe/Paris",
        "Europe/Istanbul", "America/New_York", "America/Los_Angeles",
        "Asia/Tokyo", "UTC"
    };
    if (!st.timezone.empty() && std::find(fallback.begin(), fallback.end(), st.timezone) == fallback.end()) {
        fallback.insert(fallback.begin(), st.timezone);
    }
    return fallback;
}

void SystemRegionView::open_or_toggle_dropdown(DropdownId id, const services::SystemPrefsState& st, float u) {
    if (open_dropdown_ == id) {
        open_dropdown_ = DropdownId::None;
        dropdown_menu_rect_ = {};
        dropdown_item_rects_.clear();
        return;
    }
    open_dropdown_ = id;

    // Centre the menu scroll on the currently active item (matches VAXP menu.cpp centreOnOpen)
    int sel_idx = 0;
    if (id == DropdownId::TimeZone) {
        auto tzs = build_timezone_list(st);
        for (size_t i = 0; i < tzs.size(); ++i) {
            if (tzs[i] == st.timezone) { sel_idx = static_cast<int>(i); break; }
        }
    } else if (id == DropdownId::Language) {
        for (size_t i = 0; i < st.locales.size(); ++i) {
            if (st.locales[i].code == st.language) { sel_idx = static_cast<int>(i); break; }
        }
    } else if (id == DropdownId::Region) {
        for (size_t i = 0; i < st.locales.size(); ++i) {
            if (st.locales[i].code == st.region) { sel_idx = static_cast<int>(i); break; }
        }
    }

    const float item_h = 28.0f * u;
    const float view_h = 230.0f * u;
    dropdown_scroll_y_ = std::max(0.0f, (static_cast<float>(sel_idx) + 0.5f) * item_h - view_h * 0.5f);
}

void SystemRegionView::apply_dropdown_selection(DropdownId id, int index, const services::SystemPrefsState& st) {
    if (index < 0) return;
    auto& svc = services::SystemPrefsService::instance();
    if (id == DropdownId::TimeZone) {
        auto tzs = build_timezone_list(st);
        if (index < static_cast<int>(tzs.size())) {
            svc.set_timezone(tzs[index]);
        }
    } else if (id == DropdownId::Language) {
        if (index < static_cast<int>(st.locales.size())) {
            svc.set_language(st.locales[index].code);
        }
    } else if (id == DropdownId::Region) {
        if (index < static_cast<int>(st.locales.size())) {
            svc.set_region(st.locales[index].code);
        }
    }
}

void SystemRegionView::render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) {
    last_content_rect_ = content_rect;
    dropdown_item_rects_.clear();
    dropdown_menu_rect_ = {};

    const auto st = services::SystemPrefsService::instance().snapshot();
    const float u = scale.u;
    last_u_ = u;

    auto col = vaxp::compute_column(content_rect, u);
    const float cx = col.x;
    const float avail_w = col.w;
    const float start_y = content_rect.top() + 12.0f * u;
    float cy = start_y - scroll_y_;

    const float row_h = 44.0f * u; // metrics::rowHeight = 44
    const float eff_mx = (open_dropdown_ == DropdownId::None) ? mouse_x_ : -1000.0f;
    const float eff_my = (open_dropdown_ == DropdownId::None) ? mouse_y_ : -1000.0f;

    // ── 1. Date & Time Card (matches VAXP UI spec 1:1) ──
    cy += vaxp::draw_section_header(canvas, cx, cy, "Date & Time", pal, u);
    {
        const bool show_manual = !st.ntp_enabled;
        const float manual_h = show_manual ? 72.0f * u : 0.0f;
        const float card_h = row_h * 4.0f + manual_h;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);

        float ry = cy;
        rect_ntp_toggle_ = vaxp::draw_inline_toggle_row(
            canvas, cx, avail_w, ry, row_h, "Auto sync", st.ntp_enabled, pal, u, true);
        ry += row_h;

        rect_24h_toggle_ = vaxp::draw_inline_toggle_row(
            canvas, cx, avail_w, ry, row_h, "24-hour time", clock_24h_, pal, u, true);
        ry += row_h;

        rect_rtc_toggle_ = vaxp::draw_inline_toggle_row(
            canvas, cx, avail_w, ry, row_h, "Hardware clock in local time", st.local_rtc, pal, u, true);
        ry += row_h;

        rect_dd_timezone_ = vaxp::draw_inline_dropdown_row(
            canvas, cx, avail_w, ry, row_h,
            "Time zone", st.timezone.empty() ? "UTC" : st.timezone,
            open_dropdown_ == DropdownId::TimeZone, eff_mx, eff_my, pal, u, show_manual);
        ry += row_h;

        if (show_manual) {
            if (!manual_initialized_) sync_manual_fields_from_clock();
            float my = ry + 26.0f * u;
            float sl_x = cx + 16.0f * u;
            float sl_w = avail_w - 32.0f * u;
            float gap = 8.0f * u;
            float apply_w = 88.0f * u;
            float step_area = std::max(200.0f * u, sl_w - apply_w - gap * 5.0f);
            float sw = step_area / 5.0f;
            float sh = 28.0f * u;
            auto fmt2 = [](int v) { char b[8]; std::snprintf(b, sizeof(b), "%02d", v); return std::string(b); };

            float sx = sl_x;
            draw_stepper(canvas, sx, my, sw, sh, "Year", std::to_string(edit_year_), rect_year_minus_, rect_year_plus_, eff_mx, eff_my, pal, u);
            sx += sw + gap;
            draw_stepper(canvas, sx, my, sw, sh, "Month", fmt2(edit_month_), rect_month_minus_, rect_month_plus_, eff_mx, eff_my, pal, u);
            sx += sw + gap;
            draw_stepper(canvas, sx, my, sw, sh, "Day", fmt2(edit_day_), rect_day_minus_, rect_day_plus_, eff_mx, eff_my, pal, u);
            sx += sw + gap;
            draw_stepper(canvas, sx, my, sw, sh, "Hour", fmt2(edit_hour_), rect_hour_minus_, rect_hour_plus_, eff_mx, eff_my, pal, u);
            sx += sw + gap;
            draw_stepper(canvas, sx, my, sw, sh, "Min", fmt2(edit_min_), rect_min_minus_, rect_min_plus_, eff_mx, eff_my, pal, u);
            sx += sw + gap;

            rect_apply_time_ = *nisaba::Rect::from_xywh(sx, my, apply_w, sh);
            vaxp::draw_button(canvas, rect_apply_time_, "Apply",
                               rect_contains(rect_apply_time_, eff_mx, eff_my), true, pal, u);
        } else {
            rect_year_minus_ = rect_year_plus_ = {};
            rect_month_minus_ = rect_month_plus_ = {};
            rect_day_minus_ = rect_day_plus_ = {};
            rect_hour_minus_ = rect_hour_plus_ = {};
            rect_min_minus_ = rect_min_plus_ = {};
            rect_apply_time_ = {};
        }

        cy += card_h;
        if (!st.status_message.empty()) {
            canvas.draw_text(cx + 16.0f * u, cy + 16.0f * u, st.status_message,
                             nisaba::Paint(st.status_is_error ? pal.alert : pal.mint), 11.5f * u, "sans");
            cy += 22.0f * u;
        }
        cy += 24.0f * u;
    }

    // ── 2. Language & Region Card (matches VAXP UI spec) ──
    cy += vaxp::draw_section_header(canvas, cx, cy, "Language & Region", pal, u);
    {
        const float card_h = row_h * 2.0f;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);

        rect_dd_language_ = vaxp::draw_inline_dropdown_row(
            canvas, cx, avail_w, cy, row_h,
            "Preferred language", find_locale_display(st, st.language),
            open_dropdown_ == DropdownId::Language, eff_mx, eff_my, pal, u, true);

        rect_dd_region_ = vaxp::draw_inline_dropdown_row(
            canvas, cx, avail_w, cy + row_h, row_h,
            "Region", find_locale_display(st, st.region),
            open_dropdown_ == DropdownId::Region, eff_mx, eff_my, pal, u, false);

        cy += card_h;
        // Exact VAXP Footnote (languagepage.cpp line 161)
        canvas.draw_text(cx + 16.0f * u, cy + 17.0f * u,
                         "Applications that are already open may use the new region after they restart.",
                         nisaba::Paint(pal.faint), 11.4f * u, "sans");
        cy += 34.0f * u;
    }

    // ── 3. Format Preview Card (exact VAXP InfoRow list from languagepage.cpp) ──
    cy += vaxp::draw_section_header(canvas, cx, cy, "Format preview", pal, u);
    {
        auto now = std::chrono::system_clock::now();
        std::time_t tt = std::chrono::system_clock::to_time_t(now);
        struct tm tm_buf{};
        localtime_r(&tt, &tm_buf);

        char long_date[64];
        std::strftime(long_date, sizeof(long_date), "%A, %B %d, %Y", &tm_buf);

        char short_dt[64];
        if (clock_24h_) {
            std::strftime(short_dt, sizeof(short_dt), "%Y-%m-%d  %H:%M:%S", &tm_buf);
        } else {
            int h12 = tm_buf.tm_hour % 12;
            if (h12 == 0) h12 = 12;
            char dpart[32];
            std::strftime(dpart, sizeof(dpart), "%m/%d/%Y", &tm_buf);
            std::snprintf(short_dt, sizeof(short_dt), "%s  %d:%02d:%02d %s",
                          dpart, h12, tm_buf.tm_min, tm_buf.tm_sec, tm_buf.tm_hour >= 12 ? "PM" : "AM");
        }

        const char* sync_str = st.ntp_synced ? "NTP Synchronized" : (st.ntp_enabled ? "NTP Active" : "Manual Clock");
        std::string locale_str = (st.language == st.region) ? st.language : (st.language + "  •  " + st.region);

        const float card_h = row_h * 4.0f;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);

        float ry = cy;
        draw_info_row(canvas, cx, avail_w, ry, row_h, "Date", long_date, pal, u, true);          ry += row_h;
        draw_info_row(canvas, cx, avail_w, ry, row_h, "Date and time", short_dt, pal, u, true);  ry += row_h;
        draw_info_row(canvas, cx, avail_w, ry, row_h, "Clock sync", sync_str, pal, u, true);     ry += row_h;
        draw_info_row(canvas, cx, avail_w, ry, row_h, "Locale", locale_str, pal, u, false);

        cy += card_h + 24.0f * u;
    }

    const float total_h = (cy + scroll_y_) - start_y + 16.0f * u;
    max_scroll_ = std::max(0.0f, total_h - content_rect.height());
    scroll_y_ = std::clamp(scroll_y_, 0.0f, max_scroll_);
    vaxp::draw_scrollbar(canvas, content_rect, scroll_y_, max_scroll_, total_h, pal, u);

    // ── 4. Topmost Floating VAXP Dropdown Popup Menu ──────────────────
    if (open_dropdown_ != DropdownId::None) {
        nisaba::Rect anchor{};
        std::vector<std::string> items;
        int sel_idx = -1;

        if (open_dropdown_ == DropdownId::TimeZone) {
            anchor = rect_dd_timezone_;
            items = build_timezone_list(st);
            for (size_t i = 0; i < items.size(); ++i) {
                if (items[i] == st.timezone) { sel_idx = static_cast<int>(i); break; }
            }
        } else if (open_dropdown_ == DropdownId::Language) {
            anchor = rect_dd_language_;
            for (size_t i = 0; i < st.locales.size(); ++i) {
                items.push_back(st.locales[i].display_name.empty() ? st.locales[i].code : st.locales[i].display_name);
                if (st.locales[i].code == st.language) sel_idx = static_cast<int>(i);
            }
        } else if (open_dropdown_ == DropdownId::Region) {
            anchor = rect_dd_region_;
            for (size_t i = 0; i < st.locales.size(); ++i) {
                items.push_back(st.locales[i].display_name.empty() ? st.locales[i].code : st.locales[i].display_name);
                if (st.locales[i].code == st.region) sel_idx = static_cast<int>(i);
            }
        }

        dropdown_menu_rect_ = vaxp::draw_dropdown_menu(
            canvas, anchor, content_rect, items, sel_idx,
            dropdown_scroll_y_, dropdown_max_scroll_, dropdown_item_rects_,
            mouse_x_, mouse_y_, pal, u);
    }
}

bool SystemRegionView::handle_pointer_down(float x, float y) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) {
        open_dropdown_ = DropdownId::None;
        return false;
    }

    auto& svc = services::SystemPrefsService::instance();
    const auto st = svc.snapshot();

    // 1. Open dropdown menu interaction / dismiss
    if (open_dropdown_ != DropdownId::None) {
        for (const auto& [r, idx] : dropdown_item_rects_) {
            if (rect_contains(r, x, y)) {
                DropdownId active = open_dropdown_;
                open_dropdown_ = DropdownId::None;
                dropdown_menu_rect_ = {};
                dropdown_item_rects_.clear();
                apply_dropdown_selection(active, idx, st);
                return true;
            }
        }
        if (dropdown_menu_rect_.width() > 0.0f && rect_contains(dropdown_menu_rect_, x, y)) {
            return true;
        }
        if (rect_contains(rect_dd_timezone_, x, y)) { open_or_toggle_dropdown(DropdownId::TimeZone, st, last_u_); return true; }
        if (rect_contains(rect_dd_language_, x, y)) { open_or_toggle_dropdown(DropdownId::Language, st, last_u_); return true; }
        if (rect_contains(rect_dd_region_, x, y))   { open_or_toggle_dropdown(DropdownId::Region, st, last_u_);   return true; }

        open_dropdown_ = DropdownId::None;
        dropdown_menu_rect_ = {};
        dropdown_item_rects_.clear();
        return true;
    }

    // 2. Date & Time toggles
    if (rect_contains(rect_ntp_toggle_, x, y)) {
        bool next_ntp = !st.ntp_enabled;
        if (!next_ntp) sync_manual_fields_from_clock();
        svc.set_ntp(next_ntp);
        return true;
    }

    if (rect_contains(rect_24h_toggle_, x, y)) {
        clock_24h_ = !clock_24h_;
        services::ConfigService::instance().set_clock_24h(clock_24h_);
        return true;
    }

    if (rect_contains(rect_rtc_toggle_, x, y)) {
        svc.set_local_rtc(!st.local_rtc);
        return true;
    }

    // 3. VAXP RowComboBox dropdown triggers
    if (rect_contains(rect_dd_timezone_, x, y)) { open_or_toggle_dropdown(DropdownId::TimeZone, st, last_u_); return true; }
    if (rect_contains(rect_dd_language_, x, y)) { open_or_toggle_dropdown(DropdownId::Language, st, last_u_); return true; }
    if (rect_contains(rect_dd_region_, x, y))   { open_or_toggle_dropdown(DropdownId::Region, st, last_u_);   return true; }

    // 4. Manual date/time steppers (when Auto sync is OFF)
    auto clamp_day = [this]() {
        edit_day_ = std::clamp(edit_day_, 1, days_in_month(edit_year_, edit_month_));
    };
    if (rect_year_minus_.width() > 0.0f && rect_contains(rect_year_minus_, x, y)) { edit_year_ = std::max(2000, edit_year_ - 1); clamp_day(); return true; }
    if (rect_year_plus_.width() > 0.0f && rect_contains(rect_year_plus_, x, y))   { edit_year_ = std::min(2099, edit_year_ + 1); clamp_day(); return true; }
    if (rect_month_minus_.width() > 0.0f && rect_contains(rect_month_minus_, x, y)) { edit_month_ = (edit_month_ <= 1) ? 12 : (edit_month_ - 1); clamp_day(); return true; }
    if (rect_month_plus_.width() > 0.0f && rect_contains(rect_month_plus_, x, y))   { edit_month_ = (edit_month_ >= 12) ? 1 : (edit_month_ + 1); clamp_day(); return true; }
    if (rect_day_minus_.width() > 0.0f && rect_contains(rect_day_minus_, x, y)) { int md = days_in_month(edit_year_, edit_month_); edit_day_ = (edit_day_ <= 1) ? md : (edit_day_ - 1); return true; }
    if (rect_day_plus_.width() > 0.0f && rect_contains(rect_day_plus_, x, y))   { int md = days_in_month(edit_year_, edit_month_); edit_day_ = (edit_day_ >= md) ? 1 : (edit_day_ + 1); return true; }
    if (rect_hour_minus_.width() > 0.0f && rect_contains(rect_hour_minus_, x, y)) { edit_hour_ = (edit_hour_ + 23) % 24; return true; }
    if (rect_hour_plus_.width() > 0.0f && rect_contains(rect_hour_plus_, x, y))   { edit_hour_ = (edit_hour_ + 1) % 24; return true; }
    if (rect_min_minus_.width() > 0.0f && rect_contains(rect_min_minus_, x, y)) { edit_min_ = (edit_min_ + 59) % 60; return true; }
    if (rect_min_plus_.width() > 0.0f && rect_contains(rect_min_plus_, x, y))   { edit_min_ = (edit_min_ + 1) % 60; return true; }
    if (rect_apply_time_.width() > 0.0f && rect_contains(rect_apply_time_, x, y)) {
        svc.set_manual_datetime(edit_year_, edit_month_, edit_day_, edit_hour_, edit_min_);
        return true;
    }

    return false;
}

void SystemRegionView::handle_pointer_move(float x, float y) {
    mouse_x_ = x;
    mouse_y_ = y;
}

bool SystemRegionView::handle_scroll(float x, float y, float dy) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) {
        return false;
    }
    if (open_dropdown_ != DropdownId::None) {
        if (dropdown_menu_rect_.width() > 0.0f && rect_contains(dropdown_menu_rect_, x, y)) {
            if (dropdown_max_scroll_ > 0.5f) {
                float step = (std::abs(dy) > 10.0f) ? (dy * 1.8f) : (dy * 28.0f);
                dropdown_scroll_y_ = std::clamp(dropdown_scroll_y_ - step, 0.0f, dropdown_max_scroll_);
            }
            return true;
        }
        open_dropdown_ = DropdownId::None;
        dropdown_menu_rect_ = {};
        dropdown_item_rects_.clear();
    }
    if (max_scroll_ <= 0.0f) return false;
    float step = (std::abs(dy) > 10.0f) ? (dy * 2.5f) : (dy * 36.0f);
    scroll_y_ = std::clamp(scroll_y_ - step, 0.0f, max_scroll_);
    return true;
}

} // namespace settings
