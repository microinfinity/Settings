#include "settings/views/accounts_view.hpp"
#include "settings/vaxp_ui.hpp"
#include "nisaba/canvas/paint.hpp"
#include "nisaba/gpu/gpu_texture.hpp"
#include "nisaba/image/image_io.hpp"
#include "nisaba/path/path_builder.hpp"

#include <dbus/dbus.h>
#include <grp.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <sstream>
#include <thread>
#include <unordered_map>

namespace settings {

namespace {

namespace fs = std::filesystem;

constexpr uint32_t kPictureSide = 512;
constexpr size_t   kMaxPictureBytes = 1024 * 1024;

std::set<std::string> load_admin_usernames() {
    std::set<std::string> admins;
    for (const char* gname : {"sudo", "wheel", "admin"}) {
        struct group* gr = getgrnam(gname);
        if (!gr || !gr->gr_mem) continue;
        for (char** m = gr->gr_mem; *m != nullptr; ++m) {
            admins.insert(*m);
        }
    }
    return admins;
}

std::string extract_real_name(const char* gecos, const std::string& fallback) {
    if (!gecos || gecos[0] == '\0') return fallback;
    std::string s(gecos);
    auto comma = s.find(',');
    if (comma != std::string::npos) s = s.substr(0, comma);
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s.empty() ? fallback : s;
}

std::string shell_escape(const std::string& s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out.push_back(c);
    }
    out += "'";
    return out;
}

std::string run_cmd_capture(const std::string& cmd, int* out_rc = nullptr) {
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) {
        if (out_rc) *out_rc = -1;
        return {};
    }
    std::string res;
    char buf[512];
    while (std::fgets(buf, sizeof(buf), pipe)) {
        res += buf;
        if (res.size() > 16384) break;
    }
    int rc = pclose(pipe);
    if (out_rc) *out_rc = rc;
    while (!res.empty() && (res.back() == '\n' || res.back() == '\r')) res.pop_back();
    return res;
}

std::string masked_dots(size_t n) {
    std::string s;
    s.reserve(n * 3);
    for (size_t i = 0; i < n; ++i) s += "•";
    return s;
}

bool is_valid_linux_username(const std::string& u) {
    if (u.empty() || u.size() > 32) return false;
    if (!(std::islower(static_cast<unsigned char>(u[0])) || u[0] == '_')) return false;
    for (char c : u) {
        unsigned char uc = static_cast<unsigned char>(c);
        if (!(std::islower(uc) || std::isdigit(uc) || c == '_' || c == '-')) return false;
    }
    return true;
}

bool is_readable_nonempty_file(const std::string& p) {
    if (p.empty()) return false;
    struct stat st{};
    if (stat(p.c_str(), &st) != 0) return false;
    return S_ISREG(st.st_mode) && st.st_size > 0 && access(p.c_str(), R_OK) == 0;
}

int64_t file_mtime_key(const std::string& p) {
    struct stat st{};
    if (stat(p.c_str(), &st) != 0) return 0;
    return (static_cast<int64_t>(st.st_mtim.tv_sec) * 1000000000LL +
            static_cast<int64_t>(st.st_mtim.tv_nsec)) ^
           static_cast<int64_t>(st.st_size);
}

bool files_have_same_bytes(const std::string& a, const std::string& b) {
    if (a.empty() || b.empty()) return false;
    if (a == b) return true;
    struct stat sa{}, sb{};
    if (stat(a.c_str(), &sa) != 0 || stat(b.c_str(), &sb) != 0) return false;
    if (sa.st_size != sb.st_size || sa.st_size <= 0 || sa.st_size > 2 * 1024 * 1024) return false;
    std::ifstream fa(a, std::ios::binary);
    std::ifstream fb(b, std::ios::binary);
    if (!fa || !fb) return false;
    std::string ba(static_cast<size_t>(sa.st_size), '\0');
    std::string bb(static_cast<size_t>(sb.st_size), '\0');
    fa.read(ba.data(), sa.st_size);
    fb.read(bb.data(), sb.st_size);
    return fa && fb && ba == bb;
}

bool is_bs_key(int k) noexcept  { return k == 8 || k == 14 || k == 127 || k == 259 || k == 65288; }
bool is_ret_key(int k) noexcept { return k == 13 || k == 28 || k == 257 || k == 65293; }
bool is_esc_key(int k) noexcept { return k == 27 || k == 1 || k == 65307; }

// =============================================================================
// Nisaba Pixmap Center-Square Crop & High-Quality Box Downscale
// (follows file-manager/src/fs/thumbnail_pipeline.cpp pattern)
// =============================================================================

std::optional<nisaba::Pixmap> crop_and_scale_square(const nisaba::Pixmap& src, uint32_t target_side) {
    const uint32_t sw = src.width();
    const uint32_t sh = src.height();
    if (sw == 0 || sh == 0) return std::nullopt;

    const uint32_t crop_side = std::min(sw, sh);
    const uint32_t ox = (sw - crop_side) / 2;
    const uint32_t oy = (sh - crop_side) / 2;
    const uint32_t dw = std::min(crop_side, target_side);
    const uint32_t dh = dw;

    auto dst_opt = nisaba::Pixmap::allocate(dw, dh, nisaba::PixelFormat::RGBA8888);
    if (!dst_opt) return std::nullopt;
    nisaba::Pixmap dst = std::move(*dst_opt);

    const nisaba::Pixmap src_rgba = (src.format() == nisaba::PixelFormat::RGBA8888) ? nisaba::Pixmap{} : src.to_rgba8888();
    const nisaba::Pixmap& in = (src.format() == nisaba::PixelFormat::RGBA8888) ? src : src_rgba;

    const uint8_t* sp = in.data();
    uint8_t* dp = dst.data_mut();
    const size_t sstride = static_cast<size_t>(in.width()) * 4u;
    const size_t dstride = static_cast<size_t>(dw) * 4u;

    for (uint32_t y = 0; y < dh; ++y) {
        const uint32_t sy0 = oy + static_cast<uint32_t>(static_cast<uint64_t>(y) * crop_side / dh);
        const uint32_t sy1 = std::min(oy + crop_side,
            std::max(sy0 + 1u, oy + static_cast<uint32_t>(static_cast<uint64_t>(y + 1u) * crop_side / dh)));
        for (uint32_t x = 0; x < dw; ++x) {
            const uint32_t sx0 = ox + static_cast<uint32_t>(static_cast<uint64_t>(x) * crop_side / dw);
            const uint32_t sx1 = std::min(ox + crop_side,
                std::max(sx0 + 1u, ox + static_cast<uint32_t>(static_cast<uint64_t>(x + 1u) * crop_side / dw)));
            uint32_t acc[4] = {0, 0, 0, 0};
            uint32_t cnt = 0;
            for (uint32_t yy = sy0; yy < sy1; ++yy) {
                const uint8_t* row = sp + yy * sstride;
                for (uint32_t xx = sx0; xx < sx1; ++xx) {
                    const uint8_t* px = row + static_cast<size_t>(xx) * 4u;
                    acc[0] += px[0];
                    acc[1] += px[1];
                    acc[2] += px[2];
                    acc[3] += px[3];
                    ++cnt;
                }
            }
            if (cnt == 0) cnt = 1;
            uint8_t* out = dp + y * dstride + static_cast<size_t>(x) * 4u;
            out[0] = static_cast<uint8_t>(acc[0] / cnt);
            out[1] = static_cast<uint8_t>(acc[1] / cnt);
            out[2] = static_cast<uint8_t>(acc[2] / cnt);
            out[3] = static_cast<uint8_t>(acc[3] / cnt);
        }
    }
    return dst;
}

// =============================================================================
// Shared GPU Avatar Texture Cache (`GpuTexture::create_from_pixmap`)
// =============================================================================

struct AvatarTexEntry {
    int64_t mtime_key{0};
    std::shared_ptr<nisaba::gpu::GpuTexture> tex;
    bool failed{false};
};

std::mutex g_avatar_cache_mutex;
std::unordered_map<std::string, AvatarTexEntry> g_avatar_tex_cache;

std::shared_ptr<nisaba::gpu::GpuTexture> get_or_load_avatar_texture(
    nisaba::gpu::GpuCanvas& canvas, const std::string& path) {
    if (path.empty()) return nullptr;
    if (!canvas.surface() || !canvas.surface()->device()) return nullptr;

    const int64_t mkey = file_mtime_key(path);
    if (mkey == 0) return nullptr;

    {
        std::lock_guard<std::mutex> lock(g_avatar_cache_mutex);
        auto it = g_avatar_tex_cache.find(path);
        if (it != g_avatar_tex_cache.end() && it->second.mtime_key == mkey) {
            return it->second.failed ? nullptr : it->second.tex;
        }
    }

    auto loaded = nisaba::image::load_image_file(path);
    std::shared_ptr<nisaba::gpu::GpuTexture> tex;
    if (loaded.has_value() && loaded->width() > 0 && loaded->height() > 0) {
        auto sq = crop_and_scale_square(*loaded, 256);
        const nisaba::Pixmap& upload_pm = sq.has_value() ? *sq : *loaded;
        tex = nisaba::gpu::GpuTexture::create_from_pixmap(
            canvas.surface()->device(), upload_pm.as_ref(),
            nisaba::gpu::GpuTextureFilter::Linear, nisaba::gpu::GpuTextureWrap::Clamp);
    }

    {
        std::lock_guard<std::mutex> lock(g_avatar_cache_mutex);
        if (g_avatar_tex_cache.size() > 64) {
            g_avatar_tex_cache.clear();
        }
        g_avatar_tex_cache[path] = AvatarTexEntry{mkey, tex, !tex};
    }
    return tex;
}

