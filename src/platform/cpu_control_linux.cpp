#include "platform/cpu_control.hpp"

#include <pthread.h>
#include <sched.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

namespace platform {

std::vector<CorePair> find_smt_sibling_pairs() {
    namespace fs = std::filesystem;
    std::set<std::pair<uint32_t, uint32_t>> unique_pairs;

    const fs::path cpu_root("/sys/devices/system/cpu");//"registry" equivalent. Why does windows still have the registry?
    if (!fs::exists(cpu_root)) {
        return {};
    }

    for (const auto& entry : fs::directory_iterator(cpu_root)) {
        const auto siblings_path = entry.path() / "topology" / "thread_siblings_list";
        if (!fs::exists(siblings_path)) {
            continue;
        }
        std::ifstream file(siblings_path);
        std::string line;
        if (!std::getline(file, line)) {
            continue;
        }

        std::vector<uint32_t> cpus;
        std::replace(line.begin(), line.end(), ',', ' ');
        std::replace(line.begin(), line.end(), '-', ' ');
        std::istringstream iss(line);
        uint32_t id {0};
        while (iss >> id) {
            cpus.push_back(id);
        }

        if (cpus.size() == 2) {
            const uint32_t a = std::min(cpus[0], cpus[1]);
            const uint32_t b = std::max(cpus[0], cpus[1]);
            unique_pairs.insert({a, b});
        }
    }

    std::vector<CorePair> result;
    for (const auto& [a, b] : unique_pairs) {//I love structured bindings
        result.push_back({a, b});
    }
    return result;
}

bool pin_current_thread(uint32_t logical_cpu) {
    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
    CPU_SET(logical_cpu, &cpuset);
    return pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &cpuset) == 0;
}

bool elevate_current_thread_priority() {
    sched_param param{.sched_priority=50};
    return pthread_setschedparam(pthread_self(), SCHED_FIFO, &param) == 0;
}

std::string get_microcode_version() {
    std::ifstream cpuinfo("/proc/cpuinfo");
    std::string line;
    while (std::getline(cpuinfo, line)) {
        if (line.rfind("microcode", 0) == 0) {
            const auto pos = line.find(':');
            if (pos != std::string::npos) {
                std::string val = line.substr(pos + 1);
                const auto first {val.find_first_not_of(" \t")};
                return (first == std::string::npos) ? "unknown" : val.substr(first);
            }
        }
    }
    return "unknown";
}

} //end nsplatform