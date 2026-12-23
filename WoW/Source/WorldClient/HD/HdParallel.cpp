// Claude PARQ1: see HdParallel.h.
#include "WoW/Source/WorldClient/HD/HdParallel.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <immintrin.h>
#include <mutex>
#include <thread>
#include <vector>

namespace HD::Parallel {
namespace {
    constexpr uint32_t kMaxWorkers = 15;

    struct Job {
        Fn fn = nullptr;
        void* ctx = nullptr;
        uint32_t count = 0;
        std::atomic<uint32_t> next{0};
        std::atomic<uint32_t> busy{0};        // workers of this job not finished yet
    };

    struct WorkerState {
        std::condition_variable wake;
        std::atomic<uint64_t> sequence{0};
    };

    Job s_job;
    // Never destroyed: the detached workers may still wait on them while the process exits.
    std::mutex& s_mutex = *new std::mutex;
    auto& s_workers = *new std::array<WorkerState, kMaxWorkers>;
    std::vector<std::thread> s_threads;

    void RunItems() {
        for (;;) {
            const uint32_t i = s_job.next.fetch_add(1, std::memory_order_relaxed);
            if (i >= s_job.count) return;
            s_job.fn(s_job.ctx, i);
        }
    }

    void Worker(WorkerState* state) {
        // Each worker's sequence starts at zero, including when its first job is published before it starts.
        uint64_t seen = 0;
        for (;;) {
            uint64_t seq = state->sequence.load(std::memory_order_acquire);
            for (int spin = 0; seq == seen && spin < 256; ++spin) {
                _mm_pause();
                seq = state->sequence.load(std::memory_order_acquire);
            }
            if (seq == seen) {
                std::unique_lock<std::mutex> lock(s_mutex);
                state->wake.wait(lock, [&] { return state->sequence.load(std::memory_order_acquire) != seen; });
                seq = state->sequence.load(std::memory_order_acquire);
            }
            seen = seq;
            RunItems();
            s_job.busy.fetch_sub(1, std::memory_order_acq_rel);
        }
    }
}

void For(uint32_t count, Fn fn, void* ctx, uint32_t workers) {
    if (!count) return;
    if (workers > kMaxWorkers) workers = kMaxWorkers;
    if (workers + 1 > count) workers = count - 1;
    if (!workers) {
        for (uint32_t i = 0; i < count; ++i) fn(ctx, i);
        return;
    }
    while (s_threads.size() < workers) {
        s_threads.emplace_back(Worker, &s_workers[s_threads.size()]);
        s_threads.back().detach();
    }
    s_job.fn = fn;
    s_job.ctx = ctx;
    s_job.count = count;
    s_job.next.store(0, std::memory_order_relaxed);
    s_job.busy.store(workers, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        for (uint32_t i = 0; i < workers; ++i) {
            s_workers[i].sequence.fetch_add(1, std::memory_order_release);
        }
    }
    for (uint32_t i = 0; i < workers; ++i) {
        s_workers[i].wake.notify_one();
    }
    RunItems();
    while (s_job.busy.load(std::memory_order_acquire)) _mm_pause();
}
}