// =============================================================================
// Real Linux AccountsService D-Bus Helpers (`org.freedesktop.Accounts`)
// =============================================================================

std::string find_accounts_service_user_path(DBusConnection* conn, uint32_t uid) {
    DBusMessage* msg = dbus_message_new_method_call(
        "org.freedesktop.Accounts",
        "/org/freedesktop/Accounts",
        "org.freedesktop.Accounts",
        "FindUserById");
    if (!msg) return {};

    dbus_int64_t uid64 = static_cast<dbus_int64_t>(uid);
    dbus_message_append_args(msg, DBUS_TYPE_INT64, &uid64, DBUS_TYPE_INVALID);

    DBusError err;
    dbus_error_init(&err);
    DBusMessage* reply = dbus_connection_send_with_reply_and_block(conn, msg, 1500, &err);
    dbus_message_unref(msg);
    if (!reply) {
        dbus_error_free(&err);
        return {};
    }

    const char* obj_path = nullptr;
    std::string out;
    if (dbus_message_get_args(reply, &err, DBUS_TYPE_OBJECT_PATH, &obj_path, DBUS_TYPE_INVALID) && obj_path) {
        out = obj_path;
    }
    dbus_error_free(&err);
    dbus_message_unref(reply);
    return out;
}

std::string query_user_icon_path(uint32_t uid, const std::string& username, const std::string& home_dir) {
    DBusError err;
    dbus_error_init(&err);
    DBusConnection* conn = dbus_bus_get(DBUS_BUS_SYSTEM, &err);
    if (conn) {
        std::string user_obj = find_accounts_service_user_path(conn, uid);
        if (!user_obj.empty()) {
            DBusMessage* msg = dbus_message_new_method_call(
                "org.freedesktop.Accounts",
                user_obj.c_str(),
                "org.freedesktop.DBus.Properties",
                "Get");
            if (msg) {
                const char* iface = "org.freedesktop.Accounts.User";
                const char* prop = "IconFile";
                dbus_message_append_args(msg, DBUS_TYPE_STRING, &iface,
                                         DBUS_TYPE_STRING, &prop, DBUS_TYPE_INVALID);
                DBusMessage* reply = dbus_connection_send_with_reply_and_block(conn, msg, 1200, &err);
                dbus_message_unref(msg);
                if (reply) {
                    DBusMessageIter it, sub;
                    if (dbus_message_iter_init(reply, &it) &&
                        dbus_message_iter_get_arg_type(&it) == DBUS_TYPE_VARIANT) {
                        dbus_message_iter_recurse(&it, &sub);
                        if (dbus_message_iter_get_arg_type(&sub) == DBUS_TYPE_STRING) {
                            const char* val = nullptr;
                            dbus_message_iter_get_basic(&sub, &val);
                            if (val && is_readable_nonempty_file(val)) {
                                std::string res(val);
                                dbus_message_unref(reply);
                                dbus_error_free(&err);
                                return res;
                            }
                        }
                    }
                    dbus_message_unref(reply);
                }
            }
        }
    }
    dbus_error_free(&err);

    // Fallback to standard Linux user icon paths
    if (!home_dir.empty()) {
        std::string face = home_dir + "/.face";
        if (is_readable_nonempty_file(face)) return face;
    }
    if (!username.empty()) {
        std::string as_icon = "/var/lib/AccountsService/icons/" + username;
        if (is_readable_nonempty_file(as_icon)) return as_icon;
    }
    return {};
}

// Prepares square PNG <= 512x512 and <= 1MB (matches picturedialog.cpp:41-61)
std::string prepare_account_picture_png(const std::string& src_path, uint32_t uid) {
    auto decoded = nisaba::image::load_image_file(src_path);
    if (!decoded.has_value() || decoded->width() == 0 || decoded->height() == 0) {
        return src_path;
    }

    const char* rt = std::getenv("XDG_RUNTIME_DIR");
    std::string dir = (rt && rt[0] != '\0') ? std::string(rt) : std::string("/tmp");
    std::string target = dir + "/obsidian-account-picture-" + std::to_string(uid) + ".png";

    uint32_t side = kPictureSide;
    while (side >= 64) {
        auto sq = crop_and_scale_square(*decoded, side);
        if (!sq.has_value()) break;
        if (nisaba::image::save_image_file(sq->as_ref(), target, 90)) {
            struct stat st{};
            if (stat(target.c_str(), &st) == 0 && static_cast<size_t>(st.st_size) <= kMaxPictureBytes) {
                return target;
            }
        }
        side /= 2;
    }
    return src_path;
}

bool apply_user_icon_to_system(uint32_t uid, const std::string& home_dir, bool is_logged_in,
                               const std::string& src_path, std::string& out_error) {
    std::string prepared = prepare_account_picture_png(src_path, uid);
    if (!is_readable_nonempty_file(prepared)) {
        out_error = "Could not read selected image file.";
        return false;
    }

    bool saved_face = false;
    if (is_logged_in && !home_dir.empty()) {
        std::error_code ec;
        fs::copy_file(prepared, home_dir + "/.face", fs::copy_options::overwrite_existing, ec);
        saved_face = !ec;
    }

    bool dbus_ok = false;
    DBusError err;
    dbus_error_init(&err);
    DBusConnection* conn = dbus_bus_get(DBUS_BUS_SYSTEM, &err);
    if (conn) {
        std::string user_obj = find_accounts_service_user_path(conn, uid);
        if (!user_obj.empty()) {
            DBusMessage* msg = dbus_message_new_method_call(
                "org.freedesktop.Accounts",
                user_obj.c_str(),
                "org.freedesktop.Accounts.User",
                "SetIconFile");
            if (msg) {
                const char* icon_cstr = prepared.c_str();
                dbus_message_append_args(msg, DBUS_TYPE_STRING, &icon_cstr, DBUS_TYPE_INVALID);
                DBusMessage* reply = dbus_connection_send_with_reply_and_block(conn, msg, 30000, &err);
                dbus_message_unref(msg);
                if (reply) {
                    dbus_ok = true;
                    dbus_message_unref(reply);
                } else if (dbus_error_is_set(&err)) {
                    out_error = err.message ? err.message : "AccountsService denied icon update.";
                }
            }
        }
    }
    dbus_error_free(&err);

    if (dbus_ok || saved_face) {
        out_error.clear();
        invalidate_avatar_cache(prepared);
        if (!home_dir.empty()) invalidate_avatar_cache(home_dir + "/.face");
        return true;
    }
    if (out_error.empty()) {
        out_error = "Failed to update account picture.";
    }
    return false;
}

// =============================================================================
// Preset Account Pictures (scans system dirs + generates crisp 256px VAXP presets)
// =============================================================================

