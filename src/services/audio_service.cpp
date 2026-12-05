#include "settings/services/audio_service.hpp"
#include <pulse/pulseaudio.h>
#include <pulse/thread-mainloop.h>
#include <iostream>
#include <cstring>
#include <algorithm>
#include <cmath>

namespace settings::services {

struct AudioService::Impl {
    AudioService* parent{nullptr};

    pa_threaded_mainloop* mainloop{nullptr};
    pa_context* ctx{nullptr};

    std::atomic<bool> is_connected{false};
    std::atomic<int> volume{50};
    std::atomic<bool> muted{false};
    std::atomic<float> balance{0.0f};
    std::atomic<bool> can_balance{false};

    std::atomic<int> input_volume{80};
    std::atomic<bool> input_muted{false};
    std::atomic<float> input_peak{0.0f};
    std::atomic<bool> monitor_enabled{false};
    pa_stream* peak_stream{nullptr};
    std::string peak_stream_source;

    static void peak_read_cb(pa_stream* s, size_t nbytes, void* userdata) {
        auto* self = static_cast<Impl*>(userdata);
        const void* data = nullptr;
        size_t len = 0;
        if (pa_stream_peek(s, &data, &len) < 0) return;
        if (data && len >= sizeof(float)) {
            const float* samples = static_cast<const float*>(data);
            size_t count = len / sizeof(float);
            float peak = 0.0f;
            for (size_t i = 0; i < count; ++i) {
                float v = std::abs(samples[i]);
                if (std::isfinite(v) && v > peak) peak = v;
            }
            self->input_peak.store(std::clamp(peak, 0.0f, 1.0f), std::memory_order_relaxed);
        } else if (len == 0 && nbytes > 0) {
            return;
        }
        if (len > 0) {
            pa_stream_drop(s);
        }
    }

    void stop_peak_stream_locked() {
        if (peak_stream) {
            pa_stream_set_read_callback(peak_stream, nullptr, nullptr);
            pa_stream_disconnect(peak_stream);
            pa_stream_unref(peak_stream);
            peak_stream = nullptr;
        }
        peak_stream_source.clear();
        input_peak.store(0.0f, std::memory_order_relaxed);
    }

    void sync_peak_stream_locked() {
        if (!ctx || !is_connected.load() || !monitor_enabled.load()) {
            stop_peak_stream_locked();
            return;
        }
        std::string src;
        {
            std::lock_guard<std::mutex> lock(data_mutex);
            src = default_source_name;
        }
        if (src.empty()) {
            stop_peak_stream_locked();
            return;
        }
        if (peak_stream && peak_stream_source == src) return;

        stop_peak_stream_locked();

        pa_sample_spec spec{};
        spec.format = PA_SAMPLE_FLOAT32;
        spec.rate = 25;
        spec.channels = 1;

        pa_stream* s = pa_stream_new(ctx, "Settings Input Level", &spec, nullptr);
        if (!s) return;

        pa_stream_set_read_callback(s, peak_read_cb, this);
        pa_buffer_attr attr{};
        attr.maxlength = static_cast<uint32_t>(-1);
        attr.fragsize = sizeof(float);

        auto flags = static_cast<pa_stream_flags_t>(
            PA_STREAM_DONT_MOVE | PA_STREAM_PEAK_DETECT | PA_STREAM_ADJUST_LATENCY);
        if (pa_stream_connect_record(s, src.c_str(), &attr, flags) < 0) {
            pa_stream_unref(s);
            return;
        }
        peak_stream = s;
        peak_stream_source = src;
    }

    mutable std::mutex data_mutex;
    std::string default_sink_name;
    std::string active_device_desc{"No Output Device"};
    uint8_t default_sink_channels{2};
    pa_channel_map default_sink_map{};
    pa_cvolume default_sink_cvolume{};
    bool has_sink_map{false};

    std::string default_source_name;
    std::string active_input_desc{"No Input Device"};
    uint8_t default_source_channels{1};

    std::vector<AudioSinkDevice> output_devices;
    std::vector<AudioSinkDevice> pending_output_devices;

    std::vector<AudioSourceDevice> input_devices;
    std::vector<AudioSourceDevice> pending_input_devices;

    std::vector<AudioAppStream> app_streams;
    std::vector<AudioAppStream> pending_app_streams;

    std::function<void()> on_changed_cb;

