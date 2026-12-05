#include "settings/views/sound_view.hpp"
#include "settings/vaxp_ui.hpp"
#include "settings/services/asgard_config_service.hpp"
#include "settings/services/config_service.hpp"
#include "settings/vector_icons.hpp"
#include "nisaba/canvas/paint.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace settings {

namespace {

std::string truncate_label(const std::string& s, size_t max_chars) {
    if (s.size() <= max_chars) return s;
    if (max_chars <= 2) return s.substr(0, max_chars);
    return s.substr(0, max_chars - 2) + "..";
}

/// Infer concise VAXP device type label (`Built-in`, `HDMI`, `USB`, `Bluetooth`, `Virtual`)
/// matching `deviceType()` in VAXP UI spec
std::string classify_device_type(const std::string& name, const std::string& port, const std::string& subtitle) {
    auto has_ci = [](const std::string& hay, const char* needle) {
        std::string h = hay, n = needle;
        std::transform(h.begin(), h.end(), h.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return h.find(n) != std::string::npos;
    };
    if (has_ci(name, "bluez") || has_ci(subtitle, "bluetooth")) return "Bluetooth";
    if (has_ci(name, "usb") || has_ci(subtitle, "usb")) return "USB";
    if (has_ci(port, "hdmi") || has_ci(subtitle, "hdmi") || has_ci(name, "hdmi")) return "HDMI";
    if (has_ci(name, "virtual") || has_ci(name, "null") || has_ci(name, "dummy")) return "Virtual";
    if (!subtitle.empty() && subtitle.size() <= 16) return subtitle;
    return "Built-in";
}

/// Draw crisp VAXP low/zero speaker icon (`audio-volume-zero`, no wave arcs).
void draw_speaker_low(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
    nisaba::Paint p(col);
    nisaba::PathBuilder pb;
    pb.move_to(cx - r * 0.58f, cy - r * 0.30f);
    pb.line_to(cx - r * 0.22f, cy - r * 0.30f);
    pb.line_to(cx + r * 0.22f, cy - r * 0.68f);
    pb.line_to(cx + r * 0.22f, cy + r * 0.68f);
    pb.line_to(cx - r * 0.22f, cy + r * 0.30f);
    pb.line_to(cx - r * 0.58f, cy + r * 0.30f);
    pb.close();
    if (auto path = pb.finish()) {
        canvas.fill_path(*path, p);
    }
}

/// Draw crisp VAXP high speaker icon (`audio-volume-high`, two sound arcs).
void draw_speaker_high(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
    nisaba::Paint p(col);
    nisaba::Stroke st;
    st.width = std::max(1.25f, r * 0.17f);
    st.line_cap = nisaba::LineCap::Round;

    nisaba::PathBuilder pb;
    pb.move_to(cx - r * 0.72f, cy - r * 0.28f);
    pb.line_to(cx - r * 0.38f, cy - r * 0.28f);
    pb.line_to(cx + r * 0.04f, cy - r * 0.66f);
    pb.line_to(cx + r * 0.04f, cy + r * 0.66f);
    pb.line_to(cx - r * 0.38f, cy + r * 0.28f);
    pb.line_to(cx - r * 0.72f, cy + r * 0.28f);
    pb.close();
    if (auto path = pb.finish()) {
        canvas.fill_path(*path, p);
    }

    nisaba::PathBuilder w1;
    w1.move_to(cx + r * 0.28f, cy - r * 0.34f);
    w1.cubic_to(cx + r * 0.54f, cy - r * 0.16f, cx + r * 0.54f, cy + r * 0.16f, cx + r * 0.28f, cy + r * 0.34f);
    if (auto p1 = w1.finish()) canvas.stroke_path(*p1, p, st);

    nisaba::PathBuilder w2;
    w2.move_to(cx + r * 0.52f, cy - r * 0.58f);
    w2.cubic_to(cx + r * 0.88f, cy - r * 0.26f, cx + r * 0.88f, cy + r * 0.26f, cx + r * 0.52f, cy + r * 0.58f);
    if (auto p2 = w2.finish()) canvas.stroke_path(*p2, p, st);
}

/// Exact VAXP `LevelMeter` from sliderrow.cpp (15 circular 8px dots across the control span).
void draw_vaxp_level_meter(nisaba::gpu::GpuCanvas& canvas, float x, float cy, float w,
                               float level, const Palette& pal, float u) {
    constexpr int kSegments = 15;
    const float dot = 8.0f * u;
    const float r = dot * 0.5f;
    const float spacing = (w - static_cast<float>(kSegments) * dot) / static_cast<float>(kSegments - 1);
    const int lit = std::clamp(static_cast<int>(std::lround(std::clamp(level, 0.0f, 1.0f) * kSegments)), 0, kSegments);

    const auto f = pal.faint.to_color_u8();
    const nisaba::Color dim_col = nisaba::Color::from_rgba8(f.r, f.g, f.b, 76); // disabledText @ 30%
    const nisaba::Paint lit_p(pal.mint);
    const nisaba::Paint dim_p(dim_col);

    for (int i = 0; i < kSegments; ++i) {
        float dcx = x + static_cast<float>(i) * (dot + spacing) + r;
        canvas.fill_circle(dcx, cy, r, (i < lit) ? lit_p : dim_p);
    }
}

} // namespace

SoundView::SoundView() {
    auto& audio = services::AudioService::instance();
    audio.init();
    output_volume_ = audio.volume();
    output_muted_ = audio.is_muted();
    balance_ = audio.balance();
    auto asgard_audio = services::AsgardConfigService::instance().get().audio;
    allow_boost_ = asgard_audio.allow_boost || (output_volume_ > 100);
    hw_audio_enabled_ = asgard_audio.enabled;
    hw_audio_backend_ = asgard_audio.backend.empty() ? "auto" : asgard_audio.backend;
    hw_step_percent_ = asgard_audio.step_percent;
    hw_unmute_on_change_ = asgard_audio.unmute_on_change;
    input_volume_ = std::clamp(audio.input_volume(), 0, 100);
    input_muted_ = audio.is_input_muted();
    visualizer_enabled_ = services::ConfigService::instance().get().appearance.audio_visualizer;
}

SoundView::~SoundView() {
    services::AudioService::instance().set_input_monitor_enabled(false);
}

void SoundView::update(float dt) {
    auto& audio = services::AudioService::instance();
    auto asgard_audio = services::AsgardConfigService::instance().get().audio;
    hw_audio_enabled_ = asgard_audio.enabled;
    hw_audio_backend_ = asgard_audio.backend.empty() ? "auto" : asgard_audio.backend;
    hw_step_percent_ = asgard_audio.step_percent;
    hw_unmute_on_change_ = asgard_audio.unmute_on_change;

    if (!dragging_output_vol_) {
        output_volume_ = audio.volume();
        allow_boost_ = asgard_audio.allow_boost || (output_volume_ > 100);
    }
    output_muted_ = audio.is_muted();

    if (!dragging_balance_) {
        balance_ = audio.balance();
    }

    if (!dragging_input_vol_) {
        input_volume_ = std::clamp(audio.input_volume(), 0, 100);
    }
    input_muted_ = audio.is_input_muted();

    // Live dB meter mapping matching soundpage.cpp line 305:
    // Peaks in dB over the bottom 50 dB, so speech fills about half.
    if (active_tab_ == 1 && !input_muted_) {
        float peak = audio.input_peak_level();
        float db_level = (peak > 1e-4f) ? std::max(0.0f, 1.0f + std::log10(peak) * 20.0f / 50.0f) : 0.0f;
        db_level = std::clamp(db_level, 0.0f, 1.0f);
        float rate = (db_level > smoothed_input_level_) ? 28.0f : 10.0f;
        smoothed_input_level_ += (db_level - smoothed_input_level_) * std::min(1.0f, dt * rate);
    } else {
        smoothed_input_level_ += (0.0f - smoothed_input_level_) * std::min(1.0f, dt * 14.0f);
    }

    visualizer_enabled_ = services::ConfigService::instance().get().appearance.audio_visualizer;
}

std::string SoundView::get_status_badge() const {
    auto& audio = services::AudioService::instance();
    if (!audio.is_connected()) return "Offline";
    if (audio.is_muted()) return "Muted";
    return std::to_string(audio.volume()) + "%";
}

void SoundView::render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) {
    last_content_rect_ = content_rect;
    device_hits_.clear();
    app_stream_hits_.clear();
    step_dropdown_items_.clear();
    step_dropdown_menu_rect_ = {};

    auto& audio = services::AudioService::instance();
    const bool connected = audio.is_connected();
    const auto out_devices = audio.get_output_devices();
    const auto in_devices = audio.get_input_devices();
    const auto app_streams = audio.get_app_streams();

    const float u = scale.u;
    auto col = vaxp::compute_column(content_rect, u);
    const float cx = col.x;
    const float avail_w = col.w;
    const float start_y = content_rect.top() + 12.0f * u;
    float cy = start_y - scroll_y_;

    nisaba::Paint title_p(pal.ink);
    nisaba::Paint sub_p(pal.faint);
    nisaba::Paint muted_p(pal.muted);

    const float row_h = 44.0f * u;        // metrics::rowHeight
    const float sl_row_h = 52.0f * u;     // metrics::controlRowHeight
    const float sl_h = 22.0f * u;
    const float half_w = std::max(160.0f * u, (avail_w - 32.0f * u) * 0.50f);
    const float ctrl_right = cx + avail_w - 16.0f * u;
    const float ctrl_left = ctrl_right - half_w;

    const float eff_mx = step_dropdown_open_ ? -1000.0f : mouse_x_;
    const float eff_my = step_dropdown_open_ ? -1000.0f : mouse_y_;

    // Optional Connecting notice (matches `m_connecting` in soundpage.cpp)
    if (!connected) {
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, row_h), pal, u);
        canvas.draw_text(cx + 16.0f * u, cy + row_h * 0.5f + 4.5f * u,
                         "Connecting to the audio service…", muted_p, 12.8f * u, "sans");
        cy += row_h + 16.0f * u;
    }

    // ── 1. Full-Width Output | Input SegmentedControl (`m_tabs` in soundpage.cpp) ──
    {
        const float tab_h = 34.0f * u;
        auto tray_r = *nisaba::Rect::from_xywh(cx, cy, avail_w, tab_h);
        auto trects = vaxp::draw_segmented_control(
            canvas, tray_r, {"Output", "Input"}, active_tab_, eff_mx, eff_my, pal, u, "seg:sound:tabs");
        if (trects.size() >= 2) {
            rect_tab_output_ = trects[0];
            rect_tab_input_  = trects[1];
        }
        cy += tab_h + 16.0f * u; // metrics::l = 16
    }

    // ── 2. Device Card (`m_deviceCard` with `DeviceRow`: Name left, Type + trailing blue Check right) ──
    const bool show_inputs = (active_tab_ == 1);
    {
        const size_t dev_count = show_inputs ? in_devices.size() : out_devices.size();
        const size_t vis_rows = std::max<size_t>(1, dev_count);
        const float card_h = static_cast<float>(vis_rows) * row_h;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);

        float ry = cy;
        if (dev_count == 0) {
            canvas.draw_text(cx + 16.0f * u, ry + row_h * 0.5f + 4.5f * u,
                             show_inputs ? "No input devices" : "No output devices",
                             muted_p, 13.0f * u, "sans");
        } else {
            for (size_t i = 0; i < dev_count; ++i) {
                const std::string& dev_name = show_inputs ? in_devices[i].source_name : out_devices[i].sink_name;
                const std::string& port_name = show_inputs ? in_devices[i].port_name : out_devices[i].port_name;
                const std::string& desc = show_inputs ? in_devices[i].description : out_devices[i].description;
                const std::string& sub = show_inputs ? in_devices[i].subtitle : out_devices[i].subtitle;
                const bool is_active = show_inputs ? in_devices[i].is_active : out_devices[i].is_active;

                auto ir = *nisaba::Rect::from_xywh(cx, ry, avail_w, row_h);
                device_hits_.push_back({ir, dev_name, port_name});

                if (rect_contains(ir, eff_mx, eff_my)) {
                    auto hr = *nisaba::Rect::from_xywh(cx + 4.0f * u, ry + 2.0f * u, avail_w - 8.0f * u, row_h - 4.0f * u);
                    canvas.fill_round_rect(hr, 10.0f * u, 10.0f * u, nisaba::Paint(vaxp::hover_fill(pal)));
                }

                // Device display name (left-aligned at 16px, exact VAXP ListRow)
                canvas.draw_text(cx + 16.0f * u, ry + row_h * 0.5f + 4.5f * u,
                                 truncate_label(desc, 42), title_p, 13.0f * u, "sans");

                // Trailing checkmark slot (`TrailingIcon("check", 18)` in `theme.highlight`)
                const float check_cx = cx + avail_w - 24.0f * u;
                if (is_active) {
                    vaxp::draw_checkmark(canvas, check_cx, ry + row_h * 0.5f, 5.6f * u, pal.mint, u);
                }

                // Secondary device type label to the left of the checkmark slot
                std::string dtype = classify_device_type(dev_name, port_name, sub);
                float dw = static_cast<float>(dtype.size()) * 6.2f * u;
                canvas.draw_text(check_cx - 18.0f * u - dw, ry + row_h * 0.5f + 4.2f * u,
                                 dtype, sub_p, 12.0f * u, "sans");

                if (i + 1 < dev_count) {
                    vaxp::draw_row_divider(canvas, cx, avail_w, ry + row_h, pal, u);
                }
                ry += row_h;
            }
        }
        cy += card_h + 16.0f * u; // metrics::l = 16
    }

    // ── 3. Sliders Card (`m_sliders` in soundpage.cpp — exact VAXP SliderRow & LevelMeter) ──
    if (!show_inputs) {
        const bool show_balance = audio.supports_balance();
        const float bal_row_h = 66.0f * u; // SliderRow with Left/Right tick captions
        const float card_h = sl_row_h + (show_balance ? bal_row_h : 0.0f);
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);

        // Row 1: Output volume (`SliderRow` with low & high speaker icons spanning right half)
        float ry = cy;
        canvas.draw_text(cx + 16.0f * u, ry + sl_row_h * 0.5f + 4.5f * u, "Output volume", title_p, 13.0f * u, "sans");
        {
            const float icon_box = 22.0f * u;
            const float icon_gap = 8.0f * u;
            const float mid_y = ry + sl_row_h * 0.5f;

            rect_output_mute_ = *nisaba::Rect::from_xywh(ctrl_left - 2.0f * u, mid_y - icon_box * 0.5f, icon_box, icon_box);
            rect_output_high_ = *nisaba::Rect::from_xywh(ctrl_right - icon_box + 2.0f * u, mid_y - icon_box * 0.5f, icon_box, icon_box);

            if (output_muted_) {
                VectorIcons::draw_sound_state(canvas, rect_output_mute_.left() + icon_box * 0.5f, mid_y,
                                              7.2f * u, pal.faint, true);
            } else {
                draw_speaker_low(canvas, rect_output_mute_.left() + icon_box * 0.5f, mid_y, 7.2f * u, pal.faint);
            }

            float sl_x = ctrl_left + icon_box + icon_gap - 2.0f * u;
            float sl_w = std::max(60.0f * u, half_w - (icon_box + icon_gap) * 2.0f + 4.0f * u);
            rect_output_slider_ = *nisaba::Rect::from_xywh(sl_x, mid_y - sl_h * 0.5f, sl_w, sl_h);

            const float max_out_vol = allow_boost_ ? 150.0f : 100.0f;
            float out_prog = output_muted_ ? 0.0f : std::clamp(static_cast<float>(output_volume_) / max_out_vol, 0.0f, 1.0f);
            vaxp::draw_slider(canvas, sl_x, mid_y - sl_h * 0.5f, sl_w, sl_h, out_prog, pal, u,
                               allow_boost_ ? (100.0f / 150.0f) : -1.0f);

            draw_speaker_high(canvas, rect_output_high_.left() + icon_box * 0.5f, mid_y, 7.2f * u, pal.faint);
        }

        // Row 2: Balance (`SliderRow` with `SliderCaptions`: 6px end ticks + Left / Right underneath)
        if (show_balance) {
            ry += sl_row_h;
            vaxp::draw_row_divider(canvas, cx, avail_w, ry, pal, u);

            const float slider_top = ry + 12.0f * u;
            const float track_cy = slider_top + sl_h * 0.5f;
            canvas.draw_text(cx + 16.0f * u, track_cy + 4.5f * u, "Balance", title_p, 13.0f * u, "sans");

            rect_balance_slider_ = *nisaba::Rect::from_xywh(ctrl_left, slider_top, half_w, sl_h);
            vaxp::draw_balance_slider(canvas, ctrl_left, slider_top, half_w, sl_h, balance_, pal, u);

            // Exact `SliderCaptions` ticks (6px tall, flush with track ends) + "Left" / "Right" captions
            const float tick_y = slider_top + sl_h + 1.0f * u;
            const float tick_h = 6.0f * u;
            const nisaba::Color tick_col = vaxp::is_dark(pal)
                ? nisaba::Color::from_rgba8(255, 255, 255, 58)
                : nisaba::Color::from_rgba8(0, 0, 0, 42);
            const float left_tick_x = ctrl_left + 10.0f * u;
            const float right_tick_x = ctrl_right - 12.0f * u;
            canvas.stroke_line(left_tick_x, tick_y, left_tick_x, tick_y + tick_h, nisaba::Paint(tick_col), nisaba::Stroke{1.0f});
            canvas.stroke_line(right_tick_x, tick_y, right_tick_x, tick_y + tick_h, nisaba::Paint(tick_col), nisaba::Stroke{1.0f});

            const float cap_y = tick_y + tick_h + 12.0f * u;
            canvas.draw_text(ctrl_left, cap_y, "Left", sub_p, 11.0f * u, "sans");
            float rw = 28.0f * u;
            canvas.draw_text(ctrl_right - rw, cap_y, "Right", sub_p, 11.0f * u, "sans");

            rect_balance_left_  = *nisaba::Rect::from_xywh(ctrl_left - 4.0f * u, tick_y, 38.0f * u, 20.0f * u);
            rect_balance_right_ = *nisaba::Rect::from_xywh(ctrl_right - 38.0f * u, tick_y, 42.0f * u, 20.0f * u);
        } else {
            rect_balance_slider_ = {};
            rect_balance_left_ = {};
            rect_balance_right_ = {};
        }

        rect_input_slider_ = {};
        cy += card_h + 24.0f * u;
    } else {
        // Input tab: Input volume + Input level (15-dot VAXP LevelMeter)
        const float card_h = sl_row_h * 2.0f;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);

        // Row 1: Input volume (bare slider spanning the right half, exact `m_inputVolume`)
        float ry = cy;
        canvas.draw_text(cx + 16.0f * u, ry + sl_row_h * 0.5f + 4.5f * u, "Input volume", title_p, 13.0f * u, "sans");
        rect_input_slider_ = *nisaba::Rect::from_xywh(ctrl_left, ry + (sl_row_h - sl_h) * 0.5f, half_w, sl_h);
        float in_prog = input_muted_ ? 0.0f : std::clamp(static_cast<float>(input_volume_) / 100.0f, 0.0f, 1.0f);
        vaxp::draw_slider(canvas, ctrl_left, ry + (sl_row_h - sl_h) * 0.5f, half_w, sl_h, in_prog, pal, u);

        vaxp::draw_row_divider(canvas, cx, avail_w, ry + sl_row_h, pal, u);

        // Row 2: Input level (15 circular dots, exact `LevelMeter` from sliderrow.cpp)
        ry += sl_row_h;
        canvas.draw_text(cx + 16.0f * u, ry + sl_row_h * 0.5f + 4.5f * u, "Input level", title_p, 13.0f * u, "sans");
        draw_vaxp_level_meter(canvas, ctrl_left, ry + sl_row_h * 0.5f, half_w, smoothed_input_level_, pal, u);

        rect_output_mute_ = {};
        rect_output_high_ = {};
        rect_output_slider_ = {};
        rect_balance_slider_ = {};
        rect_balance_left_ = {};
        rect_balance_right_ = {};
        cy += card_h + 24.0f * u;
    }

    // ── 4. Application Volumes (shown on Output tab when apps are playing audio) ──
    if (!show_inputs && !app_streams.empty()) {
        cy += vaxp::draw_section_header(canvas, cx, cy, "Applications", pal, u);
        const float app_card_h = static_cast<float>(app_streams.size()) * sl_row_h;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, app_card_h), pal, u);

        for (size_t i = 0; i < app_streams.size(); ++i) {
            const auto& st = app_streams[i];
            float app_y = cy + static_cast<float>(i) * sl_row_h;
            float mid_y = app_y + sl_row_h * 0.5f;

            canvas.draw_text(cx + 16.0f * u, mid_y + 4.5f * u,
                             truncate_label(st.name, 26), title_p, 13.0f * u, "sans");

            const float icon_box = 22.0f * u;
            const float icon_gap = 8.0f * u;
            auto mb_r = *nisaba::Rect::from_xywh(ctrl_left - 2.0f * u, mid_y - icon_box * 0.5f, icon_box, icon_box);
            if (st.muted) {
                VectorIcons::draw_sound_state(canvas, mb_r.left() + icon_box * 0.5f, mid_y, 7.2f * u, pal.alert, true);
            } else {
                draw_speaker_low(canvas, mb_r.left() + icon_box * 0.5f, mid_y, 7.2f * u, pal.faint);
            }

            float as_x = ctrl_left + icon_box + icon_gap - 2.0f * u;
            float as_w = std::max(60.0f * u, half_w - (icon_box + icon_gap) + 2.0f * u);
            auto as_r = *nisaba::Rect::from_xywh(as_x, mid_y - sl_h * 0.5f, as_w, sl_h);
            vaxp::draw_slider(canvas, as_r.left(), as_r.top(), as_r.width(), as_r.height(),
                               st.muted ? 0.0f : std::clamp(static_cast<float>(st.volume) / 100.0f, 0.0f, 1.0f), pal, u);

            app_stream_hits_.push_back({st.index, st.channels, st.muted, mb_r, as_r});
            if (i + 1 < app_streams.size()) {
                vaxp::draw_row_divider(canvas, cx, avail_w, app_y + sl_row_h, pal, u);
            }
        }
        cy += app_card_h + 24.0f * u;
    }

    // ── 5. Audio Options & Hardware Keys (app-specific features in VAXP List Card) ──
    rects_audio_backend_.clear();
    if (!show_inputs) {
        cy += vaxp::draw_section_header(canvas, cx, cy, "Audio Options", pal, u);
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, row_h * 6.0f), pal, u);

        rect_boost_toggle_ = vaxp::draw_inline_toggle_row(
            canvas, cx, avail_w, cy, row_h,
            "Over-Amplification (up to 150%)", allow_boost_, pal, u, true);

        rect_vis_toggle_ = vaxp::draw_inline_toggle_row(
            canvas, cx, avail_w, cy + row_h, row_h,
            "Desktop Audio Visualizer", visualizer_enabled_, pal, u, true);

        rect_hw_audio_tog_ = vaxp::draw_inline_toggle_row(
            canvas, cx, avail_w, cy + row_h * 2.0f, row_h,
            "Compositor Volume Keys", hw_audio_enabled_, pal, u, true);

        std::string step_val = std::to_string(static_cast<int>(std::lround(hw_step_percent_))) + "%";
        rect_dd_hw_step_ = vaxp::draw_inline_dropdown_row(
            canvas, cx, avail_w, cy + row_h * 3.0f, row_h,
            "Volume Key Step", step_val, step_dropdown_open_, eff_mx, eff_my, pal, u, true);

        rect_hw_unmute_tog_ = vaxp::draw_inline_toggle_row(
            canvas, cx, avail_w, cy + row_h * 4.0f, row_h,
            "Unmute on Volume Change", hw_unmute_on_change_, pal, u, true);

        float by_row = cy + row_h * 5.0f;
        canvas.draw_text(cx + 16.0f * u, by_row + row_h * 0.5f + 4.5f * u, "Audio Backend", nisaba::Paint(pal.ink), 13.0f * u, "sans");
        const char* bids[3] = {"auto", "pulse", "wpctl"};
        int bsel = 0;
        for (int i = 0; i < 3; ++i) if (hw_audio_backend_ == bids[i]) bsel = i;
        float btw = 224.0f * u, bth = 30.0f * u;
        auto brs = vaxp::draw_segmented_control(
            canvas, *nisaba::Rect::from_xywh(cx + avail_w - 16.0f * u - btw, by_row + (row_h - bth) * 0.5f, btw, bth),
            {"Auto", "Pulse", "PipeWire"}, bsel, eff_mx, eff_my, pal, u, "seg:sound:backend");
        for (int i = 0; i < 3 && i < static_cast<int>(brs.size()); ++i) {
            rects_audio_backend_.emplace_back(brs[i], bids[i]);
        }

        cy += row_h * 6.0f + 24.0f * u;
    } else {
        rect_boost_toggle_ = {};
        rect_vis_toggle_ = {};
        rect_hw_audio_tog_ = {};
        rect_dd_hw_step_ = {};
        rect_hw_unmute_tog_ = {};
    }

    const float total_h = (cy + scroll_y_) - start_y + 16.0f * u;
    max_scroll_ = std::max(0.0f, total_h - content_rect.height());
    scroll_y_ = std::clamp(scroll_y_, 0.0f, max_scroll_);
    vaxp::draw_scrollbar(canvas, content_rect, scroll_y_, max_scroll_, total_h, pal, u);

    // ── Topmost Floating Dropdown Popup for Volume Key Step ──
    if (step_dropdown_open_ && !show_inputs) {
        std::vector<std::string> items;
        int sel_idx = -1;
        for (size_t i = 0; i < hw_step_options_.size(); ++i) {
            items.push_back(std::to_string(static_cast<int>(std::lround(hw_step_options_[i]))) + "%");
            if (std::abs(hw_step_options_[i] - hw_step_percent_) < 0.5f) {
                sel_idx = static_cast<int>(i);
            }
        }
        step_dropdown_menu_rect_ = vaxp::draw_dropdown_menu(
            canvas, rect_dd_hw_step_, content_rect, items, sel_idx,
            step_dropdown_scroll_, step_dropdown_max_scroll_, step_dropdown_items_,
            mouse_x_, mouse_y_, pal, u);
    }
}

