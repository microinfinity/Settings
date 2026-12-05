#include "settings/services/system_service.hpp"
#include <iostream>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <sys/utsname.h>
#include <sys/sysinfo.h>
#include <sys/statvfs.h>
#include <unistd.h>

namespace settings::services {

namespace {

std::string trim(const std::string& str) {
    auto start = str.find_first_not_of(" \t\r\n\"'");
    if (start == std::string::npos) return "";
    auto end = str.find_last_not_of(" \t\r\n\"'");
    return str.substr(start, end - start + 1);
}

} // namespace

SystemService::SystemService() {
    refresh();
}

void SystemService::refresh() {
    SystemDetails next;
    query_distribution(next);
    query_desktop_environment(next);
    query_kernel_and_arch(next);
    query_computer_model(next);
    query_shell(next);
    query_memory(next);
    query_disk(next);
    query_graphics(next);

    std::lock_guard<std::mutex> lock(mutex_);
    details_ = std::move(next);

    std::cout << "[+] [SystemService] Telemetry loaded: Distro=" << details_.distribution
              << " | Model=" << details_.computer_model
              << " | Kernel=" << details_.kernel_version
              << " | RAM=" << details_.total_ram
              << " | Disk=" << details_.total_disk_space
              << " | GPUs=" << details_.graphics_adapters.size() << "\n";
}

SystemDetails SystemService::get_details() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return details_;
}

void SystemService::query_distribution(SystemDetails& out) {
    std::ifstream file("/etc/os-release");
    if (!file.is_open()) {
        file.open("/usr/lib/os-release");
    }

    std::string line;
    std::string name;
    std::string ver;
    std::string pretty;

    if (file.is_open()) {
        while (std::getline(file, line)) {
            if (line.rfind("PRETTY_NAME=", 0) == 0) {
                pretty = trim(line.substr(12));
            } else if (line.rfind("NAME=", 0) == 0) {
                name = trim(line.substr(5));
            } else if (line.rfind("VERSION_ID=", 0) == 0) {
                ver = trim(line.substr(11));
            }
        }
    }

    if (!pretty.empty()) {
        out.distribution = pretty;
    } else if (!name.empty()) {
        out.distribution = !ver.empty() ? (name + " " + ver) : name;
    } else {
        out.distribution = "VAXP-OS 0.1.0";
    }
}

void SystemService::query_desktop_environment(SystemDetails& out) {
    const char* de = getenv("XDG_CURRENT_DESKTOP");
    if (!de || de[0] == '\0') {
        de = getenv("DESKTOP_SESSION");
    }
    if (!de || de[0] == '\0') {
        de = getenv("XDG_SESSION_DESKTOP");
    }

    if (de && de[0] != '\0') {
        out.desktop_environment = de;
    } else {
        out.desktop_environment = "aether";
    }
}

void SystemService::query_kernel_and_arch(SystemDetails& out) {
    struct utsname un;
    if (uname(&un) == 0) {
        out.kernel_version = un.release;
        out.os_type = un.machine;
    } else {
        out.kernel_version = "7.0.0-28-generic";
        out.os_type = "x86_64";
    }
}

void SystemService::query_computer_model(SystemDetails& out) {
    std::string vendor;
    std::string product;

    // Try sysfs DMI paths
    std::ifstream v_file("/sys/class/dmi/id/sys_vendor");
    if (v_file.is_open()) {
        std::getline(v_file, vendor);
        vendor = trim(vendor);
    }

    std::ifstream p_file("/sys/class/dmi/id/product_name");
    if (p_file.is_open()) {
        std::getline(p_file, product);
        product = trim(product);
    }

    if (!vendor.empty() && !product.empty()) {
        out.computer_model = vendor + " " + product;
    } else if (!product.empty()) {
        out.computer_model = product;
    } else if (!vendor.empty()) {
        out.computer_model = vendor;
    } else {
        out.computer_model = "Generic x86_64 PC";
    }
}

void SystemService::query_shell(SystemDetails& out) {
    const char* sh = getenv("SHELL");
    if (sh && sh[0] != '\0') {
        std::string s(sh);
        auto pos = s.find_last_of('/');
        if (pos != std::string::npos && pos + 1 < s.length()) {
            out.shell = s.substr(pos + 1);
        } else {
            out.shell = s;
        }
    } else {
        out.shell = "bash";
    }
}

void SystemService::query_memory(SystemDetails& out) {
    std::ifstream file("/proc/meminfo");
    std::string line;
    double gb = 0.0;

    if (file.is_open()) {
        while (std::getline(file, line)) {
            if (line.rfind("MemTotal:", 0) == 0) {
                std::istringstream iss(line.substr(9));
                long long kb = 0;
                if (iss >> kb) {
                    gb = static_cast<double>(kb) / (1024.0 * 1024.0);
                }
                break;
            }
        }
    }

    if (gb <= 0.0) {
        struct sysinfo si;
        if (sysinfo(&si) == 0) {
            gb = static_cast<double>(si.totalram) * si.mem_unit / (1024.0 * 1024.0 * 1024.0);
        }
    }

    if (gb > 0.0) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.2f GB", gb);
        out.total_ram = buf;
    } else {
        out.total_ram = "16.00 GB";
    }
}

void SystemService::query_disk(SystemDetails& out) {
    struct statvfs sv;
    if (statvfs("/", &sv) == 0 && sv.f_frsize > 0 && sv.f_blocks > 0) {
        uint64_t total_bytes = static_cast<uint64_t>(sv.f_blocks) * sv.f_frsize;
        double gb = static_cast<double>(total_bytes) / (1024.0 * 1024.0 * 1024.0);
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.2f GB", gb);
        out.total_disk_space = buf;
    } else {
        out.total_disk_space = "64.00 GB";
    }
}

void SystemService::query_graphics(SystemDetails& out) {
    out.graphics_adapters.clear();

    FILE* pipe = popen("lspci 2>/dev/null", "r");
    if (pipe) {
        char buffer[512];
        while (fgets(buffer, sizeof(buffer), pipe) != nullptr) {
            std::string line(buffer);
            std::string lower = line;
            std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);

            if (lower.find("vga") != std::string::npos ||
                lower.find("3d") != std::string::npos ||
                lower.find("display") != std::string::npos) {
                
                auto colon_pos = line.rfind(':');
                if (colon_pos != std::string::npos && colon_pos + 1 < line.length()) {
                    std::string gpu = trim(line.substr(colon_pos + 1));

                    // Strip trailing revision if present e.g. " (rev 02)"
                    auto rev_pos = gpu.rfind(" (rev ");
                    if (rev_pos != std::string::npos) {
                        gpu = trim(gpu.substr(0, rev_pos));
                    }

                    if (!gpu.empty()) {
                        out.graphics_adapters.push_back(gpu);
                    }
                }
            }
        }
        pclose(pipe);
    }

    if (out.graphics_adapters.empty()) {
        out.graphics_adapters.push_back("Generic Graphics Controller");
    }
}

} // namespace settings::services

