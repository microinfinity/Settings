#pragma once
/// @file vector_icons.hpp
/// @brief GPU Vector Icons for Obsidian Settings.

#include "nisaba/gpu/gpu_canvas.hpp"
#include "nisaba/canvas/paint.hpp"
#include "nisaba/path/path_builder.hpp"
#include "nisaba/math/rect.hpp"
#include "settings/theme.hpp"
#include <cmath>

namespace settings {

class VectorIcons {
public:
    static void draw_wifi(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        nisaba::Stroke st;
        st.width = std::max(1.3f, r * 0.19f);
        st.line_cap = nisaba::LineCap::Round;

        float base_y = cy + r * 0.52f;
        // Center dot
        canvas.fill_circle(cx, base_y, std::max(1.2f, r * 0.16f), p);

        // 3 concentric VAXP Wi-Fi arcs
        auto draw_arc = [&](float rad) {
            nisaba::PathBuilder pb;
            float dx = rad * 0.72f;
            float dy = rad * 0.68f;
            pb.move_to(cx - dx, base_y - dy);
            pb.cubic_to(cx - dx * 0.42f, base_y - rad * 1.15f,
                        cx + dx * 0.42f, base_y - rad * 1.15f,
                        cx + dx, base_y - dy);
            if (auto path = pb.finish()) {
                canvas.stroke_path(*path, p, st);
            }
        };
        draw_arc(r * 0.56f);
        draw_arc(r * 0.96f);
        draw_arc(r * 1.36f);
    }

    static void draw_bluetooth(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        nisaba::Stroke st;
        st.width = 1.6f;
        st.line_cap = nisaba::LineCap::Round;
        st.line_join = nisaba::LineJoin::Round;

        nisaba::PathBuilder pb;
        pb.move_to(cx - r * 0.45f, cy + r * 0.45f);
        pb.line_to(cx + r * 0.5f, cy - r * 0.45f);
        pb.line_to(cx, cy - r);
        pb.line_to(cx, cy + r);
        pb.line_to(cx + r * 0.5f, cy + r * 0.45f);
        pb.line_to(cx - r * 0.45f, cy - r * 0.45f);

        if (auto path = pb.finish()) {
            canvas.stroke_path(*path, p, st);
        }
    }

    static void draw_ethernet(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        nisaba::Stroke st;
        st.width = 1.5f;
        auto body = *nisaba::Rect::from_xywh(cx - r * 0.8f, cy - r * 0.7f, r * 1.6f, r * 1.2f);
        canvas.stroke_round_rect(body, 2.0f, 2.0f, p, st);
        // Small connector pins
        canvas.stroke_line(cx - r * 0.4f, cy - r * 0.7f, cx - r * 0.4f, cy - r * 0.3f, p, st);
        canvas.stroke_line(cx, cy - r * 0.7f, cx, cy - r * 0.3f, p, st);
        canvas.stroke_line(cx + r * 0.4f, cy - r * 0.7f, cx + r * 0.4f, cy - r * 0.3f, p, st);
        canvas.stroke_line(cx, cy + r * 0.5f, cx, cy + r * 0.9f, p, st);
    }

    static void draw_display(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        nisaba::Stroke st;
        st.width = 1.5f;
        auto screen = *nisaba::Rect::from_xywh(cx - r * 0.9f, cy - r * 0.8f, r * 1.8f, r * 1.2f);
        canvas.stroke_round_rect(screen, 2.5f, 2.5f, p, st);
        canvas.stroke_line(cx, cy + r * 0.4f, cx, cy + r * 0.8f, p, st);
        canvas.stroke_line(cx - r * 0.5f, cy + r * 0.8f, cx + r * 0.5f, cy + r * 0.8f, p, st);
    }

    static void draw_sound(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        nisaba::Stroke st;
        st.width = 1.4f;

        nisaba::PathBuilder pb;
        pb.move_to(cx - r * 0.6f, cy - r * 0.3f);
        pb.line_to(cx - r * 0.25f, cy - r * 0.3f);
        pb.line_to(cx + r * 0.2f, cy - r * 0.65f);
        pb.line_to(cx + r * 0.2f, cy + r * 0.65f);
        pb.line_to(cx - r * 0.25f, cy + r * 0.3f);
        pb.line_to(cx - r * 0.6f, cy + r * 0.3f);
        pb.close();

        if (auto path = pb.finish()) {
            canvas.fill_path(*path, p);
        }

        nisaba::PathBuilder wb;
        wb.move_to(cx + r * 0.45f, cy - r * 0.4f);
        wb.cubic_to(cx + r * 0.75f, cy - r * 0.2f, cx + r * 0.75f, cy + r * 0.2f, cx + r * 0.45f, cy + r * 0.4f);
        if (auto wp = wb.finish()) {
            canvas.stroke_path(*wp, p, st);
        }
    }