void generate_preset_art_png(const std::string& path, int style_idx) {
    constexpr uint32_t S = 256;
    auto pm_opt = nisaba::Pixmap::allocate(S, S, nisaba::PixelFormat::RGBA8888);
    if (!pm_opt) return;
    nisaba::Pixmap pm = std::move(*pm_opt);

    struct PresetTheme {
        uint8_t top[3];
        uint8_t bot[3];
        uint8_t acc[3];
        uint8_t acc2[3];
        int motif; // 0=aurora orb, 1=mountain sunset, 2=ocean wave, 3=prism rings, 4=crescent night
    };

    static constexpr PresetTheme kThemes[10] = {
        {{0x3B, 0x82, 0xF6}, {0x1E, 0x3A, 0x8A}, {0x7D, 0xD3, 0xFC}, {0xE0, 0xF2, 0xFE}, 0},
        {{0xFB, 0x71, 0x85}, {0x9D, 0x17, 0x4D}, {0xFD, 0xBA, 0x74}, {0xFE, 0xF3, 0xC7}, 1},
        {{0x2D, 0xD4, 0xBF}, {0x0F, 0x76, 0x6E}, {0xA7, 0xF3, 0xD0}, {0xEC, 0xFD, 0xF5}, 2},
        {{0xA7, 0x8B, 0xFA}, {0x4C, 0x1D, 0x95}, {0xF0, 0xAB, 0xFC}, {0xFA, 0xE8, 0xFF}, 3},
        {{0x1E, 0x29, 0x3B}, {0x0F, 0x17, 0x2A}, {0xFD, 0xE0, 0x47}, {0x93, 0xC5, 0xFD}, 4},
        {{0xFB, 0x92, 0x3C}, {0xC2, 0x41, 0x0C}, {0xFE, 0xF0, 0x8A}, {0xFF, 0xED, 0xD5}, 1},
        {{0x34, 0xD3, 0x99}, {0x06, 0x5F, 0x46}, {0xBB, 0xF7, 0xD0}, {0x6E, 0xE7, 0xB7}, 0},
        {{0x60, 0xA5, 0xFA}, {0x43, 0x38, 0xCA}, {0xC4, 0xB5, 0xFD}, {0xE0, 0xE7, 0xFF}, 2},
        {{0xF4, 0x72, 0xB6}, {0xBE, 0x18, 0x5D}, {0xFB, 0xCF, 0xE8}, {0xFE, 0xE2, 0xE2}, 3},
        {{0x47, 0x55, 0x69}, {0x1E, 0x29, 0x3B}, {0x38, 0xBD, 0xF8}, {0xE2, 0xE8, 0xF0}, 4},
    };

    const auto& th = kThemes[style_idx % 10];
    uint8_t* dp = pm.data_mut();
    auto lerp_f = [](float a, float b, float t) { return a + (b - a) * std::clamp(t, 0.0f, 1.0f); };
    auto smoothstep = [](float e0, float e1, float x) {
        float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    };

    for (uint32_t y = 0; y < S; ++y) {
        float ny = static_cast<float>(y) / static_cast<float>(S - 1);
        for (uint32_t x = 0; x < S; ++x) {
            float nx = static_cast<float>(x) / static_cast<float>(S - 1);
            float diag = std::clamp(ny * 0.78f + nx * 0.22f, 0.0f, 1.0f);
            float r = lerp_f(th.top[0], th.bot[0], diag);
            float g = lerp_f(th.top[1], th.bot[1], diag);
            float b = lerp_f(th.top[2], th.bot[2], diag);

            auto blend = [&](const uint8_t col[3], float a) {
                a = std::clamp(a, 0.0f, 1.0f);
                r = r * (1.0f - a) + col[0] * a;
                g = g * (1.0f - a) + col[1] * a;
                b = b * (1.0f - a) + col[2] * a;
            };

            if (th.motif == 0) {
                // Soft glowing aurora orbs
                float d1 = std::hypot(nx - 0.34f, ny - 0.34f);
                float d2 = std::hypot(nx - 0.72f, ny - 0.68f);
                blend(th.acc2, (1.0f - smoothstep(0.05f, 0.44f, d1)) * 0.72f);
                blend(th.acc,  (1.0f - smoothstep(0.08f, 0.50f, d2)) * 0.60f);
            } else if (th.motif == 1) {
                // Minimalist sun + layered mountain silhouettes
                float sun_d = std::hypot(nx - 0.56f, ny - 0.34f);
                blend(th.acc2, (1.0f - smoothstep(0.13f, 0.145f, sun_d)) * 0.92f);
                blend(th.acc,  (1.0f - smoothstep(0.14f, 0.36f, sun_d)) * 0.35f);
                float m1 = 0.62f + 0.14f * std::sin(nx * 5.2f + 0.6f) + 0.06f * std::cos(nx * 11.0f);
                float m2 = 0.74f + 0.10f * std::sin(nx * 4.4f + 2.4f);
                const uint8_t dark1[3] = {static_cast<uint8_t>(th.bot[0] * 0.68f),
                                          static_cast<uint8_t>(th.bot[1] * 0.68f),
                                          static_cast<uint8_t>(th.bot[2] * 0.78f)};
                const uint8_t dark2[3] = {static_cast<uint8_t>(th.bot[0] * 0.42f),
                                          static_cast<uint8_t>(th.bot[1] * 0.42f),
                                          static_cast<uint8_t>(th.bot[2] * 0.52f)};
                blend(dark1, smoothstep(m1 - 0.01f, m1 + 0.01f, ny) * 0.82f);
                blend(dark2, smoothstep(m2 - 0.01f, m2 + 0.01f, ny) * 0.92f);
            } else if (th.motif == 2) {
                // Flowing ocean / silk waves
                float w1 = 0.48f + 0.10f * std::sin(nx * 6.28f + 0.4f);
                float w2 = 0.64f + 0.09f * std::sin(nx * 6.28f + 2.1f);
                float w3 = 0.78f + 0.07f * std::sin(nx * 6.28f + 3.8f);
                blend(th.acc2, smoothstep(w1 - 0.015f, w1 + 0.015f, ny) * 0.32f);
                blend(th.acc,  smoothstep(w2 - 0.015f, w2 + 0.015f, ny) * 0.42f);
                blend(th.bot,  smoothstep(w3 - 0.015f, w3 + 0.015f, ny) * 0.55f);
            } else if (th.motif == 3) {
                // Concentric VAXP profile glass prism rings
                float dc = std::hypot(nx - 0.5f, ny - 0.5f);
                float ring1 = 1.0f - smoothstep(0.015f, 0.06f, std::abs(dc - 0.22f));
                float ring2 = 1.0f - smoothstep(0.015f, 0.07f, std::abs(dc - 0.37f));
                blend(th.acc2, ring1 * 0.75f);
                blend(th.acc,  ring2 * 0.55f);
                blend(th.acc2, (1.0f - smoothstep(0.0f, 0.16f, dc)) * 0.55f);
            } else {
                // Night sky crescent moon & gentle glow
                float d_moon = std::hypot(nx - 0.48f, ny - 0.46f);
                float d_cut  = std::hypot(nx - 0.56f, ny - 0.40f);
                float moon = (1.0f - smoothstep(0.18f, 0.195f, d_moon)) * smoothstep(0.15f, 0.17f, d_cut);
                blend(th.acc2, (1.0f - smoothstep(0.12f, 0.42f, d_moon)) * 0.24f);
                blend(th.acc,  moon * 0.96f);
            }

            uint8_t* out = dp + (static_cast<size_t>(y) * S + x) * 4u;
            out[0] = static_cast<uint8_t>(std::clamp(r, 0.0f, 255.0f));
            out[1] = static_cast<uint8_t>(std::clamp(g, 0.0f, 255.0f));
            out[2] = static_cast<uint8_t>(std::clamp(b, 0.0f, 255.0f));
            out[3] = 255;
        }
    }

    nisaba::image::save_image_file(pm.as_ref(), path, 90);
}

std::vector<std::string> discover_preset_pictures() {
    std::vector<std::string> results;

    auto scan_dir = [&](const fs::path& dir) {
        std::error_code ec;
        if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec)) return;
        std::vector<std::string> local;
        for (const auto& entry : fs::directory_iterator(dir, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            std::string ext = entry.path().extension().string();
            for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".webp" || ext == ".bmp") {
                local.push_back(entry.path().string());
            }
        }
        std::sort(local.begin(), local.end());
        for (auto& p : local) {
            if (results.size() >= 15) break;
            results.push_back(std::move(p));
        }
    };

    scan_dir("/usr/share/vaxp/accounts/pictures");
    scan_dir("/usr/share/pixmaps/faces");
    scan_dir("/usr/share/accountsservice/icons");

    const char* home = std::getenv("HOME");
    if (home && home[0] != '\0') {
        scan_dir(fs::path(home) / ".local/share/avatars");
        if (results.size() < 10) {
            fs::path cache_dir = fs::path(home) / ".cache/obsidian-settings/avatar-presets";
            std::error_code ec;
            fs::create_directories(cache_dir, ec);
            for (int i = 0; i < 10 && results.size() < 10; ++i) {
                char fname[32];
                std::snprintf(fname, sizeof(fname), "preset_%02d.png", i + 1);
                fs::path p = cache_dir / fname;
                if (!is_readable_nonempty_file(p.string())) {
                    generate_preset_art_png(p.string(), i);
                }
                if (is_readable_nonempty_file(p.string())) {
                    results.push_back(p.string());
                }
            }
        }
    }
    return results;
}

// Draws exact VAXP `UserAvatar::EditOverlay` pencil icon (`userrow.cpp:112-133`)
void draw_avatar_edit_overlay(nisaba::gpu::GpuCanvas& canvas, float cx, float cy,
                              float diameter, float t, float u) {
    if (t <= 0.01f) return;
    float r = diameter * 0.5f;
    uint8_t scrim_a = static_cast<uint8_t>(std::lround(0.35f * t * 255.0f));
    canvas.fill_circle(cx, cy, r, nisaba::Paint(nisaba::Color::from_rgba8(0, 0, 0, scrim_a)));

    const float kIcon = std::min(18.0f * u, diameter * 0.40f);
    const float sc = kIcon / 24.0f;
    const float ox = cx - kIcon * 0.5f;
    const float oy = cy - kIcon * 0.5f;
    auto tx = [&](float x) { return ox + x * sc; };
    auto ty = [&](float y) { return oy + y * sc; };

    nisaba::PathBuilder pb;
    pb.move_to(tx(13.26f), ty(3.60f));
    pb.line_to(tx(5.05f), ty(12.29f));
    pb.cubic_to(tx(4.74f), ty(12.62f), tx(4.44f), ty(13.27f), tx(4.38f), ty(13.72f));
    pb.line_to(tx(4.01f), ty(16.96f));
    pb.cubic_to(tx(3.88f), ty(18.13f), tx(4.72f), ty(18.93f), tx(5.88f), ty(18.73f));
    pb.line_to(tx(9.10f), ty(18.18f));
    pb.cubic_to(tx(9.55f), ty(18.10f), tx(10.18f), ty(17.77f), tx(10.49f), ty(17.43f));
    pb.line_to(tx(18.70f), ty(8.74f));
    pb.cubic_to(tx(20.12f), ty(7.24f), tx(20.76f), ty(5.53f), tx(18.55f), ty(3.44f));
    pb.cubic_to(tx(16.35f), ty(1.37f), tx(14.68f), ty(2.10f), tx(13.26f), ty(3.60f));
    pb.close();
    pb.move_to(tx(11.89f), ty(5.05f));
    pb.cubic_to(tx(12.32f), ty(7.81f), tx(14.56f), ty(9.92f), tx(17.34f), ty(10.20f));
    pb.move_to(tx(3.0f), ty(22.0f));
    pb.line_to(tx(21.0f), ty(22.0f));

    if (auto path = pb.finish()) {
        uint8_t icon_a = static_cast<uint8_t>(std::lround(t * 255.0f));
        nisaba::Stroke st;
        st.width = std::max(1.25f, 1.5f * u);
        st.line_cap = nisaba::LineCap::Round;
        st.line_join = nisaba::LineJoin::Round;
        canvas.stroke_path(*path, nisaba::Paint(nisaba::Color::from_rgba8(255, 255, 255, icon_a)), st);
    }
}

} // namespace

void invalidate_avatar_cache(const std::string& path) {
    std::lock_guard<std::mutex> lock(g_avatar_cache_mutex);
    if (path.empty()) {
        g_avatar_tex_cache.clear();
    } else {
        g_avatar_tex_cache.erase(path);
    }
}

