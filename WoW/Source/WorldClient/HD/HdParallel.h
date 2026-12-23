// Claude PARQ1 (16 nov 2026): a small pool of persistent worker threads for the main thread's pure work (tests that only
// read). HD::Parallel::For(count, fn, ctx, workers) runs fn(ctx, i) for every i in [0, count) on the calling thread and the
// workers, and returns when all are done. fn must only read shared state and write its own item's output.
#pragma once
#include <cstdint>

namespace HD::Parallel {
using Fn = void (*)(void* ctx, uint32_t item);
// workers = extra threads wanted (0 = everything on the calling thread). Threads are started on first use and kept;
// each job wakes up to the requested number of workers. Idle threads stay available for later jobs.
void For(uint32_t count, Fn fn, void* ctx, uint32_t workers);
}