    static void draw_sound_state(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col, bool muted) {
        if (!muted) {
            draw_sound(canvas, cx, cy, r, col);
            return;
        }
        nisaba::Paint p(col);
        nisaba::Stroke st;
        st.width = 1.5f;
        st.line_cap = nisaba::LineCap::Round;

        nisaba::PathBuilder pb;
        pb.move_to(cx - r * 0.65f, cy - r * 0.3f);
        pb.line_to(cx - r * 0.3f, cy - r * 0.3f);
        pb.line_to(cx + r * 0.12f, cy - r * 0.65f);
        pb.line_to(cx + r * 0.12f, cy + r * 0.65f);
        pb.line_to(cx - r * 0.3f, cy + r * 0.3f);
        pb.line_to(cx - r * 0.65f, cy + r * 0.3f);
        pb.close();
        if (auto path = pb.finish()) {
            canvas.fill_path(*path, p);
        }

        // Mute X glyph on the right
        float x0 = cx + r * 0.32f;
        float x1 = cx + r * 0.78f;
        float y0 = cy - r * 0.26f;
        float y1 = cy + r * 0.26f;
        canvas.stroke_line(x0, y0, x1, y1, p, st);
        canvas.stroke_line(x1, y0, x0, y1, p, st);
    }

    static void draw_mic(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col, bool muted = false) {
        nisaba::Paint p(col);
        nisaba::Stroke st;
        st.width = 1.5f;
        st.line_cap = nisaba::LineCap::Round;

        // Capsule
        float cap_w = r * 0.62f;
        float cap_h = r * 1.05f;
        auto cap = *nisaba::Rect::from_xywh(cx - cap_w * 0.5f, cy - r * 0.85f, cap_w, cap_h);
        canvas.fill_round_rect(cap, cap_w * 0.5f, cap_w * 0.5f, p);

        // Cradle arc
        nisaba::PathBuilder arc;
        arc.move_to(cx - r * 0.58f, cy - r * 0.12f);
        arc.cubic_to(cx - r * 0.58f, cy + r * 0.55f, cx + r * 0.58f, cy + r * 0.55f, cx + r * 0.58f, cy - r * 0.12f);
        if (auto ap = arc.finish()) {
            canvas.stroke_path(*ap, p, st);
        }

        // Stand
        canvas.stroke_line(cx, cy + r * 0.38f, cx, cy + r * 0.82f, p, st);
        canvas.stroke_line(cx - r * 0.38f, cy + r * 0.82f, cx + r * 0.38f, cy + r * 0.82f, p, st);

        if (muted) {
            nisaba::Stroke slash_st;
            slash_st.width = 1.8f;
            slash_st.line_cap = nisaba::LineCap::Round;
            canvas.stroke_line(cx - r * 0.78f, cy - r * 0.75f, cx + r * 0.78f, cy + r * 0.75f, p, slash_st);
        }
    }

    static void draw_mouse(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        nisaba::Stroke st;
        st.width = 1.5f;
        auto body = *nisaba::Rect::from_xywh(cx - r * 0.55f, cy - r * 0.9f, r * 1.1f, r * 1.8f);
        canvas.stroke_round_rect(body, r * 0.55f, r * 0.55f, p, st);
        canvas.stroke_line(cx, cy - r * 0.6f, cx, cy - r * 0.2f, p, st);
    }

    static void draw_keyboard(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        nisaba::Stroke st;
        st.width = 1.5f;
        auto frame = *nisaba::Rect::from_xywh(cx - r * 0.95f, cy - r * 0.65f, r * 1.9f, r * 1.3f);
        canvas.stroke_round_rect(frame, 3.0f, 3.0f, p, st);
        canvas.fill_circle(cx - r * 0.5f, cy - r * 0.25f, 1.4f, p);
        canvas.fill_circle(cx, cy - r * 0.25f, 1.4f, p);
        canvas.fill_circle(cx + r * 0.5f, cy - r * 0.25f, 1.4f, p);
        canvas.stroke_line(cx - r * 0.5f, cy + r * 0.25f, cx + r * 0.5f, cy + r * 0.25f, p, st);
    }

