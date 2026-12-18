// Test driver for SpscQueue. Run: ./main.tsk [stress_count]
#include "ring_buffer.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <print>
#include <source_location>
#include <string>
#include <thread>

namespace {

void check(bool cond, const char* what,
           std::source_location loc = std::source_location::current()) {
    if (!cond) {
        std::println(stderr, "FAIL {}:{}: {}", loc.file_name(), loc.line(), what);
        std::exit(EXIT_FAILURE);
    }
}

// Single-threaded: empty/full edges, FIFO order, index wraparound.
void test_basic() {
    SpscQueue<int, 4> q;
    int out = -1;

    check(!q.pop(out), "pop on empty queue must fail");
    check(out == -1, "failed pop must not touch the output");

    for (int i = 0; i < 4; ++i) check(q.push(i), "push into non-full queue");
    check(!q.push(99), "push into full queue must fail");

    for (int i = 0; i < 4; ++i) {
        check(q.pop(out), "pop from non-empty queue");
        check(out == i, "FIFO order");
    }
    check(!q.pop(out), "queue must be empty after draining");

    // Cycle many times past capacity so indices wrap through the mask.
    for (int i = 0; i < 1000; ++i) {
        check(q.push(i), "push during wraparound");
        check(q.pop(out) && out == i, "pop during wraparound");
    }

    std::println("basic: ok");
}

// Move-only type: proves push(T&&) and pop move instead of copying.
void test_move_only() {
    SpscQueue<std::unique_ptr<int>, 2> q;

    check(q.push(std::make_unique<int>(7)), "push move-only value");
    std::unique_ptr<int> out;
    check(q.pop(out), "pop move-only value");
    check(out && *out == 7, "moved value arrives intact");

    std::println("move-only: ok");
}

// Non-trivial type with heap storage: a broken lifetime shows up as
// garbage strings or sanitizer reports.
void test_strings() {
    SpscQueue<std::string, 8> q;
    const std::string long_str(100, 'x');  // longer than SSO buffer

    for (int round = 0; round < 50; ++round) {
        for (int i = 0; i < 8; ++i) check(q.push(long_str), "push string");
        std::string out;
        for (int i = 0; i < 8; ++i) {
            check(q.pop(out), "pop string");
            check(out == long_str, "string survives the queue");
        }
    }

    std::println("strings: ok");
}

// One producer, one consumer. Small capacity so the queue keeps
// hitting full and empty, where the edge-case bugs live.
// A deadline turns a hang (e.g. a thread never seeing the other's
// update) into a loud failure.
void test_stress(long count) {
    static SpscQueue<long, 1024> q;  // static: keep large queues off the stack
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    auto timed_out = [deadline] { return std::chrono::steady_clock::now() > deadline; };

    std::jthread producer([count, timed_out] {
        for (long i = 0; i < count; ++i) {
            while (!q.push(i)) {
                check(!timed_out(), "stress: producer stuck (queue never drains)");
            }
        }
    });

    std::jthread consumer([count, timed_out] {
        long expected = 0;
        long out = -1;
        while (expected < count) {
            if (q.pop(out)) {
                check(out == expected, "stress: values arrive in order, none lost");
                ++expected;
            } else {
                check(!timed_out(), "stress: consumer stuck (never sees new items)");
            }
        }
    });

    producer.join();
    consumer.join();

    long out;
    check(!q.pop(out), "stress: queue empty at the end");
    std::println("stress ({} items): ok", count);
}

}  // namespace

int main(int argc, char** argv) {
    // TSan slows the mutex path a lot; raise this for non-sanitized runs.
    const long count = argc > 1 ? std::atol(argv[1]) : 1'000'000;

    test_basic();
    test_move_only();
    test_strings();
    test_stress(count);

    std::println("all tests passed");
}
