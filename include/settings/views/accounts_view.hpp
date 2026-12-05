#pragma once
/// @file accounts_view.hpp
/// @brief 1:1 VAXP Users / Accounts page (matches accountspage.cpp, userrow.cpp,
///        picturedialog.cpp, userdetailsdialog.cpp, and userdialogs.cpp) backed by real
///        Linux system accounts, AccountsService D-Bus, and Nisaba GPU image rendering.

#include "settings/views/view_base.hpp"
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace settings {

struct UserAccountInfo {
    uint32_t uid{0};
    std::string username;
    std::string real_name;
    std::string home_dir;
    std::string shell;
    std::string icon_path;
    bool is_admin{false};
    bool is_logged_in{false};
    nisaba::Color avatar_color{nisaba::Color::from_rgba8(0x33, 0x85, 0xFF, 255)};
};

/// Query real logged-in Linux user summary (used by both AccountsView and the VAXP profile Sidebar card).
[[nodiscard]] UserAccountInfo query_current_user_info();

/// Deterministic VAXP-style avatar color from username.
[[nodiscard]] nisaba::Color account_avatar_color(const std::string& username) noexcept;

/// Invalidate cached GPU avatar texture (empty path clears all).
void invalidate_avatar_cache(const std::string& path = {});

/// Draw crisp circular avatar — renders real GPU-textured picture when `icon_path` is valid,
/// otherwise falls back to VAXP gradient circle with centered uppercase initial(s).
void draw_user_avatar(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float diameter,
                      const std::string& display_name, nisaba::Color color, float u,
                      const std::string& icon_path = {});

class AccountsView : public ISettingView {
public:
    AccountsView();
    ~AccountsView() override = default;

    void set_on_current_user_changed(std::function<void()> cb) {
        on_current_user_changed_ = std::move(cb);
    }

    void update(float dt) override;
    void render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) override;
    bool handle_pointer_down(float x, float y) override;
    void handle_pointer_move(float x, float y) override { mouse_x_ = x; mouse_y_ = y; }
    bool handle_scroll(float x, float y, float dy) override;
    bool handle_text_input(std::string_view text) override;
    bool handle_key_down(int key, int mods) override;

private:
    enum class ModalKind {
        None,
        UserDetails,
        ChoosePicture,
        ChangePassword,
        ConfirmDelete,
        AddUser
    };

    enum class FieldId {
        None,
        AddUsername,
        AddPassword,
        AddVerify,
        PassCurrent,
        PassNew,
        PassVerify
    };

    void refresh_users();
    void open_picture_dialog(uint32_t uid);
    void launch_choose_file_dialog();
    void submit_save_picture();
    void submit_add_user();
    void submit_change_password();
    void submit_delete_user();
    std::string* active_field_ptr();

    std::function<void()> on_current_user_changed_;

    mutable std::mutex data_mutex_;
    std::vector<UserAccountInfo> users_;
    std::string modal_error_;
    std::atomic<bool> busy_{false};
    std::atomic<bool> file_dialog_open_{false};
    std::atomic<bool> notify_user_changed_{false};
    float refresh_timer_{0.0f};

    // Active modal state
    ModalKind modal_{ModalKind::None};
    uint32_t selected_uid_{0};
    FieldId focused_field_{FieldId::None};
    float caret_phase_{0.0f};

    // PictureDialog state (`picturedialog.cpp`)
    std::vector<std::string> preset_paths_;
    std::string pic_initial_;
    std::string pic_selected_;

    // AddUser form state
    std::string form_username_;
    std::string form_password_;
    std::string form_verify_;
    int form_account_type_{0}; // 0 = Standard, 1 = Administrator

    // ChangePassword form state
    std::string form_cur_pass_;
    std::string form_new_pass_;
    std::string form_ver_pass_;

    // Hit rectangles (main page)
    std::vector<std::pair<nisaba::Rect, uint32_t>> avatar_hits_;
    std::vector<std::pair<nisaba::Rect, uint32_t>> user_row_hits_;
    nisaba::Rect rect_add_user_btn_{};

    // Hit rectangles (modals)
    nisaba::Rect rect_modal_card_{};
    nisaba::Rect rect_modal_details_avatar_{};
    nisaba::Rect rect_modal_change_pw_{};
    nisaba::Rect rect_modal_delete_{};
    nisaba::Rect rect_modal_choose_file_{};
    nisaba::Rect rect_modal_primary_{};
    nisaba::Rect rect_modal_cancel_{};
    std::vector<std::pair<nisaba::Rect, std::string>> preset_tile_hits_;
    nisaba::Rect rect_f_user_{}, rect_f_pass_{}, rect_f_ver_{};
    nisaba::Rect rect_f_cur_pw_{}, rect_f_new_pw_{}, rect_f_ver_pw_{};
    std::vector<nisaba::Rect> rects_type_segs_;

    float scroll_y_{0.0f};
    float max_scroll_{0.0f};
    nisaba::Rect last_content_rect_{};
    float mouse_x_{-1.0f};
    float mouse_y_{-1.0f};
};

} // namespace settings
