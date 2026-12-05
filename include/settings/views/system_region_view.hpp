#pragma once
/// @file system_region_view.hpp
/// @brief 1:1 VAXP Date & Time, Language & Region view (matches datetimepage.cpp + languagepage.cpp).

#include "settings/views/view_base.hpp"
#include "settings/services/system_prefs_service.hpp"
#include <string>
#include <utility>
#include <vector>

namespace settings {

class SystemRegionView : public ISettingView {
public:
    SystemRegionView();
    ~SystemRegionView() override = default;

    void update(float dt) override;
    void render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) override;
    bool handle_pointer_down(float x, float y) override;
    void handle_pointer_move(float x, float y) override;
    bool handle_scroll(float x, float y, float dy) override;
    [[nodiscard]] std::string get_status_badge() const override;

private:
    enum class DropdownId {
        None,
        TimeZone,
        Language,
        Region
    };

    void sync_manual_fields_from_clock();
    void open_or_toggle_dropdown(DropdownId id, const services::SystemPrefsState& st, float u);
    void apply_dropdown_selection(DropdownId id, int index, const services::SystemPrefsState& st);
    [[nodiscard]] std::vector<std::string> build_timezone_list(const services::SystemPrefsState& st) const;

    bool clock_24h_{true};

    // Manual date/time editor fields (visible only when Auto sync is OFF)
    bool manual_initialized_{false};
    int edit_year_{2026};
    int edit_month_{1};
    int edit_day_{1};
    int edit_hour_{12};
    int edit_min_{0};

    // Open VAXP dropdown state
    DropdownId open_dropdown_{DropdownId::None};
    float dropdown_scroll_y_{0.0f};
    float dropdown_max_scroll_{0.0f};
    nisaba::Rect dropdown_menu_rect_{};
    std::vector<std::pair<nisaba::Rect, int>> dropdown_item_rects_;

    float scroll_y_{0.0f};
    float max_scroll_{0.0f};
    float last_u_{1.0f};
    nisaba::Rect last_content_rect_{};

    float mouse_x_{-1.0f};
    float mouse_y_{-1.0f};

    // Hit-test regions
    nisaba::Rect rect_ntp_toggle_{};
    nisaba::Rect rect_24h_toggle_{};
    nisaba::Rect rect_rtc_toggle_{};
    nisaba::Rect rect_dd_timezone_{};
    nisaba::Rect rect_dd_language_{};
    nisaba::Rect rect_dd_region_{};

    nisaba::Rect rect_year_minus_{}, rect_year_plus_{};
    nisaba::Rect rect_month_minus_{}, rect_month_plus_{};
    nisaba::Rect rect_day_minus_{}, rect_day_plus_{};
    nisaba::Rect rect_hour_minus_{}, rect_hour_plus_{};
    nisaba::Rect rect_min_minus_{}, rect_min_plus_{};
    nisaba::Rect rect_apply_time_{};
};

} // namespace settings