nisaba::Color account_avatar_color(const std::string& username) noexcept {
    static const uint32_t kPalette[] = {
        0x3385FF, 0x03B4CB, 0x8585FC, 0x34B4A7,
        0xF16884, 0xDA7C43, 0x2EC347, 0x5E6AD2
    };
    uint32_t h = 2166136261u;
    for (unsigned char c : username) {
        h ^= c;
        h *= 16777619u;
    }
    uint32_t hex = kPalette[h % (sizeof(kPalette) / sizeof(kPalette[0]))];
    return nisaba::Color::from_rgba8(
        static_cast<uint8_t>((hex >> 16) & 0xFF),
        static_cast<uint8_t>((hex >> 8) & 0xFF),
        static_cast<uint8_t>(hex & 0xFF), 255);
}

void draw_user_avatar(nisaba::gpu::GpuCanvas& canvas, float cx, float cy, float diameter,
                      const std::string& display_name, nisaba::Color color, float u,
                      const std::string& icon_path) {
    float r = diameter * 0.5f;
    auto bounds = *nisaba::Rect::from_xywh(cx - r, cy - r, diameter, diameter);

    // 1. Hardware GPU-textured circular picture when account has an image file
    if (!icon_path.empty()) {
        if (auto tex = get_or_load_avatar_texture(canvas, icon_path)) {
            canvas.save();
            canvas.clip_rrect(bounds, nisaba::BorderRadius::all(r));
            nisaba::PixmapPaint pp;
            pp.opacity = 1.0f;
            canvas.draw_gpu_texture_rect(tex, bounds, pp);
            canvas.restore();

            canvas.stroke_circle(cx, cy, r - 0.5f,
                                 nisaba::Paint(nisaba::Color::from_rgba8(255, 255, 255, 34)),
                                 nisaba::Stroke{0.85f});
            return;
        }
    }

    // 2. Fallback: VAXP color circle + centered uppercase initial(s)
    auto c8 = color.to_color_u8();
    auto lighter = [](uint8_t v) -> uint8_t {
        return static_cast<uint8_t>(std::min(255, static_cast<int>(v) + 28));
    };
    nisaba::Color top_col = nisaba::Color::from_rgba8(lighter(c8.r), lighter(c8.g), lighter(c8.b), 255);

    if (auto grad = nisaba::LinearGradient::create(
            nisaba::Point{cx, cy - r}, nisaba::Point{cx, cy + r},
            {nisaba::GradientStop::create(0.0f, top_col), nisaba::GradientStop::create(1.0f, color)})) {
        canvas.fill_round_rect(bounds, r, r, nisaba::Paint(nisaba::Shader(*grad)));
    } else {
        canvas.fill_circle(cx, cy, r, nisaba::Paint(color));
    }

    std::string initials;
    std::istringstream iss(display_name);
    std::string word;
    while (iss >> word && initials.size() < 2) {
        unsigned char c = static_cast<unsigned char>(word[0]);
        if (c < 128) initials.push_back(static_cast<char>(std::toupper(c)));
    }
    if (initials.empty() && !display_name.empty()) {
        initials = display_name.substr(0, 1);
    }
    if (initials.empty()) initials = "U";

    float font_sz = diameter * (initials.size() > 1 ? 0.37f : 0.44f);
    float est_w = static_cast<float>(initials.size()) * font_sz * 0.58f;
    canvas.draw_text(cx - est_w * 0.5f, cy + font_sz * 0.35f, initials,
                     nisaba::Paint(nisaba::Color::WHITE), font_sz, "sans");
    (void)u;
}

UserAccountInfo query_current_user_info() {
    UserAccountInfo info;
    uid_t my_uid = getuid();
    info.uid = static_cast<uint32_t>(my_uid);
    info.is_logged_in = true;

    struct passwd* pw = getpwuid(my_uid);
    if (pw && pw->pw_name) {
        info.username = pw->pw_name;
        info.real_name = extract_real_name(pw->pw_gecos, info.username);
        info.home_dir = pw->pw_dir ? pw->pw_dir : "";
        info.shell = pw->pw_shell ? pw->pw_shell : "";
    } else {
        const char* env_u = std::getenv("USER");
        info.username = env_u ? env_u : "user";
        info.real_name = info.username;
    }

    auto admins = load_admin_usernames();
    info.is_admin = (my_uid == 0) || (admins.find(info.username) != admins.end());
    info.avatar_color = account_avatar_color(info.username);
    info.icon_path = query_user_icon_path(info.uid, info.username, info.home_dir);
    return info;
}

// =============================================================================
// AccountsView — 1:1 VAXP accountspage + userrow + picturedialog + dialogs
// =============================================================================

AccountsView::AccountsView() {
    refresh_users();
}

void AccountsView::refresh_users() {
    const uid_t my_uid = getuid();
    const auto admins = load_admin_usernames();
    std::vector<UserAccountInfo> list;

    setpwent();
    while (struct passwd* pw = getpwent()) {
        if (!pw->pw_name) continue;
        bool is_me = (pw->pw_uid == my_uid);
        if (!is_me) {
            if (pw->pw_uid < 1000 || pw->pw_uid >= 65000) continue;
            std::string sh = pw->pw_shell ? pw->pw_shell : "";
            if (sh.ends_with("nologin") || sh.ends_with("/false")) continue;
        }
        UserAccountInfo acc;
        acc.uid = static_cast<uint32_t>(pw->pw_uid);
        acc.username = pw->pw_name;
        acc.real_name = extract_real_name(pw->pw_gecos, acc.username);
        acc.home_dir = pw->pw_dir ? pw->pw_dir : "";
        acc.shell = pw->pw_shell ? pw->pw_shell : "";
        acc.is_admin = (pw->pw_uid == 0) || (admins.find(acc.username) != admins.end());
        acc.is_logged_in = is_me;
        acc.avatar_color = account_avatar_color(acc.username);
        acc.icon_path = query_user_icon_path(acc.uid, acc.username, acc.home_dir);
        list.push_back(std::move(acc));
    }
    endpwent();

    // Logged-in user goes first, then alphabetical (exact accountorder.cpp `loggedInFirst`)
    std::sort(list.begin(), list.end(), [](const UserAccountInfo& a, const UserAccountInfo& b) {
        if (a.is_logged_in != b.is_logged_in) return a.is_logged_in > b.is_logged_in;
        return a.username < b.username;
    });

    std::lock_guard<std::mutex> lock(data_mutex_);
    users_ = std::move(list);
}

void AccountsView::open_picture_dialog(uint32_t uid) {
    selected_uid_ = uid;
    focused_field_ = FieldId::None;
    modal_error_.clear();

    if (preset_paths_.empty()) {
        preset_paths_ = discover_preset_pictures();
    }

    std::string cur_icon;
    {
        std::lock_guard<std::mutex> lock(data_mutex_);
        for (const auto& u : users_) {
            if (u.uid == uid) {
                cur_icon = u.icon_path;
                break;
            }
        }
    }

    // Match existing icon against preset by path or byte content (`picturedialog.cpp:199-210`)
    std::string matched_preset;
    for (const auto& p : preset_paths_) {
        if (files_have_same_bytes(p, cur_icon)) {
            matched_preset = p;
            break;
        }
    }
    pic_initial_ = matched_preset.empty() ? cur_icon : matched_preset;
    pic_selected_ = pic_initial_;
    modal_ = ModalKind::ChoosePicture;
}

void AccountsView::launch_choose_file_dialog() {
    if (file_dialog_open_.exchange(true)) return;

    std::thread([this]() {
        const char* home = std::getenv("HOME");
        std::string start_dir = (home && home[0] != '\0') ? (std::string(home) + "/Pictures/") : "/";
        if (!fs::exists(start_dir)) {
            start_dir = (home && home[0] != '\0') ? (std::string(home) + "/") : "/";
        }

        std::string picked;
        int rc = -1;
        if (std::system("command -v zenity >/dev/null 2>&1") == 0) {
            std::string cmd =
                "zenity --file-selection --title='Choose a picture' "
                "--filename=" + shell_escape(start_dir) + " "
                "--file-filter='Image files | *.png *.jpg *.jpeg *.webp *.bmp *.qoi *.PNG *.JPG *.JPEG *.WEBP' "
                "--file-filter='All files | *' 2>/dev/null";
            picked = run_cmd_capture(cmd, &rc);
        } else if (std::system("command -v kdialog >/dev/null 2>&1") == 0) {
            std::string cmd =
                "kdialog --getopenfilename " + shell_escape(start_dir) +
                " 'Image files (*.png *.jpg *.jpeg *.webp *.bmp)' 2>/dev/null";
            picked = run_cmd_capture(cmd, &rc);
        } else if (std::system("command -v yad >/dev/null 2>&1") == 0) {
            std::string cmd =
                "yad --file-selection --title='Choose a picture' "
                "--filename=" + shell_escape(start_dir) + " 2>/dev/null";
            picked = run_cmd_capture(cmd, &rc);
        }

        if (rc == 0 && !picked.empty() && is_readable_nonempty_file(picked)) {
            std::lock_guard<std::mutex> lock(data_mutex_);
            pic_selected_ = picked;
            modal_error_.clear();
        }
        file_dialog_open_.store(false);
    }).detach();
}