    static void draw_system(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        nisaba::Stroke st;
        st.width = 1.5f;
        auto chip = *nisaba::Rect::from_xywh(cx - r * 0.6f, cy - r * 0.6f, r * 1.2f, r * 1.2f);
        canvas.stroke_round_rect(chip, 2.0f, 2.0f, p, st);
        canvas.fill_rect(*nisaba::Rect::from_xywh(cx - r * 0.25f, cy - r * 0.25f, r * 0.5f, r * 0.5f), p);
        canvas.stroke_line(cx - r * 0.35f, cy - r * 0.9f, cx - r * 0.35f, cy - r * 0.6f, p, st);
        canvas.stroke_line(cx + r * 0.35f, cy - r * 0.9f, cx + r * 0.35f, cy - r * 0.6f, p, st);
        canvas.stroke_line(cx - r * 0.35f, cy + r * 0.6f, cx - r * 0.35f, cy + r * 0.9f, p, st);
        canvas.stroke_line(cx + r * 0.35f, cy + r * 0.6f, cx + r * 0.35f, cy + r * 0.9f, p, st);
        canvas.stroke_line(cx - r * 0.9f, cy - r * 0.35f, cx - r * 0.6f, cy - r * 0.35f, p, st);
        canvas.stroke_line(cx - r * 0.9f, cy + r * 0.35f, cx - r * 0.6f, cy + r * 0.35f, p, st);
        canvas.stroke_line(cx + r * 0.6f, cy - r * 0.35f, cx + r * 0.9f, cy - r * 0.35f, p, st);
        canvas.stroke_line(cx + r * 0.6f, cy + r * 0.35f, cx + r * 0.9f, cy + r * 0.35f, p, st);
    }

    static void draw_globe(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        nisaba::Stroke st;
        st.width = 1.4f;
        canvas.stroke_circle(cx, cy, r * 0.85f, p, st);
        // Equator
        canvas.stroke_line(cx - r * 0.85f, cy, cx + r * 0.85f, cy, p, st);
        // Meridian oval
        auto mer = *nisaba::Rect::from_xywh(cx - r * 0.42f, cy - r * 0.85f, r * 0.84f, r * 1.7f);
        canvas.stroke_oval(mer, p, st);
    }

    static void draw_obsidian(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        nisaba::Stroke st;
        st.width = 1.4f;
        st.line_join = nisaba::LineJoin::Round;

        nisaba::PathBuilder pb;
        pb.move_to(cx, cy - r * 0.92f);
        pb.line_to(cx + r * 0.72f, cy - r * 0.22f);
        pb.line_to(cx + r * 0.45f, cy + r * 0.88f);
        pb.line_to(cx - r * 0.45f, cy + r * 0.88f);
        pb.line_to(cx - r * 0.72f, cy - r * 0.22f);
        pb.close();
        if (auto path = pb.finish()) {
            canvas.stroke_path(*path, p, st);
        }
        // Inner facet lines
        canvas.stroke_line(cx, cy - r * 0.92f, cx, cy + r * 0.15f, p, st);
        canvas.stroke_line(cx - r * 0.72f, cy - r * 0.22f, cx, cy + r * 0.15f, p, st);
        canvas.stroke_line(cx + r * 0.72f, cy - r * 0.22f, cx, cy + r * 0.15f, p, st);
    }

    static void draw_power(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        auto bat = *nisaba::Rect::from_xywh(cx - r * 0.8f, cy - r * 0.45f, r * 1.4f, r * 0.9f);
        nisaba::Stroke st; st.width = 1.5f;
        canvas.stroke_round_rect(bat, 2.0f, 2.0f, p, st);
        canvas.fill_round_rect(*nisaba::Rect::from_xywh(cx + r * 0.6f, cy - r * 0.2f, r * 0.2f, r * 0.4f), 1.0f, 1.0f, p);
        canvas.fill_round_rect(*nisaba::Rect::from_xywh(cx - r * 0.65f, cy - r * 0.3f, r * 0.85f, r * 0.6f), 1.5f, 1.5f, p);
    }

