#pragma once
/// @file sound_view.hpp
/// @brief 1:1 VAXP Sound Settings view: Output/Input segmented tabs, DeviceRow list with
///        trailing checkmark, half-width SliderRows (Output volume, Balance with Left/Right ticks,
///        Input volume, 15-dot live Input level meter), plus Per-App mixer and Audio Options.

#include "settings/views/view_base.hpp"
#include "settings/services/audio_service.hpp"
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace settings {

class SoundView : public ISettingView {
public:
    SoundView();
    ~SoundView() override;

    void update(float dt) override;
    void render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) override;
    bool handle_pointer_down(float x, float y) override;
    void handle_pointer_move(float x, float y) override;
    void handle_pointer_up(float x, float y) override;
    bool handle_scroll(float x, float y, float dy) override;
    [[nodiscard]] std::string get_status_badge() const override;

private:
    struct DeviceHit {
        nisaba::Rect rect;
        std::string dev_name;
        std::string port_name;
    };

    struct AppStreamHit {
        uint32_t index{0};
        uint8_t channels{2};
        bool muted{false};
        nisaba::Rect mute_rect;
        nisaba::Rect slider_rect;
    };

    void apply_output_slider(float x);
    void apply_balance_slider(float x);
    void apply_input_slider(float x);
    void apply_app_slider(float x);

    // VAXP Output / Input SegmentedControl tab (0 = Output, 1 = Input)
    int active_tab_{0};

    int output_volume_{50};       // 0..150
    bool output_muted_{false};
    float balance_{0.0f};         // -1.0..1.0
    bool allow_boost_{false};     // 100% vs 150% max output

    int input_volume_{80};        // 0..100
    bool input_muted_{false};
    float smoothed_input_level_{0.0f};

    bool visualizer_enabled_{true};
    bool hw_audio_enabled_{true};
    std::string hw_audio_backend_{"auto"};
    float hw_step_percent_{5.0f};
    bool hw_unmute_on_change_{true};

    // Dropdown state for Volume Key Step
    bool step_dropdown_open_{false};
    float step_dropdown_scroll_{0.0f};
    float step_dropdown_max_scroll_{0.0f};
    nisaba::Rect step_dropdown_menu_rect_{};
    std::vector<std::pair<nisaba::Rect, int>> step_dropdown_items_;
    std::vector<float> hw_step_options_{2.0f, 5.0f, 10.0f};

    // Drag states
    bool dragging_output_vol_{false};
    bool dragging_balance_{false};
    bool dragging_input_vol_{false};
    bool dragging_app_vol_{false};
    uint32_t dragging_app_index_{0};
    uint8_t dragging_app_channels_{2};
    nisaba::Rect dragging_app_rect_{};

    // Scroll state
    float scroll_y_{0.0f};
    float max_scroll_{0.0f};
    nisaba::Rect last_content_rect_{};

    float mouse_x_{-1.0f};
    float mouse_y_{-1.0f};

    // Hit-test geometries
    nisaba::Rect rect_tab_output_{};
    nisaba::Rect rect_tab_input_{};

    nisaba::Rect rect_output_mute_{};
    nisaba::Rect rect_output_high_{};
    nisaba::Rect rect_output_slider_{};
    nisaba::Rect rect_balance_slider_{};
    nisaba::Rect rect_balance_left_{};
    nisaba::Rect rect_balance_right_{};

    nisaba::Rect rect_input_slider_{};

    nisaba::Rect rect_boost_toggle_{};
    nisaba::Rect rect_vis_toggle_{};
    nisaba::Rect rect_hw_audio_tog_{};
    nisaba::Rect rect_dd_hw_step_{};
    nisaba::Rect rect_hw_unmute_tog_{};
    std::vector<std::pair<nisaba::Rect, std::string>> rects_audio_backend_;

    std::vector<DeviceHit> device_hits_;
    std::vector<AppStreamHit> app_stream_hits_;
};

} // namespace settings