void AccountsView::submit_save_picture() {
    if (busy_.load() || file_dialog_open_.load()) return;

    std::string chosen;
    uint32_t target_uid = selected_uid_;
    std::string target_home;
    bool is_me = false;
    {
        std::lock_guard<std::mutex> lock(data_mutex_);
        chosen = pic_selected_;
        if (chosen.empty() || chosen == pic_initial_) return;
        for (const auto& u : users_) {
            if (u.uid == target_uid) {
                target_home = u.home_dir;
                is_me = u.is_logged_in;
                break;
            }
        }
    }

    busy_.store(true);
    {
        std::lock_guard<std::mutex> lock(data_mutex_);
        modal_error_.clear();
    }

    std::thread([this, target_uid, target_home, is_me, chosen]() {
        std::string err;
        bool ok = apply_user_icon_to_system(target_uid, target_home, is_me, chosen, err);
        if (ok) {
            invalidate_avatar_cache();
            refresh_users();
            {
                std::lock_guard<std::mutex> lock(data_mutex_);
                // Ensure UI immediately reflects chosen image even if AccountsService caches async
                for (auto& u : users_) {
                    if (u.uid == target_uid && u.icon_path.empty()) {
                        u.icon_path = chosen;
                    }
                }
                modal_ = ModalKind::None;
                modal_error_.clear();
            }
            if (is_me) {
                notify_user_changed_.store(true);
            }
        } else {
            std::lock_guard<std::mutex> lock(data_mutex_);
            modal_error_ = err;
        }
        busy_.store(false);
    }).detach();
}

void AccountsView::update(float dt) {
    caret_phase_ += dt;
    if (caret_phase_ > 1.0f) caret_phase_ -= 1.0f;

    if (notify_user_changed_.exchange(false) && on_current_user_changed_) {
        on_current_user_changed_();
    }

    refresh_timer_ += dt;
    if (refresh_timer_ >= 5.0f && modal_ == ModalKind::None) {
        refresh_timer_ = 0.0f;
        refresh_users();
    }
}

std::string* AccountsView::active_field_ptr() {
    switch (focused_field_) {
        case FieldId::AddUsername: return &form_username_;
        case FieldId::AddPassword: return &form_password_;
        case FieldId::AddVerify:   return &form_verify_;
        case FieldId::PassCurrent: return &form_cur_pass_;
        case FieldId::PassNew:     return &form_new_pass_;
        case FieldId::PassVerify:  return &form_ver_pass_;
        case FieldId::None:        return nullptr;
    }
    return nullptr;
}

void AccountsView::submit_add_user() {
    if (busy_.load()) return;
    if (!is_valid_linux_username(form_username_)) {
        modal_error_ = "Use lowercase letters, digits, '-' or '_' (start with letter).";
        return;
    }
    if (form_password_.empty()) {
        modal_error_ = "Password is required.";
        return;
    }
    if (form_password_ != form_verify_) {
        modal_error_ = "Passwords do not match.";
        return;
    }

    busy_.store(true);
    modal_error_.clear();
    std::string uname = form_username_;
    std::string upass = form_password_;
    bool make_admin = (form_account_type_ == 1);

    std::thread([this, uname, upass, make_admin]() {
        std::string extra_grp = make_admin ? " -G sudo" : "";
        std::string script = "useradd -m -s /bin/bash" + extra_grp + " " + shell_escape(uname) +
                             " && printf '%s:%s\\n' " + shell_escape(uname) + " " + shell_escape(upass) + " | chpasswd";
        std::string cmd = "pkexec sh -c " + shell_escape(script) + " 2>&1";
        int rc = 0;
        std::string out = run_cmd_capture(cmd, &rc);
        if (rc == 0) {
            refresh_users();
            std::lock_guard<std::mutex> lock(data_mutex_);
            modal_ = ModalKind::None;
            modal_error_.clear();
        } else {
            std::lock_guard<std::mutex> lock(data_mutex_);
            modal_error_ = out.empty() ? "Authorization cancelled or failed." : out;
        }
        busy_.store(false);
    }).detach();
}

void AccountsView::submit_change_password() {
    if (busy_.load()) return;
    if (form_new_pass_.empty()) {
        modal_error_ = "New password cannot be empty.";
        return;
    }
    if (form_new_pass_ != form_ver_pass_) {
        modal_error_ = "Passwords do not match.";
        return;
    }

    std::string target_user;
    {
        std::lock_guard<std::mutex> lock(data_mutex_);
        for (const auto& u : users_) {
            if (u.uid == selected_uid_) {
                target_user = u.username;
                break;
            }
        }
    }
    if (target_user.empty()) return;

    busy_.store(true);
    modal_error_.clear();
    std::string new_p = form_new_pass_;

    std::thread([this, target_user, new_p]() {
        std::string script = "printf '%s:%s\\n' " + shell_escape(target_user) + " " + shell_escape(new_p) + " | chpasswd";
        std::string cmd = "pkexec sh -c " + shell_escape(script) + " 2>&1";
        int rc = 0;
        std::string out = run_cmd_capture(cmd, &rc);
        std::lock_guard<std::mutex> lock(data_mutex_);
        if (rc == 0) {
            modal_ = ModalKind::None;
            modal_error_.clear();
        } else {
            modal_error_ = out.empty() ? "Could not change password." : out;
        }
        busy_.store(false);
    }).detach();
}

void AccountsView::submit_delete_user() {
    if (busy_.load()) return;
    std::string target_user;
    {
        std::lock_guard<std::mutex> lock(data_mutex_);
        for (const auto& u : users_) {
            if (u.uid == selected_uid_ && !u.is_logged_in) {
                target_user = u.username;
                break;
            }
        }
    }
    if (target_user.empty()) return;

    busy_.store(true);
    modal_error_.clear();
    std::thread([this, target_user]() {
        std::string cmd = "pkexec userdel -r " + shell_escape(target_user) + " 2>&1";
        int rc = 0;
        std::string out = run_cmd_capture(cmd, &rc);
        if (rc == 0) {
            refresh_users();
            std::lock_guard<std::mutex> lock(data_mutex_);
            modal_ = ModalKind::None;
            modal_error_.clear();
        } else {
            std::lock_guard<std::mutex> lock(data_mutex_);
            modal_error_ = out.empty() ? "Could not delete user." : out;
        }
        busy_.store(false);
    }).detach();
}

