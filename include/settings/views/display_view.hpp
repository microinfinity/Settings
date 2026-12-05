#pragma once
/// @file display_view.hpp
/// @brief VAXP-style Display Settings: Screen tabs, Brightness slider, Resolution/Refresh/Scale/Rotation dropdowns, and Backlight Keys.

#include "settings/views/view_base.hpp"
#include "settings/services/brightness_service.hpp"
#include "settings/services/output_manager_service.hpp"
#include <string>
#include <utility>
#include <vector>

namespace settings {

class DisplayView : public ISettingView {
public:
    DisplayView();
    ~DisplayView() override = default;

    void update(float dt) override;
    void render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) override;
    bool handle_pointer_down(float x, float y) override;
    void handle_pointer_move(float x, float y) override;
    void handle_pointer_up(float x, float y) override;
    bool handle_scroll(float x, float y, float dy) override;

    [[nodiscard]] std::string get_status_badge() const override;

private:
    enum class DropdownId {
        None,
        Resolution,
        RefreshRate,
        Scale,
        Rotation,
        BrightStep,
        MinBright
    };

    void sync_from_service();
    void open_or_toggle_dropdown(DropdownId id);
    void apply_dropdown_selection(DropdownId id, int index);

    // Active Head state
    std::string selected_head_name_;
    int32_t selected_width_{1920};
    int32_t selected_height_{1080};
    int32_t selected_refresh_mHz_{60000};
    double selected_scale_{1.0};
    services::DisplayTransform selected_transform_{services::DisplayTransform::Normal};

    // Brightness
    float brightness_{0.75f};
    bool dragging_brightness_{false};
    float bright_step_percent_{5.0f};
    float min_brightness_{5.0f};
    bool brightness_keys_enabled_{true};
    std::string brightness_backend_{"auto"};
    bool gamma_fallback_{true};

    // Smooth Page Scrolling
    float scroll_y_{0.0f};
    float target_scroll_y_{0.0f};
    float max_scroll_y_{0.0f};

    // Open VAXP Dropdown Menu state
    DropdownId open_dropdown_{DropdownId::None};
    float dropdown_scroll_y_{0.0f};
    float dropdown_max_scroll_{0.0f};
    nisaba::Rect dropdown_menu_rect_{};
    std::vector<std::pair<nisaba::Rect, int>> dropdown_item_rects_;

    // Cached options
    std::vector<services::DisplayHeadInfo> heads_cache_;
    std::vector<std::pair<int32_t, int32_t>> available_res_;
    std::vector<int32_t> available_hz_;
    int32_t preferred_width_{0};
    int32_t preferred_height_{0};
    int32_t preferred_refresh_mHz_{0};
    nisaba::Rect last_content_rect_{};
    std::vector<double> scale_options_{1.0, 1.25, 1.5, 2.0};
    std::vector<services::DisplayTransform> transform_options_{
        services::DisplayTransform::Normal,
        services::DisplayTransform::Rotate90,
        services::DisplayTransform::Rotate180,
        services::DisplayTransform::Rotate270
    };
    std::vector<float> bright_step_options_{2.0f, 5.0f, 10.0f};
    std::vector<float> min_bright_options_{1.0f, 5.0f, 10.0f, 20.0f};

    // Interactive Hit Rectangles
    nisaba::Rect rect_slider_bright_{};
    nisaba::Rect rect_bright_keys_tog_{};
    nisaba::Rect rect_gamma_tog_{};
    std::vector<std::pair<nisaba::Rect, std::string>> rects_bright_backend_;
    nisaba::Rect rect_dd_res_{};
    nisaba::Rect rect_dd_hz_{};
    nisaba::Rect rect_dd_scale_{};
    nisaba::Rect rect_dd_rot_{};
    nisaba::Rect rect_dd_bright_step_{};
    nisaba::Rect rect_dd_min_bright_{};
    std::vector<std::pair<nisaba::Rect, std::string>> rects_screen_tabs_;

    float mouse_x_{-1.0f};
    float mouse_y_{-1.0f};
};

} // namespace settings