    static void draw_search(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        nisaba::Stroke st;
        st.width = 1.4f;
        canvas.stroke_circle(cx - r * 0.2f, cy - r * 0.2f, r * 0.55f, p, st);
        canvas.stroke_line(cx + r * 0.2f, cy + r * 0.2f, cx + r * 0.75f, cy + r * 0.75f, p, st);
    }

    static void draw_toggle(nisaba::gpu::GpuCanvas& canvas, float x, float y, bool active, const Palette& pal, float s = 1.0f) {
        float w = 38.0f * s;
        float h = 22.0f * s;
        float r = h * 0.5f;
        auto rect = *nisaba::Rect::from_xywh(x, y, w, h);

        auto bg_u8 = pal.win_bg.to_color_u8();
        bool dark = (static_cast<int>(bg_u8.r) + static_cast<int>(bg_u8.g) + static_cast<int>(bg_u8.b)) < 384;
        nisaba::Color track_col = active
            ? pal.mint
            : (dark ? nisaba::Color::from_rgba8(255, 255, 255, 42)
                    : nisaba::Color::from_rgba8(120, 120, 128, 56));
        canvas.fill_round_rect(rect, r, r, nisaba::Paint(track_col));

        float knob_r = r - 2.0f * s;
        float knob_x = active ? (x + w - r) : (x + r);
        float knob_y = y + r;
        canvas.fill_circle(knob_x, knob_y + 0.8f * s, knob_r + 0.4f * s,
                           nisaba::Paint(nisaba::Color::from_rgba8(0, 0, 0, 48)));
        canvas.fill_circle(knob_x, knob_y, knob_r, nisaba::Paint(nisaba::Color::WHITE));
    }

    static void draw_pill_slider(nisaba::gpu::GpuCanvas& canvas, float x, float y, float w, float h, float progress, const Palette& pal) {
        progress = std::clamp(progress, 0.0f, 1.0f);
        float cy = y + h * 0.5f;
        float trk_h = std::max(3.5f, h * 0.26f);
        float trk_r = trk_h * 0.5f;
        float knob_r = std::max(6.5f, h * 0.5f);

        auto bg_u8 = pal.win_bg.to_color_u8();
        bool dark = (static_cast<int>(bg_u8.r) + static_cast<int>(bg_u8.g) + static_cast<int>(bg_u8.b)) < 384;
        nisaba::Color trk_col = dark
            ? nisaba::Color::from_rgba8(255, 255, 255, 26)
            : nisaba::Color::from_rgba8(0, 0, 0, 22);
        canvas.fill_round_rect(*nisaba::Rect::from_xywh(x, cy - trk_r, w, trk_h), trk_r, trk_r, nisaba::Paint(trk_col));

        float usable_w = std::max(1.0f, w - knob_r * 2.0f);
        float knob_x = x + knob_r + usable_w * progress;
        float fill_w = std::max(trk_h, knob_x - x);
        canvas.fill_round_rect(*nisaba::Rect::from_xywh(x, cy - trk_r, fill_w, trk_h), trk_r, trk_r, nisaba::Paint(pal.mint));

        canvas.fill_circle(knob_x, cy + 1.0f, knob_r + 0.4f, nisaba::Paint(nisaba::Color::from_rgba8(0, 0, 0, 50)));
        canvas.fill_circle(knob_x, cy, knob_r, nisaba::Paint(nisaba::Color::WHITE));
        canvas.stroke_circle(knob_x, cy, knob_r, nisaba::Paint(nisaba::Color::from_rgba8(0, 0, 0, 38)), nisaba::Stroke{0.8f});
    }

    static void draw_bolt(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        // Stylized lightning bolt
        canvas.stroke_line(cx - r * 0.1f, cy - r * 0.8f, cx - r * 0.5f, cy + r * 0.05f, p, nisaba::Stroke{1.6f});
        canvas.stroke_line(cx - r * 0.5f, cy + r * 0.05f, cx + r * 0.05f, cy + r * 0.05f, p, nisaba::Stroke{1.6f});
        canvas.stroke_line(cx + r * 0.05f, cy + r * 0.05f, cx - r * 0.2f, cy + r * 0.8f, p, nisaba::Stroke{1.6f});
    }

