// Benchmark: throughput and round-trip latency, locked_queue vs spsc_queue.
// Run: ./bench.tsk [cpu_a] [cpu_b]   (defaults: 1 2)
// Build without sanitizers, with optimizations (see the bench.tsk target).
#include "locked_queue.h"
#include "spsc_queue.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <print>
#include <string_view>
#include <thread>

namespace {

// TODO(you): pin the calling thread to `cpu` and return true on success.
// Until this is implemented, threads run unpinned and results are noisier.
bool pin_this_thread(int cpu) {
    (void)cpu;
    return false;
}

using clock_type = std::chrono::steady_clock;
constexpr std::size_t capacity = 1 << 16;
constexpr int runs = 5;

void verify(bool cond, const char* what) {
    if (!cond) {
        std::println(stderr, "benchmark sanity check failed: {}", what);
        std::exit(EXIT_FAILURE);
    }
}

// Producer on cpu_a pushes 0..iters-1, consumer on cpu_b pops them.
// Returns millions of items per second.
template <typename Queue>
double throughput(long iters, int cpu_a, int cpu_b) {
    auto q = std::make_unique<Queue>();

    std::jthread consumer([&] {
        pin_this_thread(cpu_b);
        long value = -1;
        for (long i = 0; i < iters; ++i) {
            while (!q->pop(value)) {
            }
            verify(value == i, "throughput: items out of order");
        }
    });

    pin_this_thread(cpu_a);
    const auto start = clock_type::now();
    for (long i = 0; i < iters; ++i) {
        while (!q->push(i)) {
        }
    }
    consumer.join();
    const auto stop = clock_type::now();

    const double secs = std::chrono::duration<double>(stop - start).count();
    return iters / secs / 1e6;
}

// Ping-pong over two queues: cpu_a sends, cpu_b echoes back.
// Returns nanoseconds per round trip (one push + pop in each direction).
template <typename Queue>
double round_trip(long iters, int cpu_a, int cpu_b) {
    auto ping = std::make_unique<Queue>();
    auto pong = std::make_unique<Queue>();

    std::jthread echo([&] {
        pin_this_thread(cpu_b);
        long value = -1;
        for (long i = 0; i < iters; ++i) {
            while (!ping->pop(value)) {
            }
            while (!pong->push(value)) {
            }
        }
    });

    pin_this_thread(cpu_a);
    long value = -1;
    const auto start = clock_type::now();
    for (long i = 0; i < iters; ++i) {
        while (!ping->push(i)) {
        }
        while (!pong->pop(value)) {
        }
    }
    const auto stop = clock_type::now();
    echo.join();
    verify(value == iters - 1, "round trip: last echo mismatch");

    const double ns = std::chrono::duration<double, std::nano>(stop - start).count();
    return ns / iters;
}

double median(std::array<double, runs> v) {
    std::ranges::sort(v);
    return v[runs / 2];
}

template <template <typename, std::size_t> class Queue>
void bench(std::string_view name, int cpu_a, int cpu_b) {
    using Q = Queue<long, capacity>;
    constexpr long tp_iters = 10'000'000;
    constexpr long rt_iters = 200'000;

    std::array<double, runs> tp{}, rt{};
    for (int r = 0; r < runs; ++r) {
        tp[r] = throughput<Q>(tp_iters, cpu_a, cpu_b);
        rt[r] = round_trip<Q>(rt_iters, cpu_a, cpu_b);
    }
    std::println("{:<14} {:>16.1f} {:>16.0f}", name, median(tp), median(rt));
}

}  // namespace

int main(int argc, char** argv) {
    const int cpu_a = argc > 1 ? std::atoi(argv[1]) : 1;
    const int cpu_b = argc > 2 ? std::atoi(argv[2]) : 2;

    const bool pinned = pin_this_thread(cpu_a);
    std::println("cpus {} -> {}, pinned: {}, median of {} runs\n",
                 cpu_a, cpu_b, pinned ? "yes" : "NO (pin_this_thread not implemented)", runs);
    std::println("{:<14} {:>16} {:>16}", "queue", "throughput M/s", "round trip ns");

    bench<locked_queue>("locked_queue", cpu_a, cpu_b);
    bench<spsc_queue>("spsc_queue", cpu_a, cpu_b);
}