    void notify_changed() {
        std::function<void()> cb;
        {
            std::lock_guard<std::mutex> lock(data_mutex);
            cb = on_changed_cb;
        }
        if (cb) {
            cb();
        }
    }

    static void request_full_refresh(pa_context* c, Impl* self) {
        if (auto* o = pa_context_get_server_info(c, server_info_cb, self)) pa_operation_unref(o);

        self->pending_output_devices.clear();
        if (auto* o = pa_context_get_sink_info_list(c, sink_list_cb, self)) pa_operation_unref(o);

        self->pending_input_devices.clear();
        if (auto* o = pa_context_get_source_info_list(c, source_list_cb, self)) pa_operation_unref(o);

        self->pending_app_streams.clear();
        if (auto* o = pa_context_get_sink_input_info_list(c, sink_input_list_cb, self)) pa_operation_unref(o);
    }

    // --- PulseAudio Callbacks ---
    static void context_state_cb(pa_context* c, void* userdata) {
        auto* self = static_cast<Impl*>(userdata);
        pa_context_state_t state = pa_context_get_state(c);

        switch (state) {
            case PA_CONTEXT_READY: {
                self->is_connected.store(true);
                std::cout << "[+] [AudioService] Connected to PulseAudio/PipeWire\n";

                pa_context_set_subscribe_callback(c, subscribe_cb, self);
                pa_operation* o_sub = pa_context_subscribe(c,
                    static_cast<pa_subscription_mask_t>(
                        PA_SUBSCRIPTION_MASK_SINK |
                        PA_SUBSCRIPTION_MASK_SOURCE |
                        PA_SUBSCRIPTION_MASK_SINK_INPUT |
                        PA_SUBSCRIPTION_MASK_SERVER
                    ), nullptr, nullptr);
                if (o_sub) pa_operation_unref(o_sub);

                request_full_refresh(c, self);
                break;
            }
            case PA_CONTEXT_FAILED:
            case PA_CONTEXT_TERMINATED:
                self->is_connected.store(false);
                break;
            default:
                break;
        }
    }

    static void subscribe_cb(pa_context* c, pa_subscription_event_type_t t, uint32_t /*idx*/, void* userdata) {
        auto* self = static_cast<Impl*>(userdata);
        auto fac = t & PA_SUBSCRIPTION_EVENT_FACILITY_MASK;

        if (fac == PA_SUBSCRIPTION_EVENT_SERVER) {
            request_full_refresh(c, self);
            return;
        }
        if (fac == PA_SUBSCRIPTION_EVENT_SINK) {
            if (auto* o = pa_context_get_server_info(c, server_info_cb, self)) pa_operation_unref(o);
            self->pending_output_devices.clear();
            if (auto* o = pa_context_get_sink_info_list(c, sink_list_cb, self)) pa_operation_unref(o);
        } else if (fac == PA_SUBSCRIPTION_EVENT_SOURCE) {
            if (auto* o = pa_context_get_server_info(c, server_info_cb, self)) pa_operation_unref(o);
            self->pending_input_devices.clear();
            if (auto* o = pa_context_get_source_info_list(c, source_list_cb, self)) pa_operation_unref(o);
        } else if (fac == PA_SUBSCRIPTION_EVENT_SINK_INPUT) {
            self->pending_app_streams.clear();
            if (auto* o = pa_context_get_sink_input_info_list(c, sink_input_list_cb, self)) pa_operation_unref(o);
        }
    }

    static void server_info_cb(pa_context* c, const pa_server_info* i, void* userdata) {
        auto* self = static_cast<Impl*>(userdata);
        if (!i) return;

        std::string sink_name = i->default_sink_name ? i->default_sink_name : "";
        std::string source_name = i->default_source_name ? i->default_source_name : "";

        {
            std::lock_guard<std::mutex> lock(self->data_mutex);
            self->default_sink_name = sink_name;
            self->default_source_name = source_name;
        }

        if (!sink_name.empty()) {
            if (auto* o = pa_context_get_sink_info_by_name(c, sink_name.c_str(), default_sink_info_cb, self)) {
                pa_operation_unref(o);
            }
        }
        if (!source_name.empty()) {
            if (auto* o = pa_context_get_source_info_by_name(c, source_name.c_str(), default_source_info_cb, self)) {
                pa_operation_unref(o);
            }
        }
        if (self->monitor_enabled.load()) {
            self->sync_peak_stream_locked();
        }
    }