void SoundView::apply_output_slider(float x) {
    if (rect_output_slider_.width() <= 1.0f) return;
    float progress = std::clamp((x - rect_output_slider_.left()) / rect_output_slider_.width(), 0.0f, 1.0f);
    float max_vol = allow_boost_ ? 150.0f : 100.0f;
    output_volume_ = static_cast<int>(std::round(progress * max_vol));
    auto& audio = services::AudioService::instance();
    // Match soundpage.cpp line 191: dragging to 0 mutes, above 0 unmutes
    bool should_mute = (output_volume_ == 0);
    if (output_muted_ != should_mute) {
        output_muted_ = should_mute;
        audio.set_muted(should_mute);
    }
    audio.set_volume(output_volume_);
}

void SoundView::apply_balance_slider(float x) {
    if (rect_balance_slider_.width() <= 1.0f) return;
    float t = std::clamp((x - rect_balance_slider_.left()) / rect_balance_slider_.width(), 0.0f, 1.0f);
    float bal = t * 2.0f - 1.0f;
    if (std::abs(bal) < 0.05f) bal = 0.0f; // Magnetic center snap
    balance_ = bal;
    services::AudioService::instance().set_balance(balance_);
}

void SoundView::apply_input_slider(float x) {
    if (rect_input_slider_.width() <= 1.0f) return;
    float progress = std::clamp((x - rect_input_slider_.left()) / rect_input_slider_.width(), 0.0f, 1.0f);
    input_volume_ = static_cast<int>(std::round(progress * 100.0f));
    auto& audio = services::AudioService::instance();
    if (input_muted_ && input_volume_ > 0) {
        input_muted_ = false;
        audio.set_input_muted(false);
    }
    audio.set_input_volume(input_volume_);
}

