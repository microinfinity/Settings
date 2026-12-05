#include "settings/views/compositor_collections_views.hpp"
#include "settings/vaxp_ui.hpp"
#include "nisaba/canvas/paint.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>

namespace settings {

namespace {

std::string trim_str(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return std::string(s);
}

std::string to_lower_str(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) out.push_back(static_cast<char>(std::tolower(c)));
    return out;
}

bool is_bs_key(int k) noexcept  { return k == 8 || k == 14 || k == 127 || k == 259 || k == 65288; }
bool is_ret_key(int k) noexcept { return k == 13 || k == 28 || k == 257 || k == 65293; }
bool is_esc_key(int k) noexcept { return k == 27 || k == 1 || k == 65307; }

std::string strip_prefix_eq(std::string_view raw) {
    auto eq = raw.find('=');
    if (eq != std::string_view::npos && eq < 18) {
        std::string head = to_lower_str(trim_str(raw.substr(0, eq)));
        if (head == "bind" || head == "bindr" || head == "mousebind" || head == "axisbind" ||
            head == "gesturebind" || head == "windowrule" || head == "tagrule" ||
            head == "layerrule" || head == "env" || head == "exec" || head == "exec-once") {
            return trim_str(raw.substr(eq + 1));
        }
    }
    return trim_str(raw);
}

std::vector<std::string> split_csv_n(const std::string& s, size_t max_parts) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= s.size()) {
        if (out.size() + 1 >= max_parts) {
            out.push_back(trim_str(std::string_view(s).substr(start)));
            break;
        }
        size_t comma = s.find(',', start);
        if (comma == std::string::npos) {
            out.push_back(trim_str(std::string_view(s).substr(start)));
            break;
        }
        out.push_back(trim_str(std::string_view(s).substr(start, comma - start)));
        start = comma + 1;
    }
    return out;
}

// Draws crisp VAXP keycap badge(s) right-aligned ending at `right_x`
void draw_keycap_combo(nisaba::gpu::GpuCanvas& canvas, float right_x, float cy,
                       const std::string& combo, const Palette& pal, float u) {
    std::vector<std::string> caps;
    std::string cur;
    for (char c : combo) {
        if (c == '+' || c == ' ') {
            if (!cur.empty()) { caps.push_back(cur); cur.clear(); }
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty()) caps.push_back(cur);
    if (caps.empty()) return;

    const bool dark = vaxp::is_dark(pal);
    nisaba::Color bg = dark ? nisaba::Color::from_rgba8(255, 255, 255, 18)
                            : nisaba::Color::from_rgba8(0, 0, 0, 12);
    nisaba::Color rim = dark ? nisaba::Color::from_rgba8(255, 255, 255, 28)
                             : nisaba::Color::from_rgba8(0, 0, 0, 18);

    const float h = 22.0f * u;
    float x = right_x;
    for (int i = static_cast<int>(caps.size()) - 1; i >= 0; --i) {
        const std::string& label = caps[static_cast<size_t>(i)];
        float tw = static_cast<float>(label.size()) * 6.4f * u;
        float w = std::max(24.0f * u, tw + 14.0f * u);
        x -= w;
        auto r = *nisaba::Rect::from_xywh(x, cy - h * 0.5f, w, h);
        canvas.fill_round_rect(r, 6.0f * u, 6.0f * u, nisaba::Paint(bg));
        canvas.stroke_round_rect(r, 6.0f * u, 6.0f * u, nisaba::Paint(rim), nisaba::Stroke{0.75f});
        canvas.draw_text(x + (w - tw) * 0.5f, cy + 4.0f * u, label,
                         nisaba::Paint(pal.ink), 11.2f * u, "sans");
        x -= 5.0f * u;
    }
}

void draw_delete_x_btn(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& r,
                       bool hovered, const Palette& pal, float u) {
    const float cx = r.left() + r.width() * 0.5f;
    const float cy = r.top() + r.height() * 0.5f;
    const float rad = r.width() * 0.5f;
    if (hovered) {
        auto ac = pal.alert.to_color_u8();
        canvas.fill_circle(cx, cy, rad, nisaba::Paint(nisaba::Color::from_rgba8(ac.r, ac.g, ac.b, 36)));
    }
    nisaba::Color xc = hovered ? pal.alert : pal.faint;
    float d = 4.2f * u;
    nisaba::Stroke st{1.45f * u};
    st.line_cap = nisaba::LineCap::Round;
    canvas.stroke_line(cx - d, cy - d, cx + d, cy + d, nisaba::Paint(xc), st);
    canvas.stroke_line(cx + d, cy - d, cx - d, cy + d, nisaba::Paint(xc), st);
}

float draw_vaxp_modal_shell(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect,
                                float dw, float dh, const std::string& title,
                                const Palette& pal, float u, nisaba::Rect& out_card) {
    const bool dark = vaxp::is_dark(pal);
    canvas.fill_rect(content_rect, nisaba::Paint(nisaba::Color::from_rgba8(0, 0, 0, dark ? 128 : 72)));
    float dx = content_rect.left() + (content_rect.width() - dw) * 0.5f;
    float dy = content_rect.top() + (content_rect.height() - dh) * 0.5f;
    out_card = *nisaba::Rect::from_xywh(dx, dy, dw, dh);
    float rad = 14.0f * u;
    nisaba::effects::DropShadow sh(0.0f, 10.0f * u, 28.0f * u,
                                   nisaba::Color::from_rgba8(0, 0, 0, dark ? 140 : 65));
    canvas.draw_round_rect_shadow(out_card, rad, rad, sh);
    nisaba::Color surf = dark ? nisaba::Color::from_rgba8(34, 34, 36, 255)
                              : nisaba::Color::from_rgba8(245, 246, 250, 255);
    canvas.fill_round_rect(out_card, rad, rad, nisaba::Paint(surf));
    canvas.stroke_round_rect(out_card, rad, rad,
                             nisaba::Paint(nisaba::Color::from_rgba8(dark ? 255 : 0, dark ? 255 : 0, dark ? 255 : 0, 28)),
                             nisaba::Stroke{1.0f});
    float tw = static_cast<float>(title.size()) * 7.2f * u;
    canvas.draw_text(dx + (dw - tw) * 0.5f, dy + 28.0f * u, title, nisaba::Paint(pal.ink), 14.2f * u, "sans");
    return dy + 44.0f * u;
}

} // namespace

// =============================================================================
// 1. ShortcutsView (`bind`, `mousebind`, `axisbind`, `gesturebind`)
// =============================================================================

ShortcutsView::ShortcutsView() {
    reload_collection();
}

const char* ShortcutsView::current_collection_name() const noexcept {
    switch (active_tab_) {
        case 0: return "bind";
        case 1: return "mousebind";
        case 2: return "axisbind";
        case 3: return "gesturebind";
        default: return "bind";
    }
}

