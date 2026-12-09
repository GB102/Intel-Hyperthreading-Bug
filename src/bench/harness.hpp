#pragma once

//The harness involved a lot of AI assistance to make it work

#include "bench/stressors.hpp"
#include "platform/cpu_control.hpp"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

namespace bench {

struct LatencyStats {
    uint64_t min_cycles = 0;
    uint64_t p50_cycles = 0;
    uint64_t p99_cycles = 0;
    uint64_t p999_cycles = 0;
    uint64_t p9999_cycles = 0;
    uint64_t max_cycles = 0;
    size_t spikes_over_5x = 0;
    size_t spikes_over_20x = 0;
};

inline uint64_t rdtscp_fenced() {
    unsigned int aux = 0;
    _mm_lfence();//Lets everything else finish before running, basically a barrier like the ones in qiskit

    const uint64_t tsc {__rdtscp(&aux)};

    _mm_lfence();
    return tsc;
}

inline uint64_t run_victim_probe(uint64_t seed) {
    uint64_t v {seed};
    for (int cnt_ {0U}; cnt_ < 64U; cnt_++) {//Since variable is never used, i just put a _ after it
        v = (v * 6364136223846793005ULL) + 1442695040888963407ULL;
    }
    return v;
}

inline LatencyStats run_pair_test(uint32_t victim_cpu, uint32_t peer_cpu, const Stressor& stressor,
                                            size_t num_samples, uint64_t baseline_p50_ref = 0) {
    std::atomic<bool> peer_ready{false};
    std::atomic<bool> running{true};

    std::thread peer_thread([&]() {
        platform::pin_current_thread(peer_cpu);
        platform::elevate_current_thread_priority();
        peer_ready.store(true, std::memory_order_release);
        stressor.fn(running);
    });

    while (!peer_ready.load(std::memory_order_acquire)) {
        _mm_pause();
    }

    platform::pin_current_thread(victim_cpu);
    platform::elevate_current_thread_priority();

    std::vector<uint64_t> samples;
    samples.reserve(num_samples);

    uint64_t acc {1U};
    for (int cnt_ {0}; cnt_ < 2000; cnt_++) {
        acc = run_victim_probe(acc);
    }

    for (int cnt_ {0}; cnt_ < num_samples; cnt_++) {
        const uint64_t t0 {rdtscp_fenced()};
        acc = run_victim_probe(acc);

        const uint64_t t1 = rdtscp_fenced();
        samples.push_back(t1 - t0);
    }
    do_not_optimize(acc);

    running.store(false, std::memory_order_release);
    peer_thread.join();

    std::sort(samples.begin(), samples.end());

    auto pct = [&](double p) -> uint64_t {
        const size_t idx = static_cast<size_t>(p * static_cast<double>(samples.size() - 1));
        return samples[idx];
    };

    LatencyStats stats;

    stats.min_cycles = samples.front();
    stats.p50_cycles = pct(0.50);
    stats.p99_cycles = pct(0.99);
    stats.p999_cycles = pct(0.999);
    stats.p9999_cycles = pct(0.9999);
    stats.max_cycles = samples.back();

    const uint64_t ref {(baseline_p50_ref > 0) ? baseline_p50_ref : stats.p50_cycles};
    for (uint64_t s : samples) {
        if (s > ref * 5) {
            ++stats.spikes_over_5x;
        }

        if (s > ref * 20) {
            ++stats.spikes_over_20x;
        }
    }

    return stats;
}

} // end nsbench