    static void default_sink_info_cb(pa_context* /*c*/, const pa_sink_info* i, int eol, void* userdata) {
        auto* self = static_cast<Impl*>(userdata);
        if (eol > 0 || !i) return;

        pa_cvolume cv = i->volume;
        int vol = static_cast<int>((pa_cvolume_max(&cv) * 100ULL + PA_VOLUME_NORM / 2) / PA_VOLUME_NORM);
        bool muted = (i->mute != 0);

        bool can_bal = pa_channel_map_can_balance(&i->channel_map) != 0;
        float bal = can_bal ? std::clamp(pa_cvolume_get_balance(&cv, &i->channel_map), -1.0f, 1.0f) : 0.0f;

        self->volume.store(std::clamp(vol, 0, 150));
        self->muted.store(muted);
        self->can_balance.store(can_bal);
        self->balance.store(bal);

        std::string desc;
        if (i->active_port && i->active_port->description && std::strlen(i->active_port->description) > 0) {
            desc = i->active_port->description;
        } else if (i->description && std::strlen(i->description) > 0) {
            desc = i->description;
        } else {
            desc = "Speaker";
        }

        {
            std::lock_guard<std::mutex> lock(self->data_mutex);
            self->active_device_desc = desc;
            self->default_sink_channels = (cv.channels > 0 && cv.channels <= PA_CHANNELS_MAX) ? cv.channels : 2;
            self->default_sink_map = i->channel_map;
            self->default_sink_cvolume = cv;
            self->has_sink_map = true;
        }

        self->notify_changed();
    }

    static void default_source_info_cb(pa_context* /*c*/, const pa_source_info* i, int eol, void* userdata) {
        auto* self = static_cast<Impl*>(userdata);
        if (eol > 0 || !i) return;

        pa_cvolume cv = i->volume;
        int vol = static_cast<int>((pa_cvolume_avg(&cv) * 100ULL + PA_VOLUME_NORM / 2) / PA_VOLUME_NORM);
        bool muted = (i->mute != 0);

        self->input_volume.store(std::clamp(vol, 0, 150));
        self->input_muted.store(muted);

        std::string desc;
        if (i->active_port && i->active_port->description && std::strlen(i->active_port->description) > 0) {
            desc = i->active_port->description;
        } else if (i->description && std::strlen(i->description) > 0) {
            desc = i->description;
        } else {
            desc = "Microphone";
        }

        {
            std::lock_guard<std::mutex> lock(self->data_mutex);
            self->active_input_desc = desc;
            self->default_source_channels = (cv.channels > 0 && cv.channels <= PA_CHANNELS_MAX) ? cv.channels : 1;
        }

        self->notify_changed();
    }

    static void sink_list_cb(pa_context* /*c*/, const pa_sink_info* i, int eol, void* userdata) {
        auto* self = static_cast<Impl*>(userdata);
        if (eol > 0) {
            {
                std::lock_guard<std::mutex> lock(self->data_mutex);
                self->output_devices = std::move(self->pending_output_devices);
                self->pending_output_devices.clear();
            }
            self->notify_changed();
            return;
        }

        if (!i) return;

        std::string cur_def;
        {
            std::lock_guard<std::mutex> lock(self->data_mutex);
            cur_def = self->default_sink_name;
        }

        bool is_def = (cur_def == (i->name ? i->name : ""));
        std::string sink_desc = (i->description && std::strlen(i->description) > 0) ? i->description : (i->name ? i->name : "Audio Output");

        if (i->n_ports > 0) {
            for (uint32_t p = 0; p < i->n_ports; ++p) {
                pa_sink_port_info* port = i->ports[p];
                if (!port || port->available == PA_PORT_AVAILABLE_NO) {
                    continue;
                }

                AudioSinkDevice dev;
                dev.sink_name = i->name ? i->name : "";
                dev.port_name = port->name ? port->name : "";
                dev.description = (port->description && std::strlen(port->description) > 0) ? port->description : sink_desc;
                dev.subtitle = (dev.description != sink_desc) ? sink_desc : (is_def ? "Default Output" : "Audio Output");
                dev.is_active = is_def && (i->active_port && port->name && std::strcmp(i->active_port->name, port->name) == 0);

                self->pending_output_devices.push_back(std::move(dev));
            }
        } else {
            AudioSinkDevice dev;
            dev.sink_name = i->name ? i->name : "";
            dev.port_name = "";
            dev.description = sink_desc;
            dev.subtitle = is_def ? "Default Output" : "Audio Output";
            dev.is_active = is_def;

            self->pending_output_devices.push_back(std::move(dev));
        }
    }