void ShortcutsView::reload_collection() {
    items_ = services::AsgardConfigService::instance().list_collection(current_collection_name());
}

void ShortcutsView::update(float dt) {
    caret_phase_ += dt;
    if (caret_phase_ > 1.0f) caret_phase_ -= 1.0f;
    refresh_timer_ += dt;
    if (refresh_timer_ >= 4.0f && !modal_open_) {
        refresh_timer_ = 0.0f;
        reload_collection();
    }
}

std::string ShortcutsView::get_status_badge() const {
    return std::to_string(items_.size()) + " active";
}

std::string* ShortcutsView::active_field_ptr() {
    if (!modal_open_) return search_focused_ ? &search_query_ : nullptr;
    if (focused_field_ == 1) return &form_key_;
    if (focused_field_ == 2) return &form_action_;
    if (focused_field_ == 3) return &form_arg_;
    return nullptr;
}

void ShortcutsView::submit_add() {
    std::string k = trim_str(form_key_);
    std::string act = trim_str(form_action_);
    std::string arg = trim_str(form_arg_);

    if (k.empty() || act.empty()) {
        modal_error_ = (active_tab_ == 3)
            ? "Direction (left/right/up/down) and action are required."
            : "Key/trigger and action are required.";
        return;
    }

    std::string mods;
    auto push_mod = [&](bool on, const char* name) {
        if (!on) return;
        if (!mods.empty()) mods += "+";
        mods += name;
    };
    push_mod(mod_super_, "Super");
    push_mod(mod_ctrl_, "Ctrl");
    push_mod(mod_alt_, "Alt");
    push_mod(mod_shift_, "Shift");
    if (mods.empty()) mods = "NONE";

    std::string payload;
    std::string col = current_collection_name();
    if (active_tab_ == 0) {
        if (bind_on_release_) col = "bindr";
        payload = mods + ", " + k + ", " + act;
        if (!arg.empty()) payload += ", " + arg;
    } else if (active_tab_ == 1 || active_tab_ == 2) {
        payload = mods + ", " + k + ", " + act;
        if (!arg.empty()) payload += ", " + arg;
    } else {
        // gesturebind: "<fingers>, <direction>, <action>[, <arg>]"
        payload = "3, " + k + ", " + act;
        if (!arg.empty()) payload += ", " + arg;
    }

    if (services::AsgardConfigService::instance().add_collection_item(col, payload)) {
        modal_open_ = false;
        modal_error_.clear();
        reload_collection();
    } else {
        modal_error_ = "Compositor rejected binding syntax.";
    }
}