void SoundView::apply_app_slider(float x) {
    if (dragging_app_rect_.width() <= 1.0f) return;
    float progress = std::clamp((x - dragging_app_rect_.left()) / dragging_app_rect_.width(), 0.0f, 1.0f);
    int pct = static_cast<int>(std::round(progress * 100.0f));
    services::AudioService::instance().set_app_volume(dragging_app_index_, dragging_app_channels_, pct);
}

bool SoundView::handle_pointer_down(float x, float y) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) {
        step_dropdown_open_ = false;
        return false;
    }

    // 1. Handle open Volume Key Step dropdown first
    if (step_dropdown_open_) {
        for (const auto& [r, idx] : step_dropdown_items_) {
            if (rect_contains(r, x, y)) {
                step_dropdown_open_ = false;
                if (idx >= 0 && idx < static_cast<int>(hw_step_options_.size())) {
                    hw_step_percent_ = hw_step_options_[idx];
                    services::AsgardConfigService::instance().set_float("audio", "step_percent", hw_step_percent_, 1);
                }
                return true;
            }
        }
        if (step_dropdown_menu_rect_.width() > 0.0f && rect_contains(step_dropdown_menu_rect_, x, y)) {
            return true;
        }
        step_dropdown_open_ = false;
        return true;
    }

    auto& audio = services::AudioService::instance();

    // 2. Output / Input SegmentedControl Tabs
    if (rect_contains(rect_tab_output_, x, y)) {
        if (active_tab_ != 0) {
            active_tab_ = 0;
            scroll_y_ = 0.0f;
            audio.set_input_monitor_enabled(false);
        }
        return true;
    }
    if (rect_contains(rect_tab_input_, x, y)) {
        if (active_tab_ != 1) {
            active_tab_ = 1;
            scroll_y_ = 0.0f;
            audio.set_input_monitor_enabled(true);
        }
        return true;
    }

    // 3. Device selection rows
    for (const auto& hit : device_hits_) {
        if (rect_contains(hit.rect, x, y)) {
            if (active_tab_ == 1) {
                audio.set_input_device(hit.dev_name, hit.port_name);
                audio.set_input_monitor_enabled(true);
            } else {
                audio.set_output_device(hit.dev_name, hit.port_name);
            }
            return true;
        }
    }

    // 4. Output controls
    if (active_tab_ == 0) {
        if (rect_output_mute_.width() > 0.0f && rect_contains(rect_output_mute_, x, y)) {
            audio.toggle_muted();
            output_muted_ = audio.is_muted();
            return true;
        }
        if (rect_output_high_.width() > 0.0f && rect_contains(rect_output_high_, x, y)) {
            if (output_muted_) {
                output_muted_ = false;
                audio.set_muted(false);
            }
            output_volume_ = std::min(allow_boost_ ? 150 : 100, output_volume_ + 10);
            audio.set_volume(output_volume_);
            return true;
        }
        if (rect_output_slider_.width() > 0.0f && rect_contains(rect_output_slider_, x, y)) {
            dragging_output_vol_ = true;
            apply_output_slider(x);
            return true;
        }
        if (rect_balance_slider_.width() > 0.0f && rect_contains(rect_balance_slider_, x, y)) {
            dragging_balance_ = true;
            apply_balance_slider(x);
            return true;
        }
        if (rect_balance_left_.width() > 0.0f && rect_contains(rect_balance_left_, x, y)) {
            balance_ = (balance_ < -0.95f) ? 0.0f : -1.0f;
            audio.set_balance(balance_);
            return true;
        }
        if (rect_balance_right_.width() > 0.0f && rect_contains(rect_balance_right_, x, y)) {
            balance_ = (balance_ > 0.95f) ? 0.0f : 1.0f;
            audio.set_balance(balance_);
            return true;
        }

        for (const auto& app_hit : app_stream_hits_) {
            if (rect_contains(app_hit.mute_rect, x, y)) {
                audio.set_app_muted(app_hit.index, !app_hit.muted);
                return true;
            }
            if (rect_contains(app_hit.slider_rect, x, y)) {
                dragging_app_vol_ = true;
                dragging_app_index_ = app_hit.index;
                dragging_app_channels_ = app_hit.channels;
                dragging_app_rect_ = app_hit.slider_rect;
                if (app_hit.muted) audio.set_app_muted(app_hit.index, false);
                apply_app_slider(x);
                return true;
            }
        }

        if (rect_boost_toggle_.width() > 0.0f && rect_contains(rect_boost_toggle_, x, y)) {
            allow_boost_ = !allow_boost_;
            services::AsgardConfigService::instance().set_keys("audio", {
                {"allow_boost", allow_boost_ ? "true" : "false"},
                {"max_volume_percent", allow_boost_ ? "150.0" : "100.0"}
            });
            if (!allow_boost_ && output_volume_ > 100) {
                output_volume_ = 100;
                audio.set_volume(100);
            }
            return true;
        }
        if (rect_vis_toggle_.width() > 0.0f && rect_contains(rect_vis_toggle_, x, y)) {
            visualizer_enabled_ = !visualizer_enabled_;
            services::ConfigService::instance().set_audio_visualizer(visualizer_enabled_);
            return true;
        }
        if (rect_hw_audio_tog_.width() > 0.0f && rect_contains(rect_hw_audio_tog_, x, y)) {
            hw_audio_enabled_ = !hw_audio_enabled_;
            services::AsgardConfigService::instance().set_bool("audio", "enabled", hw_audio_enabled_);
            return true;
        }
        if (rect_dd_hw_step_.width() > 0.0f && rect_contains(rect_dd_hw_step_, x, y)) {
            step_dropdown_open_ = !step_dropdown_open_;
            step_dropdown_scroll_ = 0.0f;
            return true;
        }
        if (rect_hw_unmute_tog_.width() > 0.0f && rect_contains(rect_hw_unmute_tog_, x, y)) {
            hw_unmute_on_change_ = !hw_unmute_on_change_;
            services::AsgardConfigService::instance().set_bool("audio", "unmute_on_volume_change", hw_unmute_on_change_);
            return true;
        }
        for (const auto& [br, bval] : rects_audio_backend_) {
            if (rect_contains(br, x, y)) {
                hw_audio_backend_ = bval;
                services::AsgardConfigService::instance().set_key("audio", "backend", bval);
                return true;
            }
        }
    } else {
        // 5. Input controls
        if (rect_input_slider_.width() > 0.0f && rect_contains(rect_input_slider_, x, y)) {
            dragging_input_vol_ = true;
            apply_input_slider(x);
            return true;
        }
    }

    return false;
}

void SoundView::handle_pointer_move(float x, float y) {
    mouse_x_ = x;
    mouse_y_ = y;

    if (dragging_output_vol_) {
        apply_output_slider(x);
    } else if (dragging_balance_) {
        apply_balance_slider(x);
    } else if (dragging_input_vol_) {
        apply_input_slider(x);
    } else if (dragging_app_vol_) {
        apply_app_slider(x);
    }
}

void SoundView::handle_pointer_up(float /*x*/, float /*y*/) {
    dragging_output_vol_ = false;
    dragging_balance_ = false;
    dragging_input_vol_ = false;
    dragging_app_vol_ = false;
}

bool SoundView::handle_scroll(float x, float y, float dy) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) {
        return false;
    }
    if (step_dropdown_open_) {
        step_dropdown_open_ = false;
    }
    if (max_scroll_ <= 0.0f) return false;
    float step = (std::abs(dy) > 10.0f) ? (dy * 2.5f) : (dy * 36.0f);
    scroll_y_ = std::clamp(scroll_y_ - step, 0.0f, max_scroll_);
    return true;
}

} // namespace settings