void AccountsView::render(nisaba::gpu::GpuCanvas& canvas, const nisaba::Rect& content_rect, const Palette& pal, const UnitScale& scale) {
    last_content_rect_ = content_rect;
    avatar_hits_.clear();
    user_row_hits_.clear();
    preset_tile_hits_.clear();
    rects_type_segs_.clear();

    std::vector<UserAccountInfo> snap_users;
    std::string err_txt;
    std::string snap_pic_sel;
    std::string snap_pic_init;
    {
        std::lock_guard<std::mutex> lock(data_mutex_);
        snap_users = users_;
        err_txt = modal_error_;
        snap_pic_sel = pic_selected_;
        snap_pic_init = pic_initial_;
    }

    const float u = scale.u;
    auto col = vaxp::compute_column(content_rect, u);
    const float cx = col.x;
    const float avail_w = col.w;
    const float start_y = content_rect.top() + 12.0f * u;
    float cy = start_y - scroll_y_;

    const float eff_mx = (modal_ == ModalKind::None) ? mouse_x_ : -1000.0f;
    const float eff_my = (modal_ == ModalKind::None) ? mouse_y_ : -1000.0f;

    // ── 1. Users List Card (exact VAXP `accountspage.cpp` + `userrow.cpp`) ──
    const float user_row_h = 80.0f * u; // UserAvatar::kSize(48) + 2*16 = 80
    const float avatar_sz = 48.0f * u;
    if (!snap_users.empty()) {
        const float card_h = static_cast<float>(snap_users.size()) * user_row_h;
        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(cx, cy, avail_w, card_h), pal, u);

        for (size_t i = 0; i < snap_users.size(); ++i) {
            const auto& acc = snap_users[i];
            float ry = cy + static_cast<float>(i) * user_row_h;
            auto row_r = *nisaba::Rect::from_xywh(cx, ry, avail_w, user_row_h);
            user_row_hits_.emplace_back(row_r, acc.uid);

            float av_cx = cx + 16.0f * u + avatar_sz * 0.5f;
            float av_cy = ry + user_row_h * 0.5f;
            auto av_r = *nisaba::Rect::from_xywh(av_cx - avatar_sz * 0.5f, av_cy - avatar_sz * 0.5f, avatar_sz, avatar_sz);
            avatar_hits_.emplace_back(av_r, acc.uid);

            const bool av_hov = rect_contains(av_r, eff_mx, eff_my);
            if (!av_hov && rect_contains(row_r, eff_mx, eff_my)) {
                auto hr = *nisaba::Rect::from_xywh(cx + 4.0f * u, ry + 3.0f * u, avail_w - 8.0f * u, user_row_h - 6.0f * u);
                canvas.fill_round_rect(hr, 10.0f * u, 10.0f * u, nisaba::Paint(vaxp::hover_fill(pal)));
            }

            // 48px circular avatar with real image + VAXP hover pencil overlay (`userrow.cpp:29-177`)
            draw_user_avatar(canvas, av_cx, av_cy, avatar_sz,
                             acc.real_name.empty() ? acc.username : acc.real_name,
                             acc.avatar_color, u, acc.icon_path);
            auto& hov_ctrl = vaxp::SpringPool::instance().sample(
                "acc:av_hov:" + std::to_string(acc.uid),
                av_hov ? 1.0f : 0.0f,
                nisaba::animation::SpringDescription::from_ratio_and_frequency(1.0f, 36.0f, 1.0f));
            draw_avatar_edit_overlay(canvas, av_cx, av_cy, avatar_sz, std::clamp(hov_ctrl.value(), 0.0f, 1.0f), u);

            // Username + optional real name & role
            float tx = cx + 16.0f * u + avatar_sz + 14.0f * u;
            canvas.draw_text(tx, ry + 35.0f * u, acc.username, nisaba::Paint(pal.ink), 13.8f * u, "sans");
            std::string sub_line = acc.is_admin ? "Administrator" : "Standard";
            if (!acc.real_name.empty() && acc.real_name != acc.username) {
                sub_line = acc.real_name + "  •  " + sub_line;
            }
            canvas.draw_text(tx, ry + 54.0f * u, sub_line, nisaba::Paint(pal.faint), 11.8f * u, "sans");

            // Right side: "Logged in" + VAXP highlight `ⓘ` icon (`userrow.cpp:193-220`)
            float info_cx = cx + avail_w - 26.0f * u;
            vaxp::draw_info_circle(canvas, info_cx, av_cy, 8.2f * u, pal.mint, u);

            if (acc.is_logged_in) {
                const char* li = "Logged in";
                float lw = static_cast<float>(std::string_view(li).size()) * 6.3f * u;
                canvas.draw_text(info_cx - 18.0f * u - lw, av_cy + 4.5f * u, li,
                                 nisaba::Paint(pal.faint), 12.2f * u, "sans");
            }

            if (i + 1 < snap_users.size()) {
                vaxp::draw_row_divider(canvas, cx, avail_w, ry + user_row_h, pal, u, 78.0f);
            }
        }
        cy += card_h + 16.0f * u;
    }

    // ── 2. Full-Width "Add user" StandardButton (`accountspage.cpp` line 44) ──
    {
        const float btn_h = 36.0f * u; // metrics::buttonHeight = 36
        rect_add_user_btn_ = *nisaba::Rect::from_xywh(cx, cy, avail_w, btn_h);
        vaxp::draw_button(canvas, rect_add_user_btn_, "Add user",
                           rect_contains(rect_add_user_btn_, eff_mx, eff_my), false, pal, u);
        cy += btn_h + 24.0f * u;
    }

    const float total_h = (cy + scroll_y_) - start_y + 16.0f * u;
    max_scroll_ = std::max(0.0f, total_h - content_rect.height());
    scroll_y_ = std::clamp(scroll_y_, 0.0f, max_scroll_);
    vaxp::draw_scrollbar(canvas, content_rect, scroll_y_, max_scroll_, total_h, pal, u);

    // ── 3. Modal VAXP Dialog Sheets ──
    if (modal_ == ModalKind::None) return;

    const bool dark = vaxp::is_dark(pal);
    canvas.fill_rect(content_rect, nisaba::Paint(nisaba::Color::from_rgba8(0, 0, 0, dark ? 128 : 72)));

    const UserAccountInfo* sel_acc = nullptr;
    for (const auto& acc : snap_users) {
        if (acc.uid == selected_uid_) { sel_acc = &acc; break; }
    }

    const float dw = std::min((modal_ == ModalKind::ChoosePicture ? 404.0f : 420.0f) * u,
                              content_rect.width() - 48.0f * u);
    const float row_h = 44.0f * u;
    const float pad = 18.0f * u;
    const float inner_w = dw - pad * 2.0f;

    auto draw_modal_shell = [&](float dh, const std::string& title) -> float {
        float dx = content_rect.left() + (content_rect.width() - dw) * 0.5f;
        float dy = content_rect.top() + (content_rect.height() - dh) * 0.5f;
        rect_modal_card_ = *nisaba::Rect::from_xywh(dx, dy, dw, dh);
        float rad = 14.0f * u;
        nisaba::effects::DropShadow sh(0.0f, 10.0f * u, 28.0f * u, nisaba::Color::from_rgba8(0, 0, 0, dark ? 140 : 65));
        canvas.draw_round_rect_shadow(rect_modal_card_, rad, rad, sh);
        nisaba::Color surf = dark ? nisaba::Color::from_rgba8(34, 34, 36, 255) : nisaba::Color::from_rgba8(245, 246, 250, 255);
        canvas.fill_round_rect(rect_modal_card_, rad, rad, nisaba::Paint(surf));
        canvas.stroke_round_rect(rect_modal_card_, rad, rad,
                                 nisaba::Paint(nisaba::Color::from_rgba8(dark ? 255 : 0, dark ? 255 : 0, dark ? 255 : 0, 28)),
                                 nisaba::Stroke{1.0f});
        float tw = static_cast<float>(title.size()) * 7.2f * u;
        canvas.draw_text(dx + (dw - tw) * 0.5f, dy + 28.0f * u, title, nisaba::Paint(pal.ink), 14.2f * u, "sans");
        return dy + 44.0f * u;
    };

    rect_modal_details_avatar_ = {};
    rect_modal_change_pw_ = rect_modal_delete_ = rect_modal_choose_file_ = rect_modal_primary_ = rect_modal_cancel_ = {};
    rect_f_user_ = rect_f_pass_ = rect_f_ver_ = {};
    rect_f_cur_pw_ = rect_f_new_pw_ = rect_f_ver_pw_ = {};

    if (modal_ == ModalKind::ChoosePicture && sel_acc) {
        // Exact VAXP `picturedialog.cpp`:
        // 96px circular preview + 5-column preset Card (56px pictures + 4px ring inset) + [Choose File…] [Cancel] [Save]
        const float preview_sz = 96.0f * u;
        const int cols = 5;
        const size_t n_presets = std::min<size_t>(preset_paths_.size(), 15);
        const int rows = std::max(1, static_cast<int>((n_presets + cols - 1) / cols));
        const float tile_sz = 64.0f * u;    // PictureTile::kSize = 56 + 2*4
        const float tile_pic = 56.0f * u;   // PictureTile::kPictureSize = 56
        const float tile_gap = 6.0f * u;    // metrics::xs
        const float grid_pad = 12.0f * u;
        const float grid_card_h = grid_pad * 2.0f + rows * tile_sz + (rows - 1) * tile_gap;

        const float dh = 44.0f * u + preview_sz + 16.0f * u + grid_card_h + 16.0f * u +
                         (err_txt.empty() ? 0.0f : 22.0f * u) + 34.0f * u + 18.0f * u;
        float my = draw_modal_shell(dh, "Choose a picture");
        float ix = rect_modal_card_.left() + pad;

        // 1. Centered 96px live preview
        float prev_cx = rect_modal_card_.left() + dw * 0.5f;
        float prev_cy = my + preview_sz * 0.5f;
        draw_user_avatar(canvas, prev_cx, prev_cy, preview_sz,
                         sel_acc->real_name.empty() ? sel_acc->username : sel_acc->real_name,
                         sel_acc->avatar_color, u, snap_pic_sel);
        my += preview_sz + 16.0f * u;

        // 2. Preset Pictures Card (5-column circular tile grid)
        auto card_r = *nisaba::Rect::from_xywh(ix, my, inner_w, grid_card_h);
        vaxp::draw_group_box(canvas, card_r, pal, u);

        const float total_grid_w = cols * tile_sz + (cols - 1) * tile_gap;
        const float gx0 = ix + (inner_w - total_grid_w) * 0.5f;
        const float gy0 = my + grid_pad;

        for (size_t i = 0; i < n_presets; ++i) {
            int r_idx = static_cast<int>(i) / cols;
            int c_idx = static_cast<int>(i) % cols;
            float tx = gx0 + c_idx * (tile_sz + tile_gap);
            float ty = gy0 + r_idx * (tile_sz + tile_gap);
            auto tile_r = *nisaba::Rect::from_xywh(tx, ty, tile_sz, tile_sz);
            preset_tile_hits_.emplace_back(tile_r, preset_paths_[i]);

            const bool selected = (!snap_pic_sel.empty() && preset_paths_[i] == snap_pic_sel);
            const bool hovered = rect_contains(tile_r, mouse_x_, mouse_y_);
            float tcx = tx + tile_sz * 0.5f;
            float tcy = ty + tile_sz * 0.5f;

            draw_user_avatar(canvas, tcx, tcy, tile_pic, "", sel_acc->avatar_color, u, preset_paths_[i]);

            if (selected || hovered) {
                auto mc = pal.mint.to_color_u8();
                uint8_t ra = selected ? 255 : static_cast<uint8_t>(std::lround(0.45f * 255.0f));
                canvas.stroke_circle(tcx, tcy, tile_sz * 0.5f - 1.0f * u,
                                     nisaba::Paint(nisaba::Color::from_rgba8(mc.r, mc.g, mc.b, ra)),
                                     nisaba::Stroke{2.0f * u});
            }
        }

        float by = my + grid_card_h + 16.0f * u;
        if (!err_txt.empty()) {
            canvas.draw_text(ix + 4.0f * u, by + 6.0f * u, err_txt, nisaba::Paint(pal.alert), 11.4f * u, "sans");
            by += 22.0f * u;
        }

        // 3. Bottom button row: [Choose File…]   [Cancel] [Save] (`picturedialog.cpp:212-223`)
        const float bh = 34.0f * u;
        const float choose_w = 114.0f * u;
        const float cancel_w = 78.0f * u;
        const float save_w = 78.0f * u;
        rect_modal_choose_file_ = *nisaba::Rect::from_xywh(ix, by, choose_w, bh);
        vaxp::draw_button(canvas, rect_modal_choose_file_,
                           file_dialog_open_.load() ? "Opening…" : "Choose File…",
                           rect_contains(rect_modal_choose_file_, mouse_x_, mouse_y_), false, pal, u);

        rect_modal_primary_ = *nisaba::Rect::from_xywh(ix + inner_w - save_w, by, save_w, bh);
        rect_modal_cancel_  = *nisaba::Rect::from_xywh(rect_modal_primary_.left() - 8.0f * u - cancel_w, by, cancel_w, bh);
        vaxp::draw_button(canvas, rect_modal_cancel_, "Cancel",
                           rect_contains(rect_modal_cancel_, mouse_x_, mouse_y_), false, pal, u);

        const bool can_save = !snap_pic_sel.empty() && snap_pic_sel != snap_pic_init && !busy_.load();
        vaxp::draw_button(canvas, rect_modal_primary_, busy_.load() ? "Saving…" : "Save",
                           can_save && rect_contains(rect_modal_primary_, mouse_x_, mouse_y_), can_save, pal, u);
    } else if (modal_ == ModalKind::UserDetails && sel_acc) {
        const float av_sz = 64.0f * u;
        const float dh = 44.0f * u + av_sz + 14.0f * u + row_h * 4.0f + 68.0f * u;
        float my = draw_modal_shell(dh, sel_acc->username);
        float ix = rect_modal_card_.left() + pad;

        // Clickable 64px avatar at top of UserDetails to also edit picture directly
        float av_cx = rect_modal_card_.left() + dw * 0.5f;
        float av_cy = my + av_sz * 0.5f;
        rect_modal_details_avatar_ = *nisaba::Rect::from_xywh(av_cx - av_sz * 0.5f, my, av_sz, av_sz);
        draw_user_avatar(canvas, av_cx, av_cy, av_sz,
                         sel_acc->real_name.empty() ? sel_acc->username : sel_acc->real_name,
                         sel_acc->avatar_color, u, sel_acc->icon_path);
        const bool det_av_hov = rect_contains(rect_modal_details_avatar_, mouse_x_, mouse_y_);
        auto& det_hov_ctrl = vaxp::SpringPool::instance().sample(
            "acc:det_av_hov", det_av_hov ? 1.0f : 0.0f,
            nisaba::animation::SpringDescription::from_ratio_and_frequency(1.0f, 36.0f, 1.0f));
        draw_avatar_edit_overlay(canvas, av_cx, av_cy, av_sz, std::clamp(det_hov_ctrl.value(), 0.0f, 1.0f), u);
        my += av_sz + 14.0f * u;

        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(ix, my, inner_w, row_h * 4.0f), pal, u);
        auto draw_ir = [&](float y, const char* k, const std::string& v, bool div) {
            canvas.draw_text(ix + 14.0f * u, y + row_h * 0.5f + 4.5f * u, k, nisaba::Paint(pal.ink), 13.0f * u, "sans");
            float vw = static_cast<float>(v.size()) * 6.3f * u;
            canvas.draw_text(ix + inner_w - 14.0f * u - vw, y + row_h * 0.5f + 4.5f * u, v, nisaba::Paint(pal.faint), 12.2f * u, "sans");
            if (div) vaxp::draw_row_divider(canvas, ix, inner_w, y + row_h, pal, u);
        };
        draw_ir(my, "Account type", sel_acc->is_admin ? "Administrator" : "Standard", true);
        draw_ir(my + row_h, "User ID", std::to_string(sel_acc->uid), true);
        draw_ir(my + row_h * 2.0f, "Home folder", sel_acc->home_dir, true);

        rect_modal_change_pw_ = vaxp::draw_navigation_row(
            canvas, ix, inner_w, my + row_h * 3.0f, row_h, "Change password…", "",
            false, mouse_x_, mouse_y_, pal, u, false);

        float by = my + row_h * 4.0f + 16.0f * u;
        float bh = 34.0f * u;
        if (!sel_acc->is_logged_in) {
            rect_modal_delete_ = *nisaba::Rect::from_xywh(ix, by, 134.0f * u, bh);
            vaxp::draw_button(canvas, rect_modal_delete_, "Delete this user",
                               rect_contains(rect_modal_delete_, mouse_x_, mouse_y_), false, pal, u, true);
        }
        rect_modal_cancel_ = *nisaba::Rect::from_xywh(ix + inner_w - 86.0f * u, by, 86.0f * u, bh);
        vaxp::draw_button(canvas, rect_modal_cancel_, "Done",
                           rect_contains(rect_modal_cancel_, mouse_x_, mouse_y_), true, pal, u);
    } else if (modal_ == ModalKind::ConfirmDelete && sel_acc) {
        const float dh = 166.0f * u + (err_txt.empty() ? 0.0f : 22.0f * u);
        float my = draw_modal_shell(dh, "Delete this user");
        float ix = rect_modal_card_.left() + pad;
        canvas.draw_text(ix, my + 18.0f * u, "Delete user \"" + sel_acc->username + "\"?",
                         nisaba::Paint(pal.ink), 13.0f * u, "sans");
        canvas.draw_text(ix, my + 38.0f * u, "Their home directory and contents will be permanently deleted.",
                         nisaba::Paint(pal.faint), 11.4f * u, "sans");
        float by = my + 60.0f * u;
        if (!err_txt.empty()) {
            canvas.draw_text(ix, by, err_txt, nisaba::Paint(pal.alert), 11.4f * u, "sans");
            by += 22.0f * u;
        }
        float bw = (inner_w - 10.0f * u) * 0.5f, bh = 34.0f * u;
        rect_modal_cancel_ = *nisaba::Rect::from_xywh(ix, by, bw, bh);
        vaxp::draw_button(canvas, rect_modal_cancel_, "Cancel", rect_contains(rect_modal_cancel_, mouse_x_, mouse_y_), false, pal, u);
        rect_modal_primary_ = *nisaba::Rect::from_xywh(ix + bw + 10.0f * u, by, bw, bh);
        vaxp::draw_button(canvas, rect_modal_primary_, busy_.load() ? "Deleting..." : "Delete",
                           rect_contains(rect_modal_primary_, mouse_x_, mouse_y_), false, pal, u, true);
    } else if (modal_ == ModalKind::ChangePassword && sel_acc) {
        const float dh = 44.0f * u + row_h * 3.0f + 72.0f * u + (err_txt.empty() ? 0.0f : 22.0f * u);
        float my = draw_modal_shell(dh, "Change password");
        float ix = rect_modal_card_.left() + pad;
        const float fw = 196.0f * u, fh = 30.0f * u;
        const float fx = ix + inner_w - 14.0f * u - fw;

        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(ix, my, inner_w, row_h * 3.0f), pal, u);
        canvas.draw_text(ix + 14.0f * u, my + row_h * 0.5f + 4.5f * u, "User name", nisaba::Paint(pal.ink), 13.0f * u, "sans");
        float uw = static_cast<float>(sel_acc->username.size()) * 6.4f * u;
        canvas.draw_text(ix + inner_w - 14.0f * u - uw, my + row_h * 0.5f + 4.5f * u, sel_acc->username,
                         nisaba::Paint(pal.faint), 12.4f * u, "sans");
        vaxp::draw_row_divider(canvas, ix, inner_w, my + row_h, pal, u);

        float r2 = my + row_h;
        canvas.draw_text(ix + 14.0f * u, r2 + row_h * 0.5f + 4.5f * u, "New password", nisaba::Paint(pal.ink), 13.0f * u, "sans");
        rect_f_new_pw_ = *nisaba::Rect::from_xywh(fx, r2 + (row_h - fh) * 0.5f, fw, fh);
        vaxp::draw_text_field(canvas, rect_f_new_pw_, masked_dots(form_new_pass_.size()), "Required",
                               focused_field_ == FieldId::PassNew, !busy_.load(), caret_phase_, pal, u);
        vaxp::draw_row_divider(canvas, ix, inner_w, r2 + row_h, pal, u);

        float r3 = r2 + row_h;
        canvas.draw_text(ix + 14.0f * u, r3 + row_h * 0.5f + 4.5f * u, "Verify password", nisaba::Paint(pal.ink), 13.0f * u, "sans");
        rect_f_ver_pw_ = *nisaba::Rect::from_xywh(fx, r3 + (row_h - fh) * 0.5f, fw, fh);
        vaxp::draw_text_field(canvas, rect_f_ver_pw_, masked_dots(form_ver_pass_.size()), "Required",
                               focused_field_ == FieldId::PassVerify, !busy_.load(), caret_phase_, pal, u);

        float by = my + row_h * 3.0f + 16.0f * u;
        if (!err_txt.empty()) {
            canvas.draw_text(ix + 4.0f * u, by + 6.0f * u, err_txt, nisaba::Paint(pal.alert), 11.4f * u, "sans");
            by += 22.0f * u;
        }
        float bw = (inner_w - 10.0f * u) * 0.5f, bh = 34.0f * u;
        rect_modal_cancel_ = *nisaba::Rect::from_xywh(ix, by, bw, bh);
        vaxp::draw_button(canvas, rect_modal_cancel_, "Cancel", rect_contains(rect_modal_cancel_, mouse_x_, mouse_y_), false, pal, u);
        rect_modal_primary_ = *nisaba::Rect::from_xywh(ix + bw + 10.0f * u, by, bw, bh);
        vaxp::draw_button(canvas, rect_modal_primary_, busy_.load() ? "Saving..." : "Change password",
                           rect_contains(rect_modal_primary_, mouse_x_, mouse_y_), true, pal, u);
    } else if (modal_ == ModalKind::AddUser) {
        const float dh = 44.0f * u + row_h * 4.0f + 72.0f * u + (err_txt.empty() ? 0.0f : 22.0f * u);
        float my = draw_modal_shell(dh, "Add new user");
        float ix = rect_modal_card_.left() + pad;
        const float fw = 196.0f * u, fh = 30.0f * u;
        const float fx = ix + inner_w - 14.0f * u - fw;

        vaxp::draw_group_box(canvas, *nisaba::Rect::from_xywh(ix, my, inner_w, row_h * 4.0f), pal, u);
        float ry = my;
        canvas.draw_text(ix + 14.0f * u, ry + row_h * 0.5f + 4.5f * u, "User name", nisaba::Paint(pal.ink), 13.0f * u, "sans");
        rect_f_user_ = *nisaba::Rect::from_xywh(fx, ry + (row_h - fh) * 0.5f, fw, fh);
        vaxp::draw_text_field(canvas, rect_f_user_, form_username_, "Required",
                               focused_field_ == FieldId::AddUsername, !busy_.load(), caret_phase_, pal, u);
        vaxp::draw_row_divider(canvas, ix, inner_w, ry + row_h, pal, u);

        ry += row_h;
        canvas.draw_text(ix + 14.0f * u, ry + row_h * 0.5f + 4.5f * u, "Password", nisaba::Paint(pal.ink), 13.0f * u, "sans");
        rect_f_pass_ = *nisaba::Rect::from_xywh(fx, ry + (row_h - fh) * 0.5f, fw, fh);
        vaxp::draw_text_field(canvas, rect_f_pass_, masked_dots(form_password_.size()), "Required",
                               focused_field_ == FieldId::AddPassword, !busy_.load(), caret_phase_, pal, u);
        vaxp::draw_row_divider(canvas, ix, inner_w, ry + row_h, pal, u);

        ry += row_h;
        canvas.draw_text(ix + 14.0f * u, ry + row_h * 0.5f + 4.5f * u, "Verify password", nisaba::Paint(pal.ink), 13.0f * u, "sans");
        rect_f_ver_ = *nisaba::Rect::from_xywh(fx, ry + (row_h - fh) * 0.5f, fw, fh);
        vaxp::draw_text_field(canvas, rect_f_ver_, masked_dots(form_verify_.size()), "Required",
                               focused_field_ == FieldId::AddVerify, !busy_.load(), caret_phase_, pal, u);
        vaxp::draw_row_divider(canvas, ix, inner_w, ry + row_h, pal, u);

        ry += row_h;
        canvas.draw_text(ix + 14.0f * u, ry + row_h * 0.5f + 4.5f * u, "Account type", nisaba::Paint(pal.ink), 13.0f * u, "sans");
        auto tray_r = *nisaba::Rect::from_xywh(fx, ry + (row_h - fh) * 0.5f, fw, fh);
        rects_type_segs_ = vaxp::draw_segmented_control(
            canvas, tray_r, {"Standard", "Admin"}, form_account_type_,
            mouse_x_, mouse_y_, pal, u, "seg:accounts:add_type");

        float by = my + row_h * 4.0f + 16.0f * u;
        if (!err_txt.empty()) {
            canvas.draw_text(ix + 4.0f * u, by + 6.0f * u, err_txt, nisaba::Paint(pal.alert), 11.4f * u, "sans");
            by += 22.0f * u;
        }
        float bw = (inner_w - 10.0f * u) * 0.5f, bh = 34.0f * u;
        rect_modal_cancel_ = *nisaba::Rect::from_xywh(ix, by, bw, bh);
        vaxp::draw_button(canvas, rect_modal_cancel_, "Cancel", rect_contains(rect_modal_cancel_, mouse_x_, mouse_y_), false, pal, u);
        rect_modal_primary_ = *nisaba::Rect::from_xywh(ix + bw + 10.0f * u, by, bw, bh);
        vaxp::draw_button(canvas, rect_modal_primary_, busy_.load() ? "Adding..." : "Add",
                           rect_contains(rect_modal_primary_, mouse_x_, mouse_y_), true, pal, u);
    }
}