void ShortcutsView::render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) {
    last_content_rect_ = content_rect;
    delete_hits_.clear();
    rects_tabs_.clear();
    rect_search_clear_ = {};

    const float u = scale.u;
    auto col = vaxp::compute_column(content_rect, u);
    const float cx = col.x;
    const float avail_w = col.w;
    const float start_y = content_rect.top() + 12.0f * u;
    float cy = start_y - scroll_y_;

    const float eff_mx = modal_open_ ? -1000.0f : mouse_x_;
    const float eff_my = modal_open_ ? -1000.0f : mouse_y_;

    // 1. VAXP Segmented Control: Keyboard | Mouse | Wheel | Gestures
    auto seg_r = *nisaba::Rect::from_xywh(cx, cy, avail_w, 34.0f * u);
    rects_tabs_ = vaxp::draw_segmented_control(
        canvas, seg_r, {"Keyboard", "Mouse", "Wheel", "Gestures"}, active_tab_,
        eff_mx, eff_my, pal, u, "seg:shortcuts:tab");
    cy += 34.0f * u + 12.0f * u;

    // 2. Live Filter Bar (especially useful for 82+ keyboard shortcuts)
    if (active_tab_ == 0) {
        rect_search_ = *nisaba::Rect::from_xywh(cx, cy, avail_w, 32.0f * u);
        vaxp::draw_text_field(canvas, rect_search_, search_query_, "Filter shortcuts (key or action)…",
                               search_focused_ && !modal_open_, true, caret_phase_, pal, u);
        if (!search_query_.empty()) {
            rect_search_clear_ = *nisaba::Rect::from_xywh(rect_search_.right() - 26.0f * u,
                                                           rect_search_.top() + 6.0f * u, 20.0f * u, 20.0f * u);
            draw_delete_x_btn(canvas, rect_search_clear_, rect_contains(rect_search_clear_, eff_mx, eff_my), pal, u);
        }
        cy += 32.0f * u + 12.0f * u;
    } else {
        rect_search_ = {};
    }

    // Filter indices
    std::string q = to_lower_str(trim_str(search_query_));
    std::vector<int> visible;
    for (size_t i = 0; i < items_.size(); ++i) {
        if (active_tab_ == 0 && !q.empty()) {
            if (to_lower_str(items_[i]).find(q) == std::string::npos) continue;
        }
        visible.push_back(static_cast<int>(i));
    }

    // 3. Shortcuts Card
    const float row_h = 46.0f * u;
    if (visible.empty()) {
        auto empty_r = *nisaba::Rect::from_xywh(cx, cy, avail_w, 54.0f * u);
        vaxp::draw_group_box(canvas, empty_r, pal, u);
        canvas.draw_text(cx + 16.0f * u, cy + 32.0f * u,
                         items_.empty() ? "No shortcuts configured in this category." : "No matching shortcuts.",
                         nisaba::Paint(pal.faint), 12.6f * u, "sans");
        cy += 54.0f * u + 14.0f * u;
    } else {
        const float card_h = static_cast<float>(visible.size()) * row_h;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);

        for (size_t vi = 0; vi < visible.size(); ++vi) {
            int orig_idx = visible[vi];
            float ry = cy + static_cast<float>(vi) * row_h;
            if (ry + row_h < content_rect.top() - 40.0f || ry > content_rect.bottom() + 40.0f) {
                continue;
            }
            auto row_r = *nisaba::Rect::from_xywh(cx, ry, avail_w, row_h);
            if (rect_contains(row_r, eff_mx, eff_my)) {
                auto hr = *nisaba::Rect::from_xywh(cx + 4.0f * u, ry + 3.0f * u, avail_w - 8.0f * u, row_h - 6.0f * u);
                canvas.fill_round_rect(hr, 8.0f * u, 8.0f * u, nisaba::Paint(vaxp::hover_fill(pal)));
            }

            std::string body = strip_prefix_eq(items_[static_cast<size_t>(orig_idx)]);
            auto parts = split_csv_n(body, 4);

            std::string combo;
            std::string action_txt;
            if (active_tab_ == 3) {
                // gesturebind: fingers, dir, action[, arg]
                combo = (parts.size() >= 2) ? (parts[0] + "F+" + parts[1]) : body;
                action_txt = (parts.size() >= 3) ? parts[2] : "";
                if (parts.size() >= 4 && !parts[3].empty()) action_txt += "  " + parts[3];
            } else {
                // bind / mousebind / axisbind: mods, key, action[, arg]
                if (parts.size() >= 2) {
                    bool no_mod = (to_lower_str(parts[0]) == "none" || parts[0].empty());
                    combo = no_mod ? parts[1] : (parts[0] + "+" + parts[1]);
                } else {
                    combo = body;
                }
                action_txt = (parts.size() >= 3) ? parts[2] : "";
                if (parts.size() >= 4 && !parts[3].empty()) action_txt += "  " + parts[3];
            }

            if (action_txt.size() > 38) action_txt = action_txt.substr(0, 36) + "…";
            canvas.draw_text(cx + 16.0f * u, ry + row_h * 0.5f + 4.5f * u, action_txt,
                             nisaba::Paint(pal.ink), 12.8f * u, "sans");

            auto del_r = *nisaba::Rect::from_xywh(cx + avail_w - 34.0f * u, ry + (row_h - 22.0f * u) * 0.5f, 22.0f * u, 22.0f * u);
            delete_hits_.emplace_back(del_r, orig_idx);
            draw_delete_x_btn(canvas, del_r, rect_contains(del_r, eff_mx, eff_my), pal, u);

            draw_keycap_combo(canvas, del_r.left() - 10.0f * u, ry + row_h * 0.5f, combo, pal, u);

            if (vi + 1 < visible.size()) {
                vaxp::draw_row_divider(canvas, cx, avail_w, ry + row_h, pal, u);
            }
        }
        cy += card_h + 16.0f * u;
    }

    // 4. Full-Width "Add shortcut" Button
    rect_add_btn_ = *nisaba::Rect::from_xywh(cx, cy, avail_w, 36.0f * u);
    vaxp::draw_button(canvas, rect_add_btn_, "Add shortcut",
                       rect_contains(rect_add_btn_, eff_mx, eff_my), false, pal, u);
    cy += 36.0f * u + 24.0f * u;

    const float total_h = (cy + scroll_y_) - start_y + 16.0f * u;
    max_scroll_ = std::max(0.0f, total_h - content_rect.height());
    scroll_y_ = std::clamp(scroll_y_, 0.0f, max_scroll_);
    vaxp::draw_scrollbar(canvas, content_rect, scroll_y_, max_scroll_, total_h, pal, u);

    // 5. VAXP Modal Sheet to Add Shortcut
    if (!modal_open_) return;

    const float dw = std::min(430.0f * u, content_rect.width() - 48.0f * u);
    const float pad = 18.0f * u;
    const float inner_w = dw - pad * 2.0f;
    const float rh = 44.0f * u;
    const int n_rows = (active_tab_ == 0) ? 5 : (active_tab_ == 3 ? 3 : 4);
    const float dh = 44.0f * u + rh * static_cast<float>(n_rows) + 70.0f * u +
                     (modal_error_.empty() ? 0.0f : 22.0f * u);

    float my = draw_vaxp_modal_shell(canvas, content_rect, dw, dh, "Add shortcut", pal, u, rect_modal_card_);
    float ix = rect_modal_card_.left() + pad;
    const float fw = 204.0f * u, fh = 30.0f * u;
    const float fx = ix + inner_w - 14.0f * u - fw;

    vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(ix, my, inner_w, rh * static_cast<float>(n_rows)), pal, u);
    float ry = my;

    rect_mods_ = {};
    rect_release_tog_ = {};

    if (active_tab_ != 3) {
        canvas.draw_text(ix + 14.0f * u, ry + rh * 0.5f + 4.5f * u, "Modifiers", nisaba::Paint(pal.ink), 13.0f * u, "sans");
        const char* mlabels[4] = {"Super", "Shift", "Ctrl", "Alt"};
        bool mvals[4] = {mod_super_, mod_shift_, mod_ctrl_, mod_alt_};
        float mw = (fw - 12.0f * u) * 0.25f;
        for (int i = 0; i < 4; ++i) {
            rect_mods_[i] = *nisaba::Rect::from_xywh(fx + i * (mw + 4.0f * u), ry + (rh - 26.0f * u) * 0.5f, mw, 26.0f * u);
            vaxp::draw_button(canvas, rect_mods_[i], mlabels[i],
                               rect_contains(rect_mods_[i], mouse_x_, mouse_y_), mvals[i], pal, u);
        }
        vaxp::draw_row_divider(canvas, ix, inner_w, ry + rh, pal, u);
        ry += rh;
    }

    const char* klabel = (active_tab_ == 0) ? "Key" : (active_tab_ == 1 ? "Button" : (active_tab_ == 2 ? "Wheel dir" : "Direction"));
    const char* kph    = (active_tab_ == 0) ? "Return, D, F1…" : (active_tab_ == 1 ? "btn_left" : (active_tab_ == 2 ? "Up / Down" : "left / right"));
    canvas.draw_text(ix + 14.0f * u, ry + rh * 0.5f + 4.5f * u, klabel, nisaba::Paint(pal.ink), 13.0f * u, "sans");
    rect_f_key_ = *nisaba::Rect::from_xywh(fx, ry + (rh - fh) * 0.5f, fw, fh);
    vaxp::draw_text_field(canvas, rect_f_key_, form_key_, kph, focused_field_ == 1, true, caret_phase_, pal, u);
    vaxp::draw_row_divider(canvas, ix, inner_w, ry + rh, pal, u);
    ry += rh;

    canvas.draw_text(ix + 14.0f * u, ry + rh * 0.5f + 4.5f * u, "Action", nisaba::Paint(pal.ink), 13.0f * u, "sans");
    rect_f_action_ = *nisaba::Rect::from_xywh(fx, ry + (rh - fh) * 0.5f, fw, fh);
    vaxp::draw_text_field(canvas, rect_f_action_, form_action_, "spawn, toggle_blur…", focused_field_ == 2, true, caret_phase_, pal, u);
    vaxp::draw_row_divider(canvas, ix, inner_w, ry + rh, pal, u);
    ry += rh;

    canvas.draw_text(ix + 14.0f * u, ry + rh * 0.5f + 4.5f * u, "Argument", nisaba::Paint(pal.ink), 13.0f * u, "sans");
    rect_f_arg_ = *nisaba::Rect::from_xywh(fx, ry + (rh - fh) * 0.5f, fw, fh);
    vaxp::draw_text_field(canvas, rect_f_arg_, form_arg_, "Optional command/arg", focused_field_ == 3, true, caret_phase_, pal, u);

    if (active_tab_ == 0) {
        vaxp::draw_row_divider(canvas, ix, inner_w, ry + rh, pal, u);
        ry += rh;
        rect_release_tog_ = vaxp::draw_inline_toggle_row(
            canvas, ix, inner_w, ry, rh, "Trigger on Key Release",
            bind_on_release_, pal, u, false);
    }

    float by = my + rh * static_cast<float>(n_rows) + 16.0f * u;
    if (!modal_error_.empty()) {
        canvas.draw_text(ix + 4.0f * u, by + 6.0f * u, modal_error_, nisaba::Paint(pal.alert), 11.4f * u, "sans");
        by += 22.0f * u;
    }
    float bw = (inner_w - 10.0f * u) * 0.5f, bh = 34.0f * u;
    rect_modal_cancel_ = *nisaba::Rect::from_xywh(ix, by, bw, bh);
    vaxp::draw_button(canvas, rect_modal_cancel_, "Cancel", rect_contains(rect_modal_cancel_, mouse_x_, mouse_y_), false, pal, u);
    rect_modal_save_ = *nisaba::Rect::from_xywh(ix + bw + 10.0f * u, by, bw, bh);
    vaxp::draw_button(canvas, rect_modal_save_, "Add", rect_contains(rect_modal_save_, mouse_x_, mouse_y_), true, pal, u);
}