    static void draw_lock(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        nisaba::Stroke st{1.5f};
        // Shackle
        canvas.stroke_round_rect(*nisaba::Rect::from_xywh(cx - r * 0.45f, cy - r * 0.85f, r * 0.9f, r * 0.85f), r * 0.45f, r * 0.45f, p, st);
        // Body
        canvas.fill_round_rect(*nisaba::Rect::from_xywh(cx - r * 0.65f, cy - r * 0.15f, r * 1.3f, r * 0.95f), 2.5f, 2.5f, p);
        // Keyhole
        nisaba::Paint hole(nisaba::Color::from_rgba8(20, 20, 20, 240));
        canvas.fill_circle(cx, cy + r * 0.2f, r * 0.18f, hole);
        canvas.fill_round_rect(*nisaba::Rect::from_xywh(cx - r * 0.08f, cy + r * 0.2f, r * 0.16f, r * 0.35f), 1.0f, 1.0f, hole);
    }

    static void draw_sleep(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        nisaba::Stroke st{1.5f};
        // Stylized crescent moon
        canvas.stroke_circle(cx - r * 0.2f, cy, r * 0.7f, p, st);
        nisaba::Paint mask(nisaba::Color::from_rgba8(20, 20, 20, 255));
        canvas.fill_circle(cx + r * 0.15f, cy - r * 0.2f, r * 0.65f, mask);
        // Small z letters
        canvas.draw_text(cx + r * 0.4f, cy - r * 0.3f, "z", p, r * 0.6f, "sans");
        canvas.draw_text(cx + r * 0.75f, cy - r * 0.65f, "Z", p, r * 0.75f, "sans");
    }

    static void draw_restart(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        nisaba::Stroke st{1.5f};
        // Arc of arrow circle
        canvas.stroke_circle(cx, cy, r * 0.7f, p, st);
        // Arrow head
        canvas.stroke_line(cx + r * 0.7f, cy, cx + r * 0.35f, cy - r * 0.35f, p, st);
        canvas.stroke_line(cx + r * 0.7f, cy, cx + r * 1.05f, cy - r * 0.35f, p, st);
    }

    static void draw_power_off(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        nisaba::Stroke st{1.6f};
        // Outer arc
        canvas.stroke_circle(cx, cy + r * 0.1f, r * 0.65f, p, st);
        // Mask top slot
        nisaba::Paint mask(nisaba::Color::from_rgba8(20, 20, 20, 255));
        canvas.fill_rect(*nisaba::Rect::from_xywh(cx - r * 0.35f, cy - r * 0.7f, r * 0.7f, r * 0.45f), mask);
        // Vertical pin
        canvas.stroke_line(cx, cy - r * 0.65f, cx, cy + r * 0.05f, p, st);
    }

    static void draw_logout(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        nisaba::Stroke st{1.5f};
        // Door bracket
        canvas.stroke_line(cx + r * 0.1f, cy - r * 0.7f, cx - r * 0.65f, cy - r * 0.7f, p, st);
        canvas.stroke_line(cx - r * 0.65f, cy - r * 0.7f, cx - r * 0.65f, cy + r * 0.7f, p, st);
        canvas.stroke_line(cx - r * 0.65f, cy + r * 0.7f, cx + r * 0.1f, cy + r * 0.7f, p, st);
        // Arrow pointing right
        canvas.stroke_line(cx - r * 0.2f, cy, cx + r * 0.75f, cy, p, st);
        canvas.stroke_line(cx + r * 0.45f, cy - r * 0.3f, cx + r * 0.75f, cy, p, st);
        canvas.stroke_line(cx + r * 0.45f, cy + r * 0.3f, cx + r * 0.75f, cy, p, st);
    }

    static void draw_windows(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        nisaba::Stroke st{1.45f};
        float gap = r * 0.16f;
        float w_left = r * 0.72f;
        float w_right = r * 0.72f;
        float h_full = r * 1.50f;
        float h_half = (h_full - gap) * 0.5f;
        float x0 = cx - (w_left + gap + w_right) * 0.5f;
        float y0 = cy - h_full * 0.5f;
        // Master left tile
        canvas.stroke_round_rect(*nisaba::Rect::from_xywh(x0, y0, w_left, h_full), r * 0.18f, r * 0.18f, p, st);
        // Right top tile
        canvas.stroke_round_rect(*nisaba::Rect::from_xywh(x0 + w_left + gap, y0, w_right, h_half), r * 0.18f, r * 0.18f, p, st);
        // Right bottom tile
        canvas.stroke_round_rect(*nisaba::Rect::from_xywh(x0 + w_left + gap, y0 + h_half + gap, w_right, h_half), r * 0.18f, r * 0.18f, p, st);
    }

