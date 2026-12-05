#pragma once
/// @file audio_service.hpp
/// @brief Sovereign PulseAudio & PipeWire Audio Engine for Obsidian Settings.
/// Provides real-time output/input volume, mute, stereo balance, sink/source device switching,
/// and per-application playback stream mixer controls.

#include <string>
#include <vector>
#include <functional>
#include <memory>
#include <mutex>
#include <atomic>
#include <cstdint>

namespace settings::services {

struct AudioSinkDevice {
    std::string sink_name;
    std::string port_name;
    std::string description;
    std::string subtitle;
    bool is_active{false};
};

struct AudioSourceDevice {
    std::string source_name;
    std::string port_name;
    std::string description;
    std::string subtitle;
    bool is_active{false};
};

struct AudioAppStream {
    uint32_t index{0};
    std::string name;
    std::string media_name;
    int volume{100};
    bool muted{false};
    uint8_t channels{2};
};

class AudioService {
public:
    static AudioService& instance() {
        static AudioService s_instance;
        return s_instance;
    }

    AudioService(const AudioService&) = delete;
    AudioService& operator=(const AudioService&) = delete;

    /// Initializes connection to PulseAudio / PipeWire daemon
    bool init();

    /// Shuts down connection and thread resources
    void shutdown();

    /// Connection status
    [[nodiscard]] bool is_connected() const;

    // ── Output (Sink) Controls ─────────────────────────────────────────────
    /// Master output volume (0..150%, nominal 0..100%)
    [[nodiscard]] int volume() const;
    void set_volume(int percent);

    /// Master output mute state
    [[nodiscard]] bool is_muted() const;
    void set_muted(bool muted);
    void toggle_muted();

    /// Stereo L/R balance (-1.0 = full left, 0.0 = center, +1.0 = full right)
    [[nodiscard]] float balance() const;
    [[nodiscard]] bool supports_balance() const;
    void set_balance(float bal);

    /// Formatted active audio output device description
    [[nodiscard]] std::string active_device_name() const;

    /// Available audio output devices (sinks and available ports)
    [[nodiscard]] std::vector<AudioSinkDevice> get_output_devices() const;

    /// Switches the active audio output sink and optional port
    void set_output_device(const std::string& sink_name, const std::string& port_name);

    // ── Input (Microphone / Source) Controls ───────────────────────────────
    /// Default input volume (0..150%, nominal 0..100%)
    [[nodiscard]] int input_volume() const;
    void set_input_volume(int percent);

    /// Default input mute state
    [[nodiscard]] bool is_input_muted() const;
    void set_input_muted(bool muted);
    void toggle_input_muted();

    /// Formatted active audio input device description
    [[nodiscard]] std::string active_input_device_name() const;

    /// Available audio input devices (real microphones / line-in, excluding sink monitors)
    [[nodiscard]] std::vector<AudioSourceDevice> get_input_devices() const;

    /// Switches the active audio input source and optional port
    void set_input_device(const std::string& source_name, const std::string& port_name);

    /// Live microphone peak monitor (PA_STREAM_PEAK_DETECT, 0.0..1.0)
    void set_input_monitor_enabled(bool enabled);
    [[nodiscard]] float input_peak_level() const;

    // ── Per-Application Playback Streams ───────────────────────────────────
    [[nodiscard]] std::vector<AudioAppStream> get_app_streams() const;
    void set_app_volume(uint32_t stream_index, uint8_t channels, int percent);
    void set_app_muted(uint32_t stream_index, bool muted);

    /// Register a notification callback triggered when volume, mute, devices, or streams change
    void set_on_changed(std::function<void()> cb);

private:
    AudioService();
    ~AudioService();

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace settings::services