bool ShortcutsView::handle_pointer_down(float x, float y) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) {
        search_focused_ = false;
        focused_field_ = 0;
        return false;
    }

    if (modal_open_) {
        if (rect_contains(rect_modal_cancel_, x, y) || !rect_contains(rect_modal_card_, x, y)) {
            modal_open_ = false;
            focused_field_ = 0;
            modal_error_.clear();
            return true;
        }
        if (rect_contains(rect_modal_save_, x, y)) { submit_add(); return true; }
        bool* mptrs[4] = {&mod_super_, &mod_shift_, &mod_ctrl_, &mod_alt_};
        for (int i = 0; i < 4; ++i) {
            if (rect_mods_[i].width() > 0.0f && rect_contains(rect_mods_[i], x, y)) {
                *mptrs[i] = !*mptrs[i];
                return true;
            }
        }
        if (rect_release_tog_.width() > 0.0f && rect_contains(rect_release_tog_, x, y)) {
            bind_on_release_ = !bind_on_release_;
            return true;
        }
        if (rect_contains(rect_f_key_, x, y))    { focused_field_ = 1; caret_phase_ = 0.0f; return true; }
        if (rect_contains(rect_f_action_, x, y)) { focused_field_ = 2; caret_phase_ = 0.0f; return true; }
        if (rect_contains(rect_f_arg_, x, y))    { focused_field_ = 3; caret_phase_ = 0.0f; return true; }
        return true;
    }

    if (rect_search_clear_.width() > 0.0f && rect_contains(rect_search_clear_, x, y)) {
        search_query_.clear();
        scroll_y_ = 0.0f;
        return true;
    }
    if (rect_search_.width() > 0.0f && rect_contains(rect_search_, x, y)) {
        search_focused_ = true;
        caret_phase_ = 0.0f;
        return true;
    }
    search_focused_ = false;

    for (size_t i = 0; i < rects_tabs_.size(); ++i) {
        if (rect_contains(rects_tabs_[i], x, y)) {
            if (active_tab_ != static_cast<int>(i)) {
                active_tab_ = static_cast<int>(i);
                scroll_y_ = 0.0f;
                reload_collection();
            }
            return true;
        }
    }

    for (const auto& [r, idx] : delete_hits_) {
        if (rect_contains(r, x, y)) {
            if (services::AsgardConfigService::instance().remove_collection_item(current_collection_name(), idx)) {
                reload_collection();
            }
            return true;
        }
    }

    if (rect_contains(rect_add_btn_, x, y)) {
        form_key_.clear();
        form_action_ = (active_tab_ == 0) ? "spawn" : (active_tab_ == 1 ? "moveresize" : "next_workspace");
        form_arg_.clear();
        modal_error_.clear();
        bind_on_release_ = false;
        modal_open_ = true;
        focused_field_ = 1;
        caret_phase_ = 0.0f;
        return true;
    }
    return false;
}

bool ShortcutsView::handle_text_input(std::string_view text) {
    std::string* dst = active_field_ptr();
    if (!dst) return false;
    for (char c : text) {
        if (dst->size() >= 256) break;
        if (static_cast<unsigned char>(c) >= 32 && c != 127) dst->push_back(c);
    }
    caret_phase_ = 0.0f;
    modal_error_.clear();
    return true;
}

bool ShortcutsView::handle_key_down(int key, int /*mods*/) {
    if (modal_open_) {
        if (is_esc_key(key)) { modal_open_ = false; focused_field_ = 0; modal_error_.clear(); return true; }
        if (is_ret_key(key)) { submit_add(); return true; }
        if (auto* dst = active_field_ptr(); dst && is_bs_key(key)) {
            if (!dst->empty()) dst->pop_back();
            caret_phase_ = 0.0f;
            return true;
        }
        return false;
    }
    if (search_focused_) {
        if (is_esc_key(key)) { search_focused_ = false; search_query_.clear(); return true; }
        if (is_bs_key(key)) { if (!search_query_.empty()) search_query_.pop_back(); return true; }
        return true;
    }
    return false;
}

bool ShortcutsView::handle_scroll(float x, float y, float dy) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) return false;
    if (modal_open_ || max_scroll_ <= 0.0f) return modal_open_;
    float step = (std::abs(dy) > 10.0f) ? (dy * 2.5f) : (dy * 36.0f);
    scroll_y_ = std::clamp(scroll_y_ - step, 0.0f, max_scroll_);
    return true;
}

// =============================================================================
// 2. WindowRulesView (`windowrule`, `tagrule`, `layerrule`)
// =============================================================================

WindowRulesView::WindowRulesView() {
    reload_collection();
}

const char* WindowRulesView::current_collection_name() const noexcept {
    switch (active_tab_) {
        case 0: return "windowrule";
        case 1: return "tagrule";
        case 2: return "layerrule";
        default: return "windowrule";
    }
}

void WindowRulesView::reload_collection() {
    items_ = services::AsgardConfigService::instance().list_collection(current_collection_name());
}

void WindowRulesView::update(float dt) {
    caret_phase_ += dt;
    if (caret_phase_ > 1.0f) caret_phase_ -= 1.0f;
    refresh_timer_ += dt;
    if (refresh_timer_ >= 4.0f && !modal_open_) {
        refresh_timer_ = 0.0f;
        reload_collection();
    }
}

std::string WindowRulesView::get_status_badge() const {
    return std::to_string(items_.size()) + " rules";
}

std::string* WindowRulesView::active_field_ptr() {
    if (!modal_open_) return nullptr;
    if (focused_field_ == 1) return &form_target_;
    if (focused_field_ == 2) return &form_extra_;
    return nullptr;
}