    static void source_list_cb(pa_context* /*c*/, const pa_source_info* i, int eol, void* userdata) {
        auto* self = static_cast<Impl*>(userdata);
        if (eol > 0) {
            {
                std::lock_guard<std::mutex> lock(self->data_mutex);
                self->input_devices = std::move(self->pending_input_devices);
                self->pending_input_devices.clear();
            }
            self->notify_changed();
            return;
        }

        if (!i) return;
        // Skip monitor-of-sink loopback sources so only real microphones/inputs are shown
        if (i->monitor_of_sink != PA_INVALID_INDEX) return;

        std::string cur_def;
        {
            std::lock_guard<std::mutex> lock(self->data_mutex);
            cur_def = self->default_source_name;
        }

        bool is_def = (cur_def == (i->name ? i->name : ""));
        std::string src_desc = (i->description && std::strlen(i->description) > 0) ? i->description : (i->name ? i->name : "Audio Input");

        if (i->n_ports > 0) {
            for (uint32_t p = 0; p < i->n_ports; ++p) {
                pa_source_port_info* port = i->ports[p];
                if (!port || port->available == PA_PORT_AVAILABLE_NO) {
                    continue;
                }

                AudioSourceDevice dev;
                dev.source_name = i->name ? i->name : "";
                dev.port_name = port->name ? port->name : "";
                dev.description = (port->description && std::strlen(port->description) > 0) ? port->description : src_desc;
                dev.subtitle = (dev.description != src_desc) ? src_desc : (is_def ? "Default Input" : "Audio Input");
                dev.is_active = is_def && (i->active_port && port->name && std::strcmp(i->active_port->name, port->name) == 0);

                self->pending_input_devices.push_back(std::move(dev));
            }
        } else {
            AudioSourceDevice dev;
            dev.source_name = i->name ? i->name : "";
            dev.port_name = "";
            dev.description = src_desc;
            dev.subtitle = is_def ? "Default Input" : "Audio Input";
            dev.is_active = is_def;

            self->pending_input_devices.push_back(std::move(dev));
        }
    }

