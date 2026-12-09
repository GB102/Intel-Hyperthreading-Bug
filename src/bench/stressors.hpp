#pragma once

#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#if defined(_MSC_VER)
#include <intrin.h>
#else
#include <cpuid.h>
#include <immintrin.h>
#include <x86intrin.h>
#endif

namespace bench {

using StressorFn = void (*)(const std::atomic<bool>& running);

struct Stressor {
    std::string name;
    StressorFn fn;
};

// Prevent compiler from optimizing away stressor results
inline void do_not_optimize(uint64_t val) {
    volatile uint64_t sink {val};
    (void)sink;
}

inline void do_cpuid() {
#if defined(_MSC_VER)
    int regs[4] = {};
    __cpuid(regs, 0);
    do_not_optimize(static_cast<uint64_t>(regs[0]));
#else
    unsigned int eax = 0, ebx = 0, ecx = 0, edx = 0;
    __get_cpuid(0, &eax, &ebx, &ecx, &edx);
    do_not_optimize(eax);
#endif
}

inline void stressor_idle(const std::atomic<bool>& running) {
    while (running.load(std::memory_order_relaxed)) {
        _mm_pause();//pause is a better version of nop that does not use as much power
    }
}

inline void stressor_int_div(const std::atomic<bool>& running) {
    uint64_t dividend {0x123456789ABCDEF1ULL};
    uint64_t divisor {0x100003ULL};
    while (running.load(std::memory_order_relaxed)) {
        for (unsigned int cnt_ {0U}; cnt_ < 64U; cnt_++) {
            dividend = (dividend / divisor) + 0x9E3779B97F4A7C15ULL;
            divisor = (divisor ^ (dividend & 0xFFFFULL)) | 1ULL;
        }
    }
    do_not_optimize(dividend);
}

inline void stressor_int_div128(const std::atomic<bool>& running) {
    uint64_t high {0x123456789ABCDEF1ULL};//Keep bit 63 clear so high < divisor (avoids #DE overflow)
    uint64_t low {0xFEDCBA9876543211ULL};
    uint64_t divisor {0x8000000000100003ULL};
    while (running.load(std::memory_order_relaxed)) {
        for (unsigned int cnt_ {0U}; cnt_ < 64U; cnt_++) {
            uint64_t rem {0ULL};
#if defined(_MSC_VER)
            low = _udiv128(high, low, divisor, &rem) + 0x9E3779B97F4A7C15ULL;
#else
            uint64_t quot {0ULL};
            __asm__ volatile("divq %4"
                             : "=a"(quot), "=d"(rem)
                             : "a"(low), "d"(high), "r"(divisor));
            low = quot + 0x9E3779B97F4A7C15ULL;
#endif
            high = rem & 0x7FFFFFFFFFFFFFFFULL;
            divisor = (divisor ^ (low & 0xFFFFULL)) | (1ULL << 63);
        }
    }
    do_not_optimize(low ^ high);
}

inline void stressor_fp_div_sqrt(const std::atomic<bool>& running) {
    __m256d va = _mm256_set_pd(123456.789, 234567.891, 345678.912, 456789.123);
    __m256d vb = _mm256_set_pd(1.0000013, 1.0000017, 1.0000023, 1.0000029);
    const __m256d vone = _mm256_set1_pd(1.0);
    const __m256d vscale = _mm256_set1_pd(1e-7);

    while (running.load(std::memory_order_relaxed)) {
        for (unsigned int cnt_ {0U}; cnt_ < 64U; cnt_++) {
            va = _mm256_add_pd(_mm256_sqrt_pd(_mm256_div_pd(va, vb)), vone);//Swapped to AVX2 intrinsics to avoid libm/errno overhead
            vb = _mm256_add_pd(vone, _mm256_mul_pd(va, vscale));
        }
    }
    do_not_optimize(std::bit_cast<uint64_t>(_mm256_cvtsd_f64(va)));
}

inline void stressor_cpuid_serial(const std::atomic<bool>& running) {
    while (running.load(std::memory_order_relaxed)) {
        do_cpuid();
    }
}

inline void stressor_dram_chase(const std::atomic<bool>& running) {
    constexpr size_t kSize {32 * 1024 * 1024 / sizeof(uint32_t)}; // 32 MB buffer, bigger than L3 (usually)
    std::vector<uint32_t> ring(kSize);
    constexpr uint32_t kStride = 104729; // large prime to help defeat prefetchers
    for (uint32_t i {0}; i < kSize; i++) {
        ring[i] = (i + kStride) % kSize;
    }

    uint32_t idx = 0;
    while (running.load(std::memory_order_relaxed)) {
        for (unsigned int cntr_ {0U}; cntr_ < 256U; cntr_++) {
            idx = ring[idx];
        }
    }
    do_not_optimize(idx);
}

inline void stressor_atomic_lock(const std::atomic<bool>& running) {
    alignas(64) std::atomic<uint64_t> counter{0};//Avoid false sharing, cache lines are 64 bytes on intel
    while (running.load(std::memory_order_relaxed)) {
        for (unsigned int cntr_ {0U}; cntr_ < 64U; cntr_++) {
            counter.fetch_add(1, std::memory_order_seq_cst);//seq_cst is the most strict atomic ordering
            //SMT/Hyperthreading shares the same L1 Cache(source: )
        }
    }
    do_not_optimize(counter.load(std::memory_order_relaxed));
}

inline void stressor_clflush(const std::atomic<bool>& running) {
    constexpr size_t kLines {64};
    alignas(64) uint64_t buf[kLines * 8] {};//64 cache lines (4 KB)
    for (size_t b_ind {0}; b_ind < kLines * 8; b_ind++) {
        buf[b_ind] = b_ind + 1ULL;
    }

    uint64_t acc {0ULL};
    while (running.load(std::memory_order_relaxed)) {
        for (unsigned int b_ind {0U}; b_ind < kLines; b_ind++) {
            uint64_t* line_ptr {&buf[b_ind * 8]};
            _mm_clflush(line_ptr);//Evict cache line from all cache levels
            _mm_mfence();
            acc += *line_ptr;//Force dependent LFB/DRAM miss refill
            *line_ptr = acc;
        }
    }
    do_not_optimize(acc);
}

inline void stressor_rep_movsb(const std::atomic<bool>& running) {
    constexpr size_t kChunkBytes {32 * 1024};//32 KB chunk hits ERMS()/FSRM(<=128 Bytes) microcode path without long uninterruptible stalls
    std::vector<uint8_t> src(kChunkBytes, 0xA5);
    std::vector<uint8_t> dst(kChunkBytes, 0x00);
//However, Rep movsb can still be preempted by the OS mid-instruction(Source: https://dosbench.org/guide/rep)
    while (running.load(std::memory_order_relaxed)) {
        for (unsigned int cntr_ {0U}; cntr_ < 16U; cntr_++) {
#if defined(_MSC_VER)
            __movsb(dst.data(), src.data(), kChunkBytes);
#else//Or could use __builtin_ia32
            void* d = dst.data();
            const void* s = src.data();
            size_t n = kChunkBytes;
            __asm__ volatile("rep movsb"
                             : "+D"(d), "+S"(s), "+c"(n)
                             :
                             : "memory");
#endif
            src[0] ^= dst[kChunkBytes - 1];
        }
    }
    do_not_optimize(dst[0]);
}

inline std::vector<Stressor> get_default_stressors() {
    return {
        {"idle_baseline",  stressor_idle},
        {"int_div_chain",  stressor_int_div},
        {"int_div128",     stressor_int_div128},
        {"fp_div_sqrt",    stressor_fp_div_sqrt},
        {"cpuid_serial",   stressor_cpuid_serial},
        {"dram_chase",     stressor_dram_chase},
        {"atomic_lock",    stressor_atomic_lock},
        {"clflush_reload", stressor_clflush},
        {"rep_movsb",      stressor_rep_movsb},
    };
}

} // end ns bench