void WindowRulesView::submit_add() {
    std::string tgt = trim_str(form_target_);
    std::string ext = trim_str(form_extra_);
    if (tgt.empty()) {
        modal_error_ = (active_tab_ == 1) ? "Workspace ID (1..9) is required." : "Target name / App ID is required.";
        return;
    }

    std::string rule;
    if (active_tab_ == 0) {
        rule = (tgt.find(':') != std::string::npos) ? tgt : ("appid:" + tgt);
        if (flag_floating_) rule += ", isfloating:1";
        if (flag_noblur_)   rule += ", noblur:1";
        if (flag_noshadow_) rule += ", noshadow:1";
        if (!ext.empty())   rule += ", " + ext;
    } else if (active_tab_ == 1) {
        static const char* kLayouts[4] = {"tile", "dwindle", "scroller", "floating"};
        rule = (tgt.find(':') != std::string::npos) ? tgt : ("id:" + tgt);
        rule += ", layout_name:" + std::string(kLayouts[std::clamp(tag_layout_idx_, 0, 3)]);
        if (!ext.empty()) rule += ", " + ext;
    } else {
        rule = (tgt.find(':') != std::string::npos) ? tgt : ("layer_name:" + tgt);
        if (flag_noblur_)   rule += ", noblur:1";
        if (flag_noshadow_) rule += ", noshadow:1";
        if (!ext.empty())   rule += ", " + ext;
    }

    if (services::AsgardConfigService::instance().add_collection_item(current_collection_name(), rule)) {
        modal_open_ = false;
        modal_error_.clear();
        reload_collection();
    } else {
        modal_error_ = "Compositor rejected rule syntax.";
    }
}

void WindowRulesView::render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) {
    last_content_rect_ = content_rect;
    delete_hits_.clear();
    rects_tabs_.clear();
    rects_tag_layout_.clear();

    const float u = scale.u;
    auto col = vaxp::compute_column(content_rect, u);
    const float cx = col.x;
    const float avail_w = col.w;
    const float start_y = content_rect.top() + 12.0f * u;
    float cy = start_y - scroll_y_;

    const float eff_mx = modal_open_ ? -1000.0f : mouse_x_;
    const float eff_my = modal_open_ ? -1000.0f : mouse_y_;

    auto seg_r = *nisaba::Rect::from_xywh(cx, cy, avail_w, 34.0f * u);
    rects_tabs_ = vaxp::draw_segmented_control(
        canvas, seg_r, {"Window Rules", "Tag Rules", "Layer Rules"}, active_tab_,
        eff_mx, eff_my, pal, u, "seg:rules:tab");
    cy += 34.0f * u + 14.0f * u;

    const float row_h = 46.0f * u;
    if (items_.empty()) {
        auto empty_r = *nisaba::Rect::from_xywh(cx, cy, avail_w, 54.0f * u);
        vaxp::draw_group_box(canvas, empty_r, pal, u);
        canvas.draw_text(cx + 16.0f * u, cy + 32.0f * u,
                         "No rules defined yet. Click \"Add rule\" to create one.",
                         nisaba::Paint(pal.faint), 12.6f * u, "sans");
        cy += 54.0f * u + 16.0f * u;
    } else {
        const float card_h = static_cast<float>(items_.size()) * row_h;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);
        for (size_t i = 0; i < items_.size(); ++i) {
            float ry = cy + static_cast<float>(i) * row_h;
            auto row_r = *nisaba::Rect::from_xywh(cx, ry, avail_w, row_h);
            if (rect_contains(row_r, eff_mx, eff_my)) {
                auto hr = *nisaba::Rect::from_xywh(cx + 4.0f * u, ry + 3.0f * u, avail_w - 8.0f * u, row_h - 6.0f * u);
                canvas.fill_round_rect(hr, 8.0f * u, 8.0f * u, nisaba::Paint(vaxp::hover_fill(pal)));
            }

            std::string body = strip_prefix_eq(items_[i]);
            if (body.size() > 64) body = body.substr(0, 62) + "…";
            canvas.draw_text(cx + 16.0f * u, ry + row_h * 0.5f + 4.5f * u, body,
                             nisaba::Paint(pal.ink), 12.6f * u, "sans");

            auto del_r = *nisaba::Rect::from_xywh(cx + avail_w - 34.0f * u, ry + (row_h - 22.0f * u) * 0.5f, 22.0f * u, 22.0f * u);
            delete_hits_.emplace_back(del_r, static_cast<int>(i));
            draw_delete_x_btn(canvas, del_r, rect_contains(del_r, eff_mx, eff_my), pal, u);

            if (i + 1 < items_.size()) vaxp::draw_row_divider(canvas, cx, avail_w, ry + row_h, pal, u);
        }
        cy += card_h + 16.0f * u;
    }

    rect_add_btn_ = *nisaba::Rect::from_xywh(cx, cy, avail_w, 36.0f * u);
    vaxp::draw_button(canvas, rect_add_btn_, "Add rule",
                       rect_contains(rect_add_btn_, eff_mx, eff_my), false, pal, u);
    cy += 36.0f * u + 24.0f * u;

    const float total_h = (cy + scroll_y_) - start_y + 16.0f * u;
    max_scroll_ = std::max(0.0f, total_h - content_rect.height());
    scroll_y_ = std::clamp(scroll_y_, 0.0f, max_scroll_);
    vaxp::draw_scrollbar(canvas, content_rect, scroll_y_, max_scroll_, total_h, pal, u);

    if (!modal_open_) return;

    const float dw = std::min(430.0f * u, content_rect.width() - 48.0f * u);
    const float pad = 18.0f * u;
    const float inner_w = dw - pad * 2.0f;
    const float rh = 44.0f * u;
    const int n_rows = (active_tab_ == 0) ? 5 : (active_tab_ == 1 ? 3 : 4);
    const float dh = 44.0f * u + rh * static_cast<float>(n_rows) + 70.0f * u +
                     (modal_error_.empty() ? 0.0f : 22.0f * u);

    const char* mtitle = (active_tab_ == 0) ? "Add window rule" : (active_tab_ == 1 ? "Add tag rule" : "Add layer rule");
    float my = draw_vaxp_modal_shell(canvas, content_rect, dw, dh, mtitle, pal, u, rect_modal_card_);
    float ix = rect_modal_card_.left() + pad;
    const float fw = 204.0f * u, fh = 30.0f * u;
    const float fx = ix + inner_w - 14.0f * u - fw;

    vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(ix, my, inner_w, rh * static_cast<float>(n_rows)), pal, u);
    float ry = my;

    rect_flag_float_ = rect_flag_noblur_ = rect_flag_noshadow_ = {};

    const char* tlbl = (active_tab_ == 0) ? "App ID" : (active_tab_ == 1 ? "Tag ID" : "Layer name");
    const char* tph  = (active_tab_ == 0) ? "vater, firefox…" : (active_tab_ == 1 ? "1..9" : "waybar, dock…");
    canvas.draw_text(ix + 14.0f * u, ry + rh * 0.5f + 4.5f * u, tlbl, nisaba::Paint(pal.ink), 13.0f * u, "sans");
    rect_f_target_ = *nisaba::Rect::from_xywh(fx, ry + (rh - fh) * 0.5f, fw, fh);
    vaxp::draw_text_field(canvas, rect_f_target_, form_target_, tph, focused_field_ == 1, true, caret_phase_, pal, u);
    vaxp::draw_row_divider(canvas, ix, inner_w, ry + rh, pal, u);
    ry += rh;

    if (active_tab_ == 0) {
        rect_flag_float_ = vaxp::draw_inline_toggle_row(canvas, ix, inner_w, ry, rh, "Floating Window", flag_floating_, pal, u, true);
        ry += rh;
        rect_flag_noblur_ = vaxp::draw_inline_toggle_row(canvas, ix, inner_w, ry, rh, "Disable Blur", flag_noblur_, pal, u, true);
        ry += rh;
        rect_flag_noshadow_ = vaxp::draw_inline_toggle_row(canvas, ix, inner_w, ry, rh, "Disable Shadow", flag_noshadow_, pal, u, true);
        ry += rh;
    } else if (active_tab_ == 1) {
        canvas.draw_text(ix + 14.0f * u, ry + rh * 0.5f + 4.5f * u, "Layout", nisaba::Paint(pal.ink), 13.0f * u, "sans");
        auto lr = *nisaba::Rect::from_xywh(fx, ry + (rh - fh) * 0.5f, fw, fh);
        rects_tag_layout_ = vaxp::draw_segmented_control(
            canvas, lr, {"Tile", "Dwindle", "Scroll", "Float"}, tag_layout_idx_,
            mouse_x_, mouse_y_, pal, u, "seg:rule:taglayout");
        vaxp::draw_row_divider(canvas, ix, inner_w, ry + rh, pal, u);
        ry += rh;
    } else {
        rect_flag_noblur_ = vaxp::draw_inline_toggle_row(canvas, ix, inner_w, ry, rh, "Disable Blur", flag_noblur_, pal, u, true);
        ry += rh;
        rect_flag_noshadow_ = vaxp::draw_inline_toggle_row(canvas, ix, inner_w, ry, rh, "Disable Shadow", flag_noshadow_, pal, u, true);
        ry += rh;
    }

    canvas.draw_text(ix + 14.0f * u, ry + rh * 0.5f + 4.5f * u, "Extra options", nisaba::Paint(pal.ink), 13.0f * u, "sans");
    rect_f_extra_ = *nisaba::Rect::from_xywh(fx, ry + (rh - fh) * 0.5f, fw, fh);
    vaxp::draw_text_field(canvas, rect_f_extra_, form_extra_, "Optional key:val", focused_field_ == 2, true, caret_phase_, pal, u);

    float by = my + rh * static_cast<float>(n_rows) + 16.0f * u;
    if (!modal_error_.empty()) {
        canvas.draw_text(ix + 4.0f * u, by + 6.0f * u, modal_error_, nisaba::Paint(pal.alert), 11.4f * u, "sans");
        by += 22.0f * u;
    }
    float bw = (inner_w - 10.0f * u) * 0.5f, bh = 34.0f * u;
    rect_modal_cancel_ = *nisaba::Rect::from_xywh(ix, by, bw, bh);
    vaxp::draw_button(canvas, rect_modal_cancel_, "Cancel", rect_contains(rect_modal_cancel_, mouse_x_, mouse_y_), false, pal, u);
    rect_modal_save_ = *nisaba::Rect::from_xywh(ix + bw + 10.0f * u, by, bw, bh);
    vaxp::draw_button(canvas, rect_modal_save_, "Add", rect_contains(rect_modal_save_, mouse_x_, mouse_y_), true, pal, u);
}

