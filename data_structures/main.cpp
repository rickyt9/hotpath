// Test driver for locked_queue and spsc_queue.
// Run: ./main.tsk [stress_count]
#include "locked_queue.h"
#include "spsc_queue.h"

#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <print>
#include <source_location>
#include <string>
#include <string_view>
#include <thread>

namespace {

// Every test is a template over the queue class, run once for each queue.

void check(bool cond, const char* what,
           std::source_location loc = std::source_location::current()) {
    if (!cond) {
        std::println(stderr, "FAIL {}:{}: {}", loc.file_name(), loc.line(), what);
        std::exit(EXIT_FAILURE);
    }
}

// ---- Compile-time checks -------------------------------------------------

template <typename Q, typename V>
concept can_push = requires(Q q, V v) { q.push(v); };

// The push constraint must reject unrelated types up front.
static_assert(can_push<spsc_queue<int, 4>, int>);
static_assert(can_push<spsc_queue<std::string, 4>, const char*>);
static_assert(!can_push<spsc_queue<int, 4>, std::string>,
              "push must reject types T cannot be constructed from");

// alignas on the members must propagate to the whole object.
static_assert(alignof(spsc_queue<int, 4>) == cache_line,
              "queue should be aligned to the separation constant");

// ---- Runtime tests -------------------------------------------------------

// Single-threaded: empty/full edges, FIFO order, index wraparound.
template <template <typename, std::size_t> class Queue>
void test_basic() {
    Queue<int, 4> q;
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
}

// Move-only type: proves the rvalue path moves instead of copying.
template <template <typename, std::size_t> class Queue>
void test_move_only() {
    Queue<std::unique_ptr<int>, 2> q;

    check(q.push(std::make_unique<int>(7)), "push move-only value");
    std::unique_ptr<int> out;
    check(q.pop(out), "pop move-only value");
    check(out && *out == 7, "moved value arrives intact");
}

// Lvalues must be copied, never moved from: catches forwarding with the
// wrong type, which silently empties the caller's object.
template <template <typename, std::size_t> class Queue>
void test_lvalue_not_moved() {
    Queue<std::string, 2> q;
    std::string original(100, 'y');  // longer than SSO, so a move empties it

    check(q.push(original), "push lvalue string");
    check(original.size() == 100, "pushing an lvalue must not move from it");

    const std::string const_original(100, 'z');
    check(q.push(const_original), "push const lvalue string");

    std::string out;
    check(q.pop(out) && out == original, "copied lvalue arrives intact");
    check(q.pop(out) && out == const_original, "copied const lvalue arrives intact");
}

// Non-trivial type with heap storage: a broken lifetime shows up as
// garbage strings or sanitizer reports.
template <template <typename, std::size_t> class Queue>
void test_strings() {
    Queue<std::string, 8> q;
    const std::string long_str(100, 'x');

    for (int round = 0; round < 50; ++round) {
        for (int i = 0; i < 8; ++i) check(q.push(long_str), "push string");
        std::string out;
        for (int i = 0; i < 8; ++i) {
            check(q.pop(out), "pop string");
            check(out == long_str, "string survives the queue");
        }
    }
}

// Counts live instances, so leaks and double-destroys both show up.
struct Counted {
    static inline int live = 0;
    int value = 0;
    Counted() noexcept { ++live; }
    Counted(int v) noexcept : value(v) { ++live; }
    Counted(const Counted& o) noexcept : value(o.value) { ++live; }
    Counted(Counted&& o) noexcept : value(o.value) { ++live; }
    Counted& operator=(const Counted&) noexcept = default;
    Counted& operator=(Counted&&) noexcept = default;
    ~Counted() { --live; }
};

// Destroying a queue that still holds elements must destroy each one exactly
// once, including after the indices have wrapped past capacity and when full.
template <template <typename, std::size_t> class Queue>
void test_destructor() {
    for (int leftover : {0, 1, 3, 4}) {
        Counted::live = 0;
        {
            Queue<Counted, 4> q;
            Counted out;
            for (int i = 0; i < 5; ++i) {  // wrap the indices first
                check(q.push(i) && q.pop(out), "destructor: warm-up push/pop");
            }
            for (int i = 0; i < leftover; ++i) {
                check(q.push(i), "destructor: fill with leftovers");
            }
        }
        check(Counted::live == 0, "destructor: every element destroyed exactly once");
    }
}

// One producer, one consumer. Small capacity so the queue keeps
// hitting full and empty, where the edge-case bugs live.
// A deadline turns a hang (e.g. a thread never seeing the other's
// update) into a loud failure.
template <template <typename, std::size_t> class Queue>
void test_stress(long count) {
    static Queue<long, 1024> q;  // static: keep large queues off the stack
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
}

template <template <typename, std::size_t> class Queue>
void run_all(std::string_view name, long count) {
    test_basic<Queue>();
    test_move_only<Queue>();
    test_lvalue_not_moved<Queue>();
    test_strings<Queue>();
    test_destructor<Queue>();
    test_stress<Queue>(count);
    std::println("{}: ok (stress {} items)", name, count);
}

}  // namespace

int main(int argc, char** argv) {
    // TSan slows things down a lot; raise this for non-sanitized runs.
    const long count = argc > 1 ? std::atol(argv[1]) : 1'000'000;

    run_all<locked_queue>("locked_queue", count);
    run_all<spsc_queue>("spsc_queue", count);

    std::println("all tests passed");
}