    static void sink_input_list_cb(pa_context* /*c*/, const pa_sink_input_info* i, int eol, void* userdata) {
        auto* self = static_cast<Impl*>(userdata);
        if (eol > 0) {
            {
                std::lock_guard<std::mutex> lock(self->data_mutex);
                self->app_streams = std::move(self->pending_app_streams);
                self->pending_app_streams.clear();
            }
            self->notify_changed();
            return;
        }

        if (!i || !i->has_volume) return;

        // Skip transient system event sounds
        if (i->proplist) {
            const char* role = pa_proplist_gets(i->proplist, PA_PROP_MEDIA_ROLE);
            if (role && std::strcmp(role, "event") == 0) return;
        }

        std::string app_name;
        std::string media_name;
        if (i->proplist) {
            if (const char* an = pa_proplist_gets(i->proplist, PA_PROP_APPLICATION_NAME)) {
                app_name = an;
            }
            if (const char* mn = pa_proplist_gets(i->proplist, PA_PROP_MEDIA_NAME)) {
                media_name = mn;
            }
        }
        if (app_name.empty()) {
            app_name = (i->name && std::strlen(i->name) > 0) ? i->name : "Audio Stream";
        }

        pa_cvolume cv = i->volume;
        int vol = static_cast<int>((pa_cvolume_avg(&cv) * 100ULL + PA_VOLUME_NORM / 2) / PA_VOLUME_NORM);

        AudioAppStream st;
        st.index = i->index;
        st.name = std::move(app_name);
        st.media_name = std::move(media_name);
        st.volume = std::clamp(vol, 0, 150);
        st.muted = (i->mute != 0);
        st.channels = (cv.channels > 0 && cv.channels <= PA_CHANNELS_MAX) ? cv.channels : 2;

        self->pending_app_streams.push_back(std::move(st));
    }
};

AudioService::AudioService()
    : impl_(std::make_unique<Impl>()) {
    impl_->parent = this;
}

AudioService::~AudioService() {
    shutdown();
}

bool AudioService::init() {
    if (impl_->mainloop) return true;

    impl_->mainloop = pa_threaded_mainloop_new();
    if (!impl_->mainloop) {
        std::cerr << "[-] [AudioService] Failed to create pa_threaded_mainloop\n";
        return false;
    }

    pa_mainloop_api* api = pa_threaded_mainloop_get_api(impl_->mainloop);
    impl_->ctx = pa_context_new(api, "ObsidianSettings");
    if (!impl_->ctx) {
        std::cerr << "[-] [AudioService] Failed to create pa_context\n";
        pa_threaded_mainloop_free(impl_->mainloop);
        impl_->mainloop = nullptr;
        return false;
    }

    pa_context_set_state_callback(impl_->ctx, Impl::context_state_cb, impl_.get());

    if (pa_context_connect(impl_->ctx, nullptr, PA_CONTEXT_NOFLAGS, nullptr) < 0) {
        std::cerr << "[-] [AudioService] Failed to connect pa_context\n";
        pa_context_unref(impl_->ctx);
        impl_->ctx = nullptr;
        pa_threaded_mainloop_free(impl_->mainloop);
        impl_->mainloop = nullptr;
        return false;
    }

    if (pa_threaded_mainloop_start(impl_->mainloop) < 0) {
        std::cerr << "[-] [AudioService] Failed to start pa_threaded_mainloop\n";
        pa_context_disconnect(impl_->ctx);
        pa_context_unref(impl_->ctx);
        impl_->ctx = nullptr;
        pa_threaded_mainloop_free(impl_->mainloop);
        impl_->mainloop = nullptr;
        return false;
    }

    return true;
}

void AudioService::shutdown() {
    if (!impl_->mainloop) return;

    impl_->monitor_enabled.store(false);
    pa_threaded_mainloop_lock(impl_->mainloop);
    impl_->stop_peak_stream_locked();
    pa_threaded_mainloop_unlock(impl_->mainloop);

    pa_threaded_mainloop_stop(impl_->mainloop);

    if (impl_->ctx) {
        pa_context_disconnect(impl_->ctx);
        pa_context_unref(impl_->ctx);
        impl_->ctx = nullptr;
    }

    pa_threaded_mainloop_free(impl_->mainloop);
    impl_->mainloop = nullptr;
    impl_->is_connected.store(false);
}

bool AudioService::is_connected() const {
    return impl_->is_connected.load();
}

// ── Output (Sink) Controls ──────────────────────────────────────────────────

int AudioService::volume() const {
    return impl_->volume.load();
}

void AudioService::set_volume(int percent) {
    if (!impl_->mainloop || !impl_->ctx || !impl_->is_connected.load()) return;

    int clamped_pct = std::clamp(percent, 0, 150);
    impl_->volume.store(clamped_pct);

    std::string sink_name;
    uint8_t channels = 2;
    pa_channel_map map{};
    bool has_map = false;
    float cur_bal = impl_->balance.load();
    {
        std::lock_guard<std::mutex> lock(impl_->data_mutex);
        sink_name = impl_->default_sink_name;
        channels = impl_->default_sink_channels;
        map = impl_->default_sink_map;
        has_map = impl_->has_sink_map;
    }

    if (sink_name.empty()) return;

    pa_cvolume cv;
    pa_volume_t target = static_cast<pa_volume_t>((static_cast<uint64_t>(clamped_pct) * PA_VOLUME_NORM) / 100ULL);
    pa_cvolume_set(&cv, channels, target);
    if (has_map && pa_channel_map_can_balance(&map) && std::abs(cur_bal) > 0.005f) {
        pa_cvolume_set_balance(&cv, &map, cur_bal);
    }

    pa_threaded_mainloop_lock(impl_->mainloop);
    if (auto* o = pa_context_set_sink_volume_by_name(impl_->ctx, sink_name.c_str(), &cv, nullptr, nullptr)) {
        pa_operation_unref(o);
    }
    pa_threaded_mainloop_unlock(impl_->mainloop);
}

bool AudioService::is_muted() const {
    return impl_->muted.load();
}

void AudioService::set_muted(bool muted) {
    if (!impl_->mainloop || !impl_->ctx || !impl_->is_connected.load()) return;

    impl_->muted.store(muted);

    std::string sink_name;
    {
        std::lock_guard<std::mutex> lock(impl_->data_mutex);
        sink_name = impl_->default_sink_name;
    }

    if (sink_name.empty()) return;

    pa_threaded_mainloop_lock(impl_->mainloop);
    if (auto* o = pa_context_set_sink_mute_by_name(impl_->ctx, sink_name.c_str(), muted ? 1 : 0, nullptr, nullptr)) {
        pa_operation_unref(o);
    }
    pa_threaded_mainloop_unlock(impl_->mainloop);
}

void AudioService::toggle_muted() {
    set_muted(!is_muted());
}

float AudioService::balance() const {
    return impl_->balance.load();
}

bool AudioService::supports_balance() const {
    return impl_->can_balance.load();
}

void AudioService::set_balance(float bal) {
    if (!impl_->mainloop || !impl_->ctx || !impl_->is_connected.load()) return;

    float clamped = std::clamp(bal, -1.0f, 1.0f);
    impl_->balance.store(clamped);

    std::string sink_name;
    uint8_t channels = 2;
    pa_channel_map map{};
    bool has_map = false;
    {
        std::lock_guard<std::mutex> lock(impl_->data_mutex);
        sink_name = impl_->default_sink_name;
        channels = impl_->default_sink_channels;
        map = impl_->default_sink_map;
        has_map = impl_->has_sink_map;
    }

    if (sink_name.empty() || !has_map || !pa_channel_map_can_balance(&map)) return;

    int cur_pct = impl_->volume.load();
    pa_cvolume cv;
    pa_volume_t target = static_cast<pa_volume_t>((static_cast<uint64_t>(cur_pct) * PA_VOLUME_NORM) / 100ULL);
    pa_cvolume_set(&cv, channels, target);
    pa_cvolume_set_balance(&cv, &map, clamped);

    pa_threaded_mainloop_lock(impl_->mainloop);
    if (auto* o = pa_context_set_sink_volume_by_name(impl_->ctx, sink_name.c_str(), &cv, nullptr, nullptr)) {
        pa_operation_unref(o);
    }
    pa_threaded_mainloop_unlock(impl_->mainloop);
}

std::string AudioService::active_device_name() const {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    return impl_->active_device_desc;
}

std::vector<AudioSinkDevice> AudioService::get_output_devices() const {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    return impl_->output_devices;
}

void AudioService::set_output_device(const std::string& sink_name, const std::string& port_name) {
    if (!impl_->mainloop || !impl_->ctx || !impl_->is_connected.load()) return;

    pa_threaded_mainloop_lock(impl_->mainloop);

    if (!sink_name.empty()) {
        if (auto* o1 = pa_context_set_default_sink(impl_->ctx, sink_name.c_str(), nullptr, nullptr)) {
            pa_operation_unref(o1);
        }
    }

    if (!sink_name.empty() && !port_name.empty()) {
        if (auto* o2 = pa_context_set_sink_port_by_name(impl_->ctx, sink_name.c_str(), port_name.c_str(), nullptr, nullptr)) {
            pa_operation_unref(o2);
        }
    }

    pa_threaded_mainloop_unlock(impl_->mainloop);
}

// ── Input (Microphone / Source) Controls ────────────────────────────────────

int AudioService::input_volume() const {
    return impl_->input_volume.load();
}

void AudioService::set_input_volume(int percent) {
    if (!impl_->mainloop || !impl_->ctx || !impl_->is_connected.load()) return;

    int clamped_pct = std::clamp(percent, 0, 150);
    impl_->input_volume.store(clamped_pct);

    std::string source_name;
    uint8_t channels = 1;
    {
        std::lock_guard<std::mutex> lock(impl_->data_mutex);
        source_name = impl_->default_source_name;
        channels = impl_->default_source_channels;
    }

    if (source_name.empty()) return;

    pa_cvolume cv;
    pa_volume_t target = static_cast<pa_volume_t>((static_cast<uint64_t>(clamped_pct) * PA_VOLUME_NORM) / 100ULL);
    pa_cvolume_set(&cv, channels, target);

    pa_threaded_mainloop_lock(impl_->mainloop);
    if (auto* o = pa_context_set_source_volume_by_name(impl_->ctx, source_name.c_str(), &cv, nullptr, nullptr)) {
        pa_operation_unref(o);
    }
    pa_threaded_mainloop_unlock(impl_->mainloop);
}

bool AudioService::is_input_muted() const {
    return impl_->input_muted.load();
}

void AudioService::set_input_muted(bool muted) {
    if (!impl_->mainloop || !impl_->ctx || !impl_->is_connected.load()) return;

    impl_->input_muted.store(muted);

    std::string source_name;
    {
        std::lock_guard<std::mutex> lock(impl_->data_mutex);
        source_name = impl_->default_source_name;
    }

    if (source_name.empty()) return;

    pa_threaded_mainloop_lock(impl_->mainloop);
    if (auto* o = pa_context_set_source_mute_by_name(impl_->ctx, source_name.c_str(), muted ? 1 : 0, nullptr, nullptr)) {
        pa_operation_unref(o);
    }
    pa_threaded_mainloop_unlock(impl_->mainloop);
}

void AudioService::toggle_input_muted() {
    set_input_muted(!is_input_muted());
}

std::string AudioService::active_input_device_name() const {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    return impl_->active_input_desc;
}

std::vector<AudioSourceDevice> AudioService::get_input_devices() const {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    return impl_->input_devices;
}

void AudioService::set_input_device(const std::string& source_name, const std::string& port_name) {
    if (!impl_->mainloop || !impl_->ctx || !impl_->is_connected.load()) return;

    pa_threaded_mainloop_lock(impl_->mainloop);

    if (!source_name.empty()) {
        if (auto* o1 = pa_context_set_default_source(impl_->ctx, source_name.c_str(), nullptr, nullptr)) {
            pa_operation_unref(o1);
        }
    }

    if (!source_name.empty() && !port_name.empty()) {
        if (auto* o2 = pa_context_set_source_port_by_name(impl_->ctx, source_name.c_str(), port_name.c_str(), nullptr, nullptr)) {
            pa_operation_unref(o2);
        }
    }

    pa_threaded_mainloop_unlock(impl_->mainloop);
}

void AudioService::set_input_monitor_enabled(bool enabled) {
    impl_->monitor_enabled.store(enabled);
    if (!impl_->mainloop || !impl_->ctx || !impl_->is_connected.load()) return;

    pa_threaded_mainloop_lock(impl_->mainloop);
    impl_->sync_peak_stream_locked();
    pa_threaded_mainloop_unlock(impl_->mainloop);
}

float AudioService::input_peak_level() const {
    return impl_->input_peak.load(std::memory_order_relaxed);
}

// ── Per-Application Playback Streams ────────────────────────────────────────

std::vector<AudioAppStream> AudioService::get_app_streams() const {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    return impl_->app_streams;
}

void AudioService::set_app_volume(uint32_t stream_index, uint8_t channels, int percent) {
    if (!impl_->mainloop || !impl_->ctx || !impl_->is_connected.load()) return;

    int clamped_pct = std::clamp(percent, 0, 150);
    uint8_t ch = (channels > 0 && channels <= PA_CHANNELS_MAX) ? channels : 2;

    pa_cvolume cv;
    pa_volume_t target = static_cast<pa_volume_t>((static_cast<uint64_t>(clamped_pct) * PA_VOLUME_NORM) / 100ULL);
    pa_cvolume_set(&cv, ch, target);

    pa_threaded_mainloop_lock(impl_->mainloop);
    if (auto* o = pa_context_set_sink_input_volume(impl_->ctx, stream_index, &cv, nullptr, nullptr)) {
        pa_operation_unref(o);
    }
    pa_threaded_mainloop_unlock(impl_->mainloop);
}

void AudioService::set_app_muted(uint32_t stream_index, bool muted) {
    if (!impl_->mainloop || !impl_->ctx || !impl_->is_connected.load()) return;

    pa_threaded_mainloop_lock(impl_->mainloop);
    if (auto* o = pa_context_set_sink_input_mute(impl_->ctx, stream_index, muted ? 1 : 0, nullptr, nullptr)) {
        pa_operation_unref(o);
    }
    pa_threaded_mainloop_unlock(impl_->mainloop);
}

void AudioService::set_on_changed(std::function<void()> cb) {
    std::lock_guard<std::mutex> lock(impl_->data_mutex);
    impl_->on_changed_cb = std::move(cb);
}

} // namespace settings::services