bool WindowRulesView::handle_pointer_down(float x, float y) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) {
        focused_field_ = 0;
        return false;
    }
    if (modal_open_) {
        if (rect_contains(rect_modal_cancel_, x, y) || !rect_contains(rect_modal_card_, x, y)) {
            modal_open_ = false;
            focused_field_ = 0;
            modal_error_.clear();
            return true;
        }
        if (rect_contains(rect_modal_save_, x, y)) { submit_add(); return true; }
        if (rect_contains(rect_f_target_, x, y)) { focused_field_ = 1; caret_phase_ = 0.0f; return true; }
        if (rect_contains(rect_f_extra_, x, y))  { focused_field_ = 2; caret_phase_ = 0.0f; return true; }
        if (rect_flag_float_.width() > 0.0f && rect_contains(rect_flag_float_, x, y)) { flag_floating_ = !flag_floating_; return true; }
        if (rect_flag_noblur_.width() > 0.0f && rect_contains(rect_flag_noblur_, x, y)) { flag_noblur_ = !flag_noblur_; return true; }
        if (rect_flag_noshadow_.width() > 0.0f && rect_contains(rect_flag_noshadow_, x, y)) { flag_noshadow_ = !flag_noshadow_; return true; }
        for (size_t i = 0; i < rects_tag_layout_.size(); ++i) {
            if (rect_contains(rects_tag_layout_[i], x, y)) { tag_layout_idx_ = static_cast<int>(i); return true; }
        }
        return true;
    }

    for (size_t i = 0; i < rects_tabs_.size(); ++i) {
        if (rect_contains(rects_tabs_[i], x, y)) {
            if (active_tab_ != static_cast<int>(i)) {
                active_tab_ = static_cast<int>(i);
                scroll_y_ = 0.0f;
                reload_collection();
            }
            return true;
        }
    }
    for (const auto& [r, idx] : delete_hits_) {
        if (rect_contains(r, x, y)) {
            if (services::AsgardConfigService::instance().remove_collection_item(current_collection_name(), idx)) {
                reload_collection();
            }
            return true;
        }
    }
    if (rect_contains(rect_add_btn_, x, y)) {
        form_target_.clear();
        form_extra_.clear();
        modal_error_.clear();
        modal_open_ = true;
        focused_field_ = 1;
        caret_phase_ = 0.0f;
        return true;
    }
    return false;
}

bool WindowRulesView::handle_text_input(std::string_view text) {
    std::string* dst = active_field_ptr();
    if (!dst) return false;
    for (char c : text) {
        if (dst->size() >= 96) break;
        if (static_cast<unsigned char>(c) >= 32 && c != 127) dst->push_back(c);
    }
    caret_phase_ = 0.0f;
    modal_error_.clear();
    return true;
}

bool WindowRulesView::handle_key_down(int key, int /*mods*/) {
    if (!modal_open_) return false;
    if (is_esc_key(key)) { modal_open_ = false; focused_field_ = 0; modal_error_.clear(); return true; }
    if (is_ret_key(key)) { submit_add(); return true; }
    if (auto* dst = active_field_ptr(); dst && is_bs_key(key)) {
        if (!dst->empty()) dst->pop_back();
        caret_phase_ = 0.0f;
        return true;
    }
    return false;
}

bool WindowRulesView::handle_scroll(float x, float y, float dy) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) return false;
    if (modal_open_ || max_scroll_ <= 0.0f) return modal_open_;
    float step = (std::abs(dy) > 10.0f) ? (dy * 2.5f) : (dy * 36.0f);
    scroll_y_ = std::clamp(scroll_y_ - step, 0.0f, max_scroll_);
    return true;
}