    static void draw_effects(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        nisaba::Stroke st{1.45f};
        // Primary 4-point sparkle
        float sx = cx - r * 0.12f;
        float sy = cy + r * 0.08f;
        float arm = r * 0.72f;
        float mid = r * 0.22f;
        canvas.stroke_line(sx, sy - arm, sx + mid, sy - mid, p, st);
        canvas.stroke_line(sx + mid, sy - mid, sx + arm, sy, p, st);
        canvas.stroke_line(sx + arm, sy, sx + mid, sy + mid, p, st);
        canvas.stroke_line(sx + mid, sy + mid, sx, sy + arm, p, st);
        canvas.stroke_line(sx, sy + arm, sx - mid, sy + mid, p, st);
        canvas.stroke_line(sx - mid, sy + mid, sx - arm, sy, p, st);
        canvas.stroke_line(sx - arm, sy, sx - mid, sy - mid, p, st);
        canvas.stroke_line(sx - mid, sy - mid, sx, sy - arm, p, st);
        // Secondary small star top-right
        float tx = cx + r * 0.55f;
        float ty = cy - r * 0.52f;
        float tr = r * 0.28f;
        canvas.stroke_line(tx, ty - tr, tx, ty + tr, p, st);
        canvas.stroke_line(tx - tr, ty, tx + tr, ty, p, st);
    }

    static void draw_camera(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        nisaba::Stroke st{1.4f};
        float bw = r * 1.75f;
        float bh = r * 1.22f;
        float bx = cx - bw * 0.5f;
        float by = cy - bh * 0.42f;
        canvas.stroke_round_rect(*nisaba::Rect::from_xywh(bx, by, bw, bh), r * 0.25f, r * 0.25f, p, st);
        // Top viewfinder bump
        float vw = r * 0.68f;
        float vh = r * 0.26f;
        canvas.fill_round_rect(*nisaba::Rect::from_xywh(cx - vw * 0.5f, by - vh * 0.85f, vw, vh), r * 0.12f, r * 0.12f, p);
        // Center lens ring
        canvas.stroke_circle(cx, by + bh * 0.52f, r * 0.34f, p, st);
    }

    static void draw_gear(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        nisaba::Stroke st{1.45f};
        st.line_cap = nisaba::LineCap::Round;
        canvas.stroke_circle(cx, cy, r * 0.50f, p, st);
        canvas.fill_circle(cx, cy, r * 0.16f, p);
        for (int i = 0; i < 8; ++i) {
            float a = static_cast<float>(i) * 0.78539816f;
            float ca = std::cos(a), sa = std::sin(a);
            canvas.stroke_line(cx + ca * r * 0.62f, cy + sa * r * 0.62f,
                               cx + ca * r * 0.90f, cy + sa * r * 0.90f, p, st);
        }
    }

    static void draw_vpn_shield(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        nisaba::Stroke st{1.45f};
        st.line_cap = nisaba::LineCap::Round;
        st.line_join = nisaba::LineJoin::Round;
        nisaba::PathBuilder pb;
        pb.move_to(cx, cy - r * 0.85f);
        pb.line_to(cx + r * 0.72f, cy - r * 0.50f);
        pb.line_to(cx + r * 0.62f, cy + r * 0.25f);
        pb.line_to(cx, cy + r * 0.88f);
        pb.line_to(cx - r * 0.62f, cy + r * 0.25f);
        pb.line_to(cx - r * 0.72f, cy - r * 0.50f);
        pb.close();
        if (auto path = pb.finish()) canvas.stroke_path(*path, p, st);
        canvas.fill_circle(cx, cy - r * 0.08f, r * 0.18f, p);
        canvas.stroke_line(cx, cy + r * 0.08f, cx, cy + r * 0.36f, p, st);
    }

