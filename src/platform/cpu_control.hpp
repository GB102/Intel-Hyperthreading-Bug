#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace platform {

struct CorePair {
    uint32_t cpu_a;
    uint32_t cpu_b;
};

std::vector<CorePair> find_smt_sibling_pairs();
bool pin_current_thread(uint32_t logical_cpu);
bool elevate_current_thread_priority();
std::string get_microcode_version();

}//end ns platform