// =============================================================================
// 3. StartupAppsView (`exec-once`, `exec`, `env`, `general.autostart_shell`)
// =============================================================================

StartupAppsView::StartupAppsView() {
    autostart_shell_ = services::AsgardConfigService::instance().get().autostart_shell;
    reload_collection();
}

const char* StartupAppsView::current_collection_name() const noexcept {
    switch (active_tab_) {
        case 0: return "exec-once";
        case 1: return "exec";
        case 2: return "env";
        default: return "exec-once";
    }
}

void StartupAppsView::reload_collection() {
    auto& svc = services::AsgardConfigService::instance();
    autostart_shell_ = svc.get().autostart_shell;
    items_ = svc.list_collection(current_collection_name());
}

void StartupAppsView::update(float dt) {
    caret_phase_ += dt;
    if (caret_phase_ > 1.0f) caret_phase_ -= 1.0f;
    refresh_timer_ += dt;
    if (refresh_timer_ >= 4.0f && !modal_open_) {
        refresh_timer_ = 0.0f;
        reload_collection();
    }
}

std::string StartupAppsView::get_status_badge() const {
    return std::to_string(items_.size()) + " items";
}

std::string* StartupAppsView::active_field_ptr() {
    if (!modal_open_) return nullptr;
    if (focused_field_ == 1) return &form_primary_;
    if (focused_field_ == 2) return &form_secondary_;
    return nullptr;
}

void StartupAppsView::submit_add() {
    std::string p1 = trim_str(form_primary_);
    std::string p2 = trim_str(form_secondary_);
    if (p1.empty()) {
        modal_error_ = (active_tab_ == 2) ? "Variable name is required." : "Command is required.";
        return;
    }
    std::string payload = (active_tab_ == 2) ? (p1 + ", " + p2) : p1;
    if (active_tab_ == 2 && p2.empty()) {
        modal_error_ = "Variable value is required.";
        return;
    }

    if (services::AsgardConfigService::instance().add_collection_item(current_collection_name(), payload)) {
        modal_open_ = false;
        modal_error_.clear();
        reload_collection();
    } else {
        modal_error_ = "Compositor rejected entry.";
    }
}

void StartupAppsView::render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) {
    last_content_rect_ = content_rect;
    delete_hits_.clear();
    rects_tabs_.clear();

    const float u = scale.u;
    auto col = vaxp::compute_column(content_rect, u);
    const float cx = col.x;
    const float avail_w = col.w;
    const float start_y = content_rect.top() + 12.0f * u;
    float cy = start_y - scroll_y_;

    const float eff_mx = modal_open_ ? -1000.0f : mouse_x_;
    const float eff_my = modal_open_ ? -1000.0f : mouse_y_;

    // 1. Desktop Session Card
    const float row_h = 46.0f * u;
    vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, row_h), pal, u);
    rect_tog_autostart_ = vaxp::draw_inline_toggle_row(
        canvas, cx, avail_w, cy, row_h, "Autostart Desktop Shell",
        autostart_shell_, pal, u, false);
    cy += row_h + 16.0f * u;

    // 2. Segmented Tabs: Startup (exec-once) | Always Run (exec) | Environment (env)
    auto seg_r = *nisaba::Rect::from_xywh(cx, cy, avail_w, 34.0f * u);
    rects_tabs_ = vaxp::draw_segmented_control(
        canvas, seg_r, {"Run Once", "Always Run", "Environment"}, active_tab_,
        eff_mx, eff_my, pal, u, "seg:startup:tab");
    cy += 34.0f * u + 14.0f * u;

    // 3. Entries Card
    if (items_.empty()) {
        auto empty_r = *nisaba::Rect::from_xywh(cx, cy, avail_w, 54.0f * u);
        vaxp::draw_group_box(canvas, empty_r, pal, u);
        const char* msg = (active_tab_ == 2) ? "No custom environment variables configured."
                                             : "No startup commands in this list.";
        canvas.draw_text(cx + 16.0f * u, cy + 32.0f * u, msg, nisaba::Paint(pal.faint), 12.6f * u, "sans");
        cy += 54.0f * u + 16.0f * u;
    } else {
        const float card_h = static_cast<float>(items_.size()) * row_h;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);
        for (size_t i = 0; i < items_.size(); ++i) {
            float ry = cy + static_cast<float>(i) * row_h;
            auto row_r = *nisaba::Rect::from_xywh(cx, ry, avail_w, row_h);
            if (rect_contains(row_r, eff_mx, eff_my)) {
                auto hr = *nisaba::Rect::from_xywh(cx + 4.0f * u, ry + 3.0f * u, avail_w - 8.0f * u, row_h - 6.0f * u);
                canvas.fill_round_rect(hr, 8.0f * u, 8.0f * u, nisaba::Paint(vaxp::hover_fill(pal)));
            }

            std::string body = strip_prefix_eq(items_[i]);
            if (active_tab_ == 2) {
                auto parts = split_csv_n(body, 2);
                std::string k = parts.empty() ? body : parts[0];
                std::string v = parts.size() >= 2 ? parts[1] : "";
                canvas.draw_text(cx + 16.0f * u, ry + row_h * 0.5f + 4.5f * u, k, nisaba::Paint(pal.ink), 12.8f * u, "sans");
                float vw = static_cast<float>(v.size()) * 6.3f * u;
                canvas.draw_text(cx + avail_w - 44.0f * u - vw, ry + row_h * 0.5f + 4.5f * u, v,
                                 nisaba::Paint(pal.faint), 12.2f * u, "sans");
            } else {
                if (body.size() > 64) body = body.substr(0, 62) + "…";
                canvas.draw_text(cx + 16.0f * u, ry + row_h * 0.5f + 4.5f * u, body,
                                 nisaba::Paint(pal.ink), 12.8f * u, "sans");
            }

            auto del_r = *nisaba::Rect::from_xywh(cx + avail_w - 34.0f * u, ry + (row_h - 22.0f * u) * 0.5f, 22.0f * u, 22.0f * u);
            delete_hits_.emplace_back(del_r, static_cast<int>(i));
            draw_delete_x_btn(canvas, del_r, rect_contains(del_r, eff_mx, eff_my), pal, u);

            if (i + 1 < items_.size()) vaxp::draw_row_divider(canvas, cx, avail_w, ry + row_h, pal, u);
        }
        cy += card_h + 16.0f * u;
    }

    rect_add_btn_ = *nisaba::Rect::from_xywh(cx, cy, avail_w, 36.0f * u);
    vaxp::draw_button(canvas, rect_add_btn_, (active_tab_ == 2) ? "Add variable" : "Add startup command",
                       rect_contains(rect_add_btn_, eff_mx, eff_my), false, pal, u);
    cy += 36.0f * u + 24.0f * u;

    const float total_h = (cy + scroll_y_) - start_y + 16.0f * u;
    max_scroll_ = std::max(0.0f, total_h - content_rect.height());
    scroll_y_ = std::clamp(scroll_y_, 0.0f, max_scroll_);
    vaxp::draw_scrollbar(canvas, content_rect, scroll_y_, max_scroll_, total_h, pal, u);

    if (!modal_open_) return;

    const float dw = std::min(420.0f * u, content_rect.width() - 48.0f * u);
    const float pad = 18.0f * u;
    const float inner_w = dw - pad * 2.0f;
    const float rh = 44.0f * u;
    const int n_rows = (active_tab_ == 2) ? 2 : 1;
    const float dh = 44.0f * u + rh * static_cast<float>(n_rows) + 70.0f * u +
                     (modal_error_.empty() ? 0.0f : 22.0f * u);

    const char* mtitle = (active_tab_ == 2) ? "Add environment variable" : "Add startup command";
    float my = draw_vaxp_modal_shell(canvas, content_rect, dw, dh, mtitle, pal, u, rect_modal_card_);
    float ix = rect_modal_card_.left() + pad;
    const float fw = 210.0f * u, fh = 30.0f * u;
    const float fx = ix + inner_w - 14.0f * u - fw;

    vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(ix, my, inner_w, rh * static_cast<float>(n_rows)), pal, u);
    canvas.draw_text(ix + 14.0f * u, my + rh * 0.5f + 4.5f * u,
                     (active_tab_ == 2) ? "Name" : "Command", nisaba::Paint(pal.ink), 13.0f * u, "sans");
    rect_f_primary_ = *nisaba::Rect::from_xywh(fx, my + (rh - fh) * 0.5f, fw, fh);
    vaxp::draw_text_field(canvas, rect_f_primary_, form_primary_,
                           (active_tab_ == 2) ? "QT_QPA_PLATFORM" : "mako, waybar…",
                           focused_field_ == 1, true, caret_phase_, pal, u);

    rect_f_secondary_ = {};
    if (active_tab_ == 2) {
        vaxp::draw_row_divider(canvas, ix, inner_w, my + rh, pal, u);
        float r2 = my + rh;
        canvas.draw_text(ix + 14.0f * u, r2 + rh * 0.5f + 4.5f * u, "Value", nisaba::Paint(pal.ink), 13.0f * u, "sans");
        rect_f_secondary_ = *nisaba::Rect::from_xywh(fx, r2 + (rh - fh) * 0.5f, fw, fh);
        vaxp::draw_text_field(canvas, rect_f_secondary_, form_secondary_, "wayland",
                               focused_field_ == 2, true, caret_phase_, pal, u);
    }

    float by = my + rh * static_cast<float>(n_rows) + 16.0f * u;
    if (!modal_error_.empty()) {
        canvas.draw_text(ix + 4.0f * u, by + 6.0f * u, modal_error_, nisaba::Paint(pal.alert), 11.4f * u, "sans");
        by += 22.0f * u;
    }
    float bw = (inner_w - 10.0f * u) * 0.5f, bh = 34.0f * u;
    rect_modal_cancel_ = *nisaba::Rect::from_xywh(ix, by, bw, bh);
    vaxp::draw_button(canvas, rect_modal_cancel_, "Cancel", rect_contains(rect_modal_cancel_, mouse_x_, mouse_y_), false, pal, u);
    rect_modal_save_ = *nisaba::Rect::from_xywh(ix + bw + 10.0f * u, by, bw, bh);
    vaxp::draw_button(canvas, rect_modal_save_, "Add", rect_contains(rect_modal_save_, mouse_x_, mouse_y_), true, pal, u);
}