    static void draw_proxy(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        nisaba::Stroke st{1.45f};
        st.line_cap = nisaba::LineCap::Round;
        // Top arrow right
        canvas.stroke_line(cx - r * 0.68f, cy - r * 0.32f, cx + r * 0.68f, cy - r * 0.32f, p, st);
        canvas.stroke_line(cx + r * 0.36f, cy - r * 0.62f, cx + r * 0.68f, cy - r * 0.32f, p, st);
        canvas.stroke_line(cx + r * 0.36f, cy - r * 0.02f, cx + r * 0.68f, cy - r * 0.32f, p, st);
        // Bottom arrow left
        canvas.stroke_line(cx + r * 0.68f, cy + r * 0.34f, cx - r * 0.68f, cy + r * 0.34f, p, st);
        canvas.stroke_line(cx - r * 0.36f, cy + r * 0.04f, cx - r * 0.68f, cy + r * 0.34f, p, st);
        canvas.stroke_line(cx - r * 0.36f, cy + r * 0.64f, cx - r * 0.68f, cy + r * 0.34f, p, st);
    }

    static void draw_hotspot(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        nisaba::Stroke st{1.4f};
        st.line_cap = nisaba::LineCap::Round;
        canvas.fill_circle(cx, cy, r * 0.20f, p);
        // Inner & outer concentric rings
        canvas.stroke_circle(cx, cy, r * 0.52f, p, st);
        canvas.stroke_circle(cx, cy, r * 0.85f, p, st);
    }

    static void draw_apps_grid(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        float sz = r * 0.58f;
        float gap = r * 0.24f;
        float x0 = cx - sz - gap * 0.5f;
        float y0 = cy - sz - gap * 0.5f;
        float rad = r * 0.16f;
        canvas.fill_round_rect(*nisaba::Rect::from_xywh(x0, y0, sz, sz), rad, rad, p);
        canvas.fill_round_rect(*nisaba::Rect::from_xywh(x0 + sz + gap, y0, sz, sz), rad, rad, p);
        canvas.fill_round_rect(*nisaba::Rect::from_xywh(x0, y0 + sz + gap, sz, sz), rad, rad, p);
        canvas.fill_round_rect(*nisaba::Rect::from_xywh(x0 + sz + gap, y0 + sz + gap, sz, sz), rad, rad, p);
    }

    static void draw_update_arrows(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        nisaba::Stroke st{1.45f};
        st.line_cap = nisaba::LineCap::Round;
        st.line_join = nisaba::LineJoin::Round;
        canvas.stroke_circle(cx, cy, r * 0.68f, p, st);
        // Upward arrow inside
        canvas.stroke_line(cx, cy + r * 0.34f, cx, cy - r * 0.34f, p, st);
        canvas.stroke_line(cx - r * 0.28f, cy - r * 0.08f, cx, cy - r * 0.34f, p, st);
        canvas.stroke_line(cx + r * 0.28f, cy - r * 0.08f, cx, cy - r * 0.34f, p, st);
    }

    static void draw_clock(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        nisaba::Stroke st{1.45f};
        st.line_cap = nisaba::LineCap::Round;
        canvas.stroke_circle(cx, cy, r * 0.78f, p, st);
        canvas.stroke_line(cx, cy, cx, cy - r * 0.44f, p, st);
        canvas.stroke_line(cx, cy, cx + r * 0.36f, cy + r * 0.16f, p, st);
    }

    static void draw_document(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float r, nisaba::Color col) {
        nisaba::Paint p(col);
        nisaba::Stroke st{1.4f};
        st.line_cap = nisaba::LineCap::Round;
        auto box = *nisaba::Rect::from_xywh(cx - r * 0.62f, cy - r * 0.78f, r * 1.24f, r * 1.56f);
        canvas.stroke_round_rect(box, r * 0.18f, r * 0.18f, p, st);
        canvas.stroke_line(cx - r * 0.32f, cy - r * 0.26f, cx + r * 0.32f, cy - r * 0.26f, p, st);
        canvas.stroke_line(cx - r * 0.32f, cy + r * 0.08f, cx + r * 0.32f, cy + r * 0.08f, p, st);
        canvas.stroke_line(cx - r * 0.32f, cy + r * 0.42f, cx + r * 0.12f, cy + r * 0.42f, p, st);
    }
};

} // namespace settings
