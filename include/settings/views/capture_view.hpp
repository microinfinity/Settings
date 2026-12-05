#pragma once
/// @file capture_view.hpp
/// @brief Sovereign Screen Capture & Hardware Video Recording Settings View.

#include "settings/views/view_base.hpp"
#include <atomic>
#include <string>
#include <utility>
#include <vector>

namespace settings {

class CaptureView : public ISettingView {
public:
    CaptureView();
    ~CaptureView() override = default;

    void update(float dt) override;
    void render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect,
                const Palette& pal, const UnitScale& scale) override;
    bool handle_pointer_down(float x, float y) override;
    void handle_pointer_move(float x, float y) override;
    void handle_pointer_up(float x, float y) override;
    bool handle_scroll(float x, float y, float dy) override;

private:
    float scroll_y_{0.0f};
    float target_scroll_y_{0.0f};
    float max_scroll_y_{0.0f};
    float mouse_x_{-1.0f};
    float mouse_y_{-1.0f};

    bool dragging_img_quality_{false};
    std::atomic<bool> picking_folder_{false};

    // Video Recording interactive rects
    std::vector<std::pair<int, nisaba::Rect>> rects_video_fps_;
    std::vector<std::pair<std::string, nisaba::Rect>> rects_video_quality_;
    std::vector<std::pair<std::string, nisaba::Rect>> rects_video_codec_;
    nisaba::Rect rect_video_cursor_tog_{};
    nisaba::Rect rect_video_dir_choose_{};
    nisaba::Rect rect_video_dir_reset_{};

    // Screenshot interactive rects
    std::vector<std::pair<std::string, nisaba::Rect>> rects_img_format_;
    nisaba::Rect rect_img_quality_slider_{};
    nisaba::Rect rect_img_cursor_tog_{};
    nisaba::Rect rect_img_autocopy_tog_{};
    nisaba::Rect rect_img_dir_choose_{};
    nisaba::Rect rect_img_dir_reset_{};

    void launch_folder_picker(bool for_video, const std::string& initial_dir);
    void apply_img_quality_from_x(float x);
    [[nodiscard]] static int detect_display_hz();
    [[nodiscard]] static std::string format_display_path(const std::string& raw, const std::string& default_subpath);
};

} // namespace settings

