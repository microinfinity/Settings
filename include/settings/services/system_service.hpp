#pragma once
/// @file system_service.hpp
/// @brief Sovereign System Information & Hardware Telemetry Service for Obsidian Settings.
/// Reads real distribution, desktop environment, kernel, architecture, DMI model, RAM, disk, and GPUs.

#include <string>
#include <vector>
#include <memory>
#include <mutex>

namespace settings::services {

struct SystemDetails {
    // System Information
    std::string distribution{"VAX-OS 0.1.0"};
    std::string desktop_environment{"aether"};
    std::string kernel_version;
    std::string os_type;
    std::string computer_model;
    std::string shell{"bash"};

    // Hardware Information
    std::string total_ram;
    std::string total_disk_space;
    std::vector<std::string> graphics_adapters;
};

class SystemService {
public:
    static SystemService& instance() {
        static SystemService s_instance;
        return s_instance;
    }

    SystemService(const SystemService&) = delete;
    SystemService& operator=(const SystemService&) = delete;

    /// Refresh all system and hardware telemetry from disk, kernel, and hardware buses
    void refresh();

    /// Retrieve the current cached system details snapshot
    [[nodiscard]] SystemDetails get_details() const;

private:
    SystemService();
    ~SystemService() = default;

    mutable std::mutex mutex_;
    SystemDetails details_;

    void query_distribution(SystemDetails& out);
    void query_desktop_environment(SystemDetails& out);
    void query_kernel_and_arch(SystemDetails& out);
    void query_computer_model(SystemDetails& out);
    void query_shell(SystemDetails& out);
    void query_memory(SystemDetails& out);
    void query_disk(SystemDetails& out);
    void query_graphics(SystemDetails& out);
};

} // namespace settings::services