bool StartupAppsView::handle_pointer_down(float x, float y) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) {
        focused_field_ = 0;
        return false;
    }
    if (modal_open_) {
        if (rect_contains(rect_modal_cancel_, x, y) || !rect_contains(rect_modal_card_, x, y)) {
            modal_open_ = false;
            focused_field_ = 0;
            modal_error_.clear();
            return true;
        }
        if (rect_contains(rect_modal_save_, x, y)) { submit_add(); return true; }
        if (rect_contains(rect_f_primary_, x, y)) { focused_field_ = 1; caret_phase_ = 0.0f; return true; }
        if (rect_f_secondary_.width() > 0.0f && rect_contains(rect_f_secondary_, x, y)) { focused_field_ = 2; caret_phase_ = 0.0f; return true; }
        return true;
    }

    if (rect_contains(rect_tog_autostart_, x, y)) {
        autostart_shell_ = !autostart_shell_;
        services::AsgardConfigService::instance().set_bool("general", "autostart_shell", autostart_shell_);
        return true;
    }
    for (size_t i = 0; i < rects_tabs_.size(); ++i) {
        if (rect_contains(rects_tabs_[i], x, y)) {
            if (active_tab_ != static_cast<int>(i)) {
                active_tab_ = static_cast<int>(i);
                scroll_y_ = 0.0f;
                reload_collection();
            }
            return true;
        }
    }
    for (const auto& [r, idx] : delete_hits_) {
        if (rect_contains(r, x, y)) {
            if (services::AsgardConfigService::instance().remove_collection_item(current_collection_name(), idx)) {
                reload_collection();
            }
            return true;
        }
    }
    if (rect_contains(rect_add_btn_, x, y)) {
        form_primary_.clear();
        form_secondary_.clear();
        modal_error_.clear();
        modal_open_ = true;
        focused_field_ = 1;
        caret_phase_ = 0.0f;
        return true;
    }
    return false;
}

bool StartupAppsView::handle_text_input(std::string_view text) {
    std::string* dst = active_field_ptr();
    if (!dst) return false;
    for (char c : text) {
        if (dst->size() >= 256) break;
        if (static_cast<unsigned char>(c) >= 32 && c != 127) dst->push_back(c);
    }
    caret_phase_ = 0.0f;
    modal_error_.clear();
    return true;
}

bool StartupAppsView::handle_key_down(int key, int /*mods*/) {
    if (!modal_open_) return false;
    if (is_esc_key(key)) { modal_open_ = false; focused_field_ = 0; modal_error_.clear(); return true; }
    if (is_ret_key(key)) { submit_add(); return true; }
    if (auto* dst = active_field_ptr(); dst && is_bs_key(key)) {
        if (!dst->empty()) dst->pop_back();
        caret_phase_ = 0.0f;
        return true;
    }
    return false;
}

bool StartupAppsView::handle_scroll(float x, float y, float dy) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) return false;
    if (modal_open_ || max_scroll_ <= 0.0f) return modal_open_;
    float step = (std::abs(dy) > 10.0f) ? (dy * 2.5f) : (dy * 36.0f);
    scroll_y_ = std::clamp(scroll_y_ - step, 0.0f, max_scroll_);
    return true;
}

} // namespace settings
