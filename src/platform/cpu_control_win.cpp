#include "platform/cpu_control.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstring>
#include <iomanip>
#include <sstream>

namespace platform {

std::vector<CorePair> find_smt_sibling_pairs() {
    std::vector<CorePair> pairs;
    DWORD buffer_size {0};

    GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &buffer_size);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || buffer_size == 0) {
        return pairs;
    }

    std::vector<uint8_t> buffer(buffer_size);
    if (!GetLogicalProcessorInformationEx(RelationProcessorCore, reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data()), &buffer_size)) {
        return pairs;
    }

    size_t offset {0};
    while (offset < buffer_size) {
        const auto* info = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.data() + offset);
        if (info->Relationship == RelationProcessorCore && info->Processor.GroupCount == 1) {
            const KAFFINITY mask = info->Processor.GroupMask[0].Mask;
            std::vector<uint32_t> cpus;
            for (uint32_t bit{0U}; bit < 64U; bit++) {
                if ((mask & (static_cast<KAFFINITY>(1) << bit)) != 0) {
                    cpus.push_back(bit);
                }
            }
            if (cpus.size() == 2) {
                pairs.push_back({cpus[0], cpus[1]});
            }
        }
        offset += info->Size;
    }
    return pairs;
}

bool pin_current_thread(uint32_t logical_cpu) {
    if (logical_cpu >= 64U) { return false;}//Wont work on more than 64 logical CPUs
    const DWORD_PTR mask = static_cast<DWORD_PTR>(1) << logical_cpu;
    return SetThreadAffinityMask(GetCurrentThread(), mask) != 0;
}

bool elevate_current_thread_priority() {
    const BOOL proc_ok {SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS)};
    const BOOL thread_ok {SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST)};
    return proc_ok != 0 && thread_ok != 0;
}

std::string get_microcode_version() {
    HKEY key {nullptr};
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", 0, 
        KEY_READ, &key) != ERROR_SUCCESS) {
        return "unknown";
    }

    uint8_t data[8] = {};
    DWORD data_size = sizeof(data);
    DWORD type{0};
    const LONG status = RegQueryValueExA(key, "Update Revision", nullptr, 
        &type, data, &data_size);
    RegCloseKey(key);

    if (status != ERROR_SUCCESS || data_size < 8) {
        return "unknown";
    }

    uint32_t rev {0U};
    std::memcpy(&rev, data + 4, sizeof(rev));
    std::ostringstream oss;
    oss << "0x" << std::hex << rev;
    return oss.str();
}

} //end ns platform