bool AccountsView::handle_pointer_down(float x, float y) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) {
        focused_field_ = FieldId::None;
        return false;
    }

    if (modal_ != ModalKind::None) {
        if (rect_modal_cancel_.width() > 0.0f && rect_contains(rect_modal_cancel_, x, y)) {
            if (!busy_.load() && !file_dialog_open_.load()) {
                modal_ = ModalKind::None;
                focused_field_ = FieldId::None;
                modal_error_.clear();
            }
            return true;
        }

        if (modal_ == ModalKind::ChoosePicture) {
            for (const auto& [tr, p] : preset_tile_hits_) {
                if (rect_contains(tr, x, y)) {
                    std::lock_guard<std::mutex> lock(data_mutex_);
                    pic_selected_ = p;
                    modal_error_.clear();
                    return true;
                }
            }
            if (rect_modal_choose_file_.width() > 0.0f && rect_contains(rect_modal_choose_file_, x, y)) {
                launch_choose_file_dialog();
                return true;
            }
            if (rect_modal_primary_.width() > 0.0f && rect_contains(rect_modal_primary_, x, y)) {
                submit_save_picture();
                return true;
            }
        } else if (modal_ == ModalKind::UserDetails) {
            if (rect_modal_details_avatar_.width() > 0.0f && rect_contains(rect_modal_details_avatar_, x, y)) {
                open_picture_dialog(selected_uid_);
                return true;
            }
            if (rect_modal_change_pw_.width() > 0.0f && rect_contains(rect_modal_change_pw_, x, y)) {
                form_cur_pass_.clear();
                form_new_pass_.clear();
                form_ver_pass_.clear();
                modal_error_.clear();
                modal_ = ModalKind::ChangePassword;
                focused_field_ = FieldId::PassNew;
                caret_phase_ = 0.0f;
                return true;
            }
            if (rect_modal_delete_.width() > 0.0f && rect_contains(rect_modal_delete_, x, y)) {
                modal_error_.clear();
                modal_ = ModalKind::ConfirmDelete;
                return true;
            }
        } else if (modal_ == ModalKind::ConfirmDelete) {
            if (rect_modal_primary_.width() > 0.0f && rect_contains(rect_modal_primary_, x, y)) {
                submit_delete_user();
                return true;
            }
        } else if (modal_ == ModalKind::ChangePassword) {
            if (rect_contains(rect_f_new_pw_, x, y)) { focused_field_ = FieldId::PassNew; caret_phase_ = 0.0f; return true; }
            if (rect_contains(rect_f_ver_pw_, x, y)) { focused_field_ = FieldId::PassVerify; caret_phase_ = 0.0f; return true; }
            if (rect_contains(rect_modal_primary_, x, y)) { submit_change_password(); return true; }
        } else if (modal_ == ModalKind::AddUser) {
            if (rect_contains(rect_f_user_, x, y)) { focused_field_ = FieldId::AddUsername; caret_phase_ = 0.0f; return true; }
            if (rect_contains(rect_f_pass_, x, y)) { focused_field_ = FieldId::AddPassword; caret_phase_ = 0.0f; return true; }
            if (rect_contains(rect_f_ver_, x, y))  { focused_field_ = FieldId::AddVerify;   caret_phase_ = 0.0f; return true; }
            for (size_t i = 0; i < rects_type_segs_.size(); ++i) {
                if (rect_contains(rects_type_segs_[i], x, y)) {
                    form_account_type_ = static_cast<int>(i);
                    return true;
                }
            }
            if (rect_contains(rect_modal_primary_, x, y)) { submit_add_user(); return true; }
        }

        // Click outside modal card closes it
        if (!rect_contains(rect_modal_card_, x, y) && !busy_.load() && !file_dialog_open_.load()) {
            modal_ = ModalKind::None;
            focused_field_ = FieldId::None;
            modal_error_.clear();
        }
        return true;
    }

    // 1. Check 48px circular avatar click first -> opens VAXP `PictureDialog`
    for (const auto& [ar, uid] : avatar_hits_) {
        if (rect_contains(ar, x, y)) {
            open_picture_dialog(uid);
            return true;
        }
    }

    // 2. Check UserRow / info icon click -> opens `UserDetails`
    for (const auto& [r, uid] : user_row_hits_) {
        if (rect_contains(r, x, y)) {
            selected_uid_ = uid;
            modal_error_.clear();
            modal_ = ModalKind::UserDetails;
            focused_field_ = FieldId::None;
            return true;
        }
    }

    if (rect_contains(rect_add_user_btn_, x, y)) {
        form_username_.clear();
        form_password_.clear();
        form_verify_.clear();
        form_account_type_ = 0;
        modal_error_.clear();
        modal_ = ModalKind::AddUser;
        focused_field_ = FieldId::AddUsername;
        caret_phase_ = 0.0f;
        return true;
    }

    return false;
}

