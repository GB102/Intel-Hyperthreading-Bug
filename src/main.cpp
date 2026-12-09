#include "bench/harness.hpp"
#include "bench/stressors.hpp"
#include "platform/cpu_control.hpp"

#include <iomanip>
#include <iostream>

static void print_header() {
    std::cout << std::left
              << std::setw(16) << "Stressor"
              << std::setw(12) << "Mode"
              << std::right
              << std::setw(8) << "min"
              << std::setw(8) << "p50"
              << std::setw(8) << "p99"
              << std::setw(10) << "p99.9"
              << std::setw(10) << "p99.99"
              << std::setw(12) << "max"
              << std::setw(10) << ">5x"
              << std::setw(10) << ">20x"
              << "\n"
              << std::string(104, '-') << "\n";
}

static void print_row(const std::string& name,
                      const std::string& mode,
                      const bench::LatencyStats& s) {
    std::cout << std::left
              << std::setw(16) << name
              << std::setw(12) << mode
              << std::right
              << std::setw(8) << s.min_cycles
              << std::setw(8) << s.p50_cycles
              << std::setw(8) << s.p99_cycles
              << std::setw(10) << s.p999_cycles
              << std::setw(10) << s.p9999_cycles
              << std::setw(12) << s.max_cycles
              << std::setw(10) << s.spikes_over_5x
              << std::setw(10) << s.spikes_over_20x
              << "\n";
}

int main() {
    constexpr size_t kSamples {150000U};

    std::cout << "Intel HT Abnormal Thread Delay POC / Benchmark\n";
    std::cout << "Microcode revision: " << platform::get_microcode_version() << "\n";

    const auto pairs = platform::find_smt_sibling_pairs();

    std::cout << "Detected P-core SMT pairs: " << pairs.size() << "\n";

    if (pairs.empty()) {
        std::cout << "No SMT sibling pairs detected (Hyper-Threading may be disabled).\n";
        return 0;
    }

    const uint32_t victim_cpu = pairs[0].cpu_a;
    const uint32_t smt_peer_cpu = pairs[0].cpu_b;
    const bool has_control_core = (pairs.size() >= 2);
    const uint32_t diff_peer_cpu = has_control_core ? pairs[1].cpu_a : smt_peer_cpu;

    std::cout << "Victim CPU: " << victim_cpu << " | Same-Core Sibling: " << smt_peer_cpu;
    if (has_control_core) {
        std::cout << " | Cross-Core Control: " << diff_peer_cpu;
    }
    std::cout << "\nSamples per run: " << kSamples << "\n\n";

    const auto stressors = bench::get_default_stressors();

    // Establish clean baseline p50 first
    const auto base_stats = bench::run_pair_test(victim_cpu, diff_peer_cpu, 
        stressors[0], kSamples);
    const uint64_t ref_p50 = base_stats.p50_cycles;

    print_header();

    for (const auto& stressor : stressors) {
        if (has_control_core) {
            const auto ctrl = bench::run_pair_test(victim_cpu, diff_peer_cpu, 
                stressor, kSamples, ref_p50);
            print_row(stressor.name, "Diff-Core", ctrl);
        }

        const auto smt = bench::run_pair_test(victim_cpu, smt_peer_cpu, 
            stressor, kSamples, ref_p50);
        print_row(stressor.name, "Same-Core", smt);
        std::cout << "\n";
    }

    return 0;
}