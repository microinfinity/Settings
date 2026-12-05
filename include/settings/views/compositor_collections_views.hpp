#pragma once
/// @file compositor_collections_views.hpp
/// @brief VAXP-styled settings views for all 10 live Niflheim ControlSocket collections:
///        - ShortcutsView   (bind, mousebind, axisbind, gesturebind)
///        - WindowRulesView (windowrule, tagrule, layerrule)
///        - StartupAppsView (exec-once, exec, env + general.autostart_shell)

#include "settings/views/view_base.hpp"
#include "settings/services/asgard_config_service.hpp"
#include <array>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace settings {

// =============================================================================
// 1. ShortcutsView — Keyboard, Mouse, Wheel & Touchpad Gesture Bindings
// =============================================================================
class ShortcutsView : public ISettingView {
public:
    ShortcutsView();
    ~ShortcutsView() override = default;

    void update(float dt) override;
    void render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) override;
    bool handle_pointer_down(float x, float y) override;
    void handle_pointer_move(float x, float y) override { mouse_x_ = x; mouse_y_ = y; }
    bool handle_scroll(float x, float y, float dy) override;
    bool handle_text_input(std::string_view text) override;
    bool handle_key_down(int key, int mods) override;
    [[nodiscard]] std::string get_status_badge() const override;

private:
    void reload_collection();
    void submit_add();
    [[nodiscard]] const char* current_collection_name() const noexcept;
    std::string* active_field_ptr();

    int active_tab_{0}; // 0=bind, 1=mousebind, 2=axisbind, 3=gesturebind
    std::vector<std::string> items_;
    std::string search_query_;
    bool search_focused_{false};
    float caret_phase_{0.0f};
    float refresh_timer_{0.0f};

    // Add modal state
    bool modal_open_{false};
    int focused_field_{0}; // 0=none, 1=trigger/key, 2=action, 3=arg
    bool mod_super_{true};
    bool mod_shift_{false};
    bool mod_ctrl_{false};
    bool mod_alt_{false};
    bool bind_on_release_{false}; // bindr
    std::string form_key_;
    std::string form_action_{"spawn"};
    std::string form_arg_;
    std::string modal_error_;

    // Hitboxes
    std::vector<nisaba::Rect> rects_tabs_;
    nisaba::Rect rect_search_{};
    nisaba::Rect rect_search_clear_{};
    std::vector<std::pair<nisaba::Rect, int>> delete_hits_;
    nisaba::Rect rect_add_btn_{};

    // Modal hitboxes
    nisaba::Rect rect_modal_card_{};
    std::array<nisaba::Rect, 4> rect_mods_{};
    nisaba::Rect rect_release_tog_{};
    nisaba::Rect rect_f_key_{}, rect_f_action_{}, rect_f_arg_{};
    nisaba::Rect rect_modal_cancel_{}, rect_modal_save_{};

    float scroll_y_{0.0f};
    float max_scroll_{0.0f};
    nisaba::Rect last_content_rect_{};
    float mouse_x_{-1.0f};
    float mouse_y_{-1.0f};
};

// =============================================================================
// 2. WindowRulesView — Window Rules, Tag Rules & Layer Rules
// =============================================================================
class WindowRulesView : public ISettingView {
public:
    WindowRulesView();
    ~WindowRulesView() override = default;

    void update(float dt) override;
    void render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) override;
    bool handle_pointer_down(float x, float y) override;
    void handle_pointer_move(float x, float y) override { mouse_x_ = x; mouse_y_ = y; }
    bool handle_scroll(float x, float y, float dy) override;
    bool handle_text_input(std::string_view text) override;
    bool handle_key_down(int key, int mods) override;
    [[nodiscard]] std::string get_status_badge() const override;

private:
    void reload_collection();
    void submit_add();
    [[nodiscard]] const char* current_collection_name() const noexcept;
    std::string* active_field_ptr();

    int active_tab_{0}; // 0=windowrule, 1=tagrule, 2=layerrule
    std::vector<std::string> items_;
    float caret_phase_{0.0f};
    float refresh_timer_{0.0f};

    bool modal_open_{false};
    int focused_field_{0}; // 1=target, 2=extra/value
    std::string form_target_;
    std::string form_extra_;
    bool flag_floating_{true};
    bool flag_noblur_{false};
    bool flag_noshadow_{false};
    int tag_layout_idx_{0}; // 0=tile, 1=dwindle, 2=scroller, 3=floating
    std::string modal_error_;

    std::vector<nisaba::Rect> rects_tabs_;
    std::vector<std::pair<nisaba::Rect, int>> delete_hits_;
    nisaba::Rect rect_add_btn_{};

    nisaba::Rect rect_modal_card_{};
    nisaba::Rect rect_f_target_{}, rect_f_extra_{};
    nisaba::Rect rect_flag_float_{}, rect_flag_noblur_{}, rect_flag_noshadow_{};
    std::vector<nisaba::Rect> rects_tag_layout_;
    nisaba::Rect rect_modal_cancel_{}, rect_modal_save_{};

    float scroll_y_{0.0f};
    float max_scroll_{0.0f};
    nisaba::Rect last_content_rect_{};
    float mouse_x_{-1.0f};
    float mouse_y_{-1.0f};
};

// =============================================================================
// 3. StartupAppsView — exec-once, exec, env & Autostart Desktop Shell
// =============================================================================
class StartupAppsView : public ISettingView {
public:
    StartupAppsView();
    ~StartupAppsView() override = default;

    void update(float dt) override;
    void render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) override;
    bool handle_pointer_down(float x, float y) override;
    void handle_pointer_move(float x, float y) override { mouse_x_ = x; mouse_y_ = y; }
    bool handle_scroll(float x, float y, float dy) override;
    bool handle_text_input(std::string_view text) override;
    bool handle_key_down(int key, int mods) override;
    [[nodiscard]] std::string get_status_badge() const override;

private:
    void reload_collection();
    void submit_add();
    [[nodiscard]] const char* current_collection_name() const noexcept;
    std::string* active_field_ptr();

    int active_tab_{0}; // 0=exec-once, 1=exec, 2=env
    bool autostart_shell_{true};
    std::vector<std::string> items_;
    float caret_phase_{0.0f};
    float refresh_timer_{0.0f};

    bool modal_open_{false};
    int focused_field_{0}; // 1=cmd/key, 2=env_val
    std::string form_primary_;
    std::string form_secondary_;
    std::string modal_error_;

    nisaba::Rect rect_tog_autostart_{};
    std::vector<nisaba::Rect> rects_tabs_;
    std::vector<std::pair<nisaba::Rect, int>> delete_hits_;
    nisaba::Rect rect_add_btn_{};

    nisaba::Rect rect_modal_card_{};
    nisaba::Rect rect_f_primary_{}, rect_f_secondary_{};
    nisaba::Rect rect_modal_cancel_{}, rect_modal_save_{};

    float scroll_y_{0.0f};
    float max_scroll_{0.0f};
    nisaba::Rect last_content_rect_{};
    float mouse_x_{-1.0f};
    float mouse_y_{-1.0f};
};

} // namespace settings