bool AccountsView::handle_text_input(std::string_view text) {
    if (modal_ == ModalKind::None || busy_.load()) return false;
    std::string* dst = active_field_ptr();
    if (!dst) return false;
    size_t max_len = (focused_field_ == FieldId::AddUsername) ? 32 : 64;
    for (char c : text) {
        if (dst->size() >= max_len) break;
        if (static_cast<unsigned char>(c) >= 32 && c != 127) {
            dst->push_back(c);
        }
    }
    caret_phase_ = 0.0f;
    modal_error_.clear();
    return true;
}

bool AccountsView::handle_key_down(int key, int /*mods*/) {
    if (modal_ == ModalKind::None) return false;
    if (is_esc_key(key) && !busy_.load() && !file_dialog_open_.load()) {
        modal_ = ModalKind::None;
        focused_field_ = FieldId::None;
        modal_error_.clear();
        return true;
    }
    if (busy_.load() || file_dialog_open_.load()) return true;

    std::string* dst = active_field_ptr();
    if (dst && is_bs_key(key)) {
        if (!dst->empty()) dst->pop_back();
        caret_phase_ = 0.0f;
        modal_error_.clear();
        return true;
    }
    if (is_ret_key(key)) {
        if (modal_ == ModalKind::AddUser) submit_add_user();
        else if (modal_ == ModalKind::ChangePassword) submit_change_password();
        else if (modal_ == ModalKind::ConfirmDelete) submit_delete_user();
        else if (modal_ == ModalKind::ChoosePicture) submit_save_picture();
        return true;
    }
    return false;
}

bool AccountsView::handle_scroll(float x, float y, float dy) {
    if (last_content_rect_.width() > 0.0f && !rect_contains(last_content_rect_, x, y)) return false;
    if (modal_ != ModalKind::None) return true;
    if (max_scroll_ <= 0.0f) return false;
    float step = (std::abs(dy) > 10.0f) ? (dy * 2.5f) : (dy * 36.0f);
    scroll_y_ = std::clamp(scroll_y_ - step, 0.0f, max_scroll_);
    return true;
}

} // namespace settings
