// Test driver for memory_pool. Built with ASan + UBSan (see pool_test.tsk).
#include "memory_pool.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <print>
#include <random>
#include <source_location>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include <csignal>
#include <sys/wait.h>
#include <unistd.h>

namespace {

void check(bool cond, const char* what,
           std::source_location loc = std::source_location::current()) {
    if (!cond) {
        std::println(stderr, "FAIL {}:{}: {}", loc.file_name(), loc.line(), what);
        std::exit(EXIT_FAILURE);
    }
}

struct Order {
    long id;
    int price;
    int qty;
};

// Counts live instances, so leaks and double-destroys both show up.
struct Counted {
    static inline int live = 0;
    int value;
    explicit Counted(int v) noexcept : value(v) { ++live; }
    Counted(const Counted&) = delete;
    Counted& operator=(const Counted&) = delete;
    ~Counted() { --live; }
};

// ---- Compile-time checks -------------------------------------------------

template <typename Pool, typename... Args>
concept can_allocate =
    requires(Pool& p, Args&&... args) { p.allocate(std::forward<Args>(args)...); };

static_assert(can_allocate<memory_pool<Order, 4>, long, int, int>);
static_assert(can_allocate<memory_pool<std::string, 4>, std::string>);
static_assert(!can_allocate<memory_pool<std::string, 4>, const char*>,
              "constructors that may throw must be rejected");
static_assert(!std::is_copy_constructible_v<memory_pool<Order, 4>>);
static_assert(!std::is_move_constructible_v<memory_pool<Order, 4>>);

// ---- Runtime tests -------------------------------------------------------

void test_fill_and_exhaust() {
    memory_pool<Order, 4> pool;
    std::array<Order*, 4> orders{};

    for (int i = 0; i < 4; ++i) {
        orders[i] = pool.allocate(long{i}, i * 10, i * 100);
        check(orders[i] != nullptr, "allocate from a non-full pool");
    }
    check(pool.allocate(9L, 9, 9) == nullptr, "allocate from a full pool returns null");

    // Every object keeps its own values, so no two share a block.
    for (int i = 0; i < 4; ++i) {
        check(orders[i]->id == i && orders[i]->price == i * 10 && orders[i]->qty == i * 100,
              "objects do not overlap");
    }

    pool.deallocate(orders[2]);
    check(pool.allocate(5L, 5, 5) != nullptr, "a full pool is usable again after one free");
    check(pool.allocate(6L, 6, 6) == nullptr, "and full again after that");
}

void test_last_freed_is_reused_first() {
    memory_pool<Order, 4> pool;
    Order* a = pool.allocate(1L, 1, 1);
    Order* b = pool.allocate(2L, 2, 2);
    Order* c = pool.allocate(3L, 3, 3);

    pool.deallocate(a);
    pool.deallocate(c);
    pool.deallocate(b);
    check(pool.allocate(4L, 4, 4) == b, "last freed comes back first");
    check(pool.allocate(5L, 5, 5) == c, "then the one before it");
    check(pool.allocate(6L, 6, 6) == a, "then the first freed");
}

template <typename T>
void check_alignment() {
    memory_pool<T, 8> pool;
    for (int i = 0; i < 8; ++i) {
        T* p = pool.allocate();
        check(reinterpret_cast<std::uintptr_t>(p) % alignof(T) == 0, "object is aligned");
    }
}

void test_alignment() {
    struct alignas(256) Wide { char c; };
    check_alignment<char>();  // smaller than the free-list link
    check_alignment<double>();
    check_alignment<std::string>();
    check_alignment<Wide>();  // stricter than cache_line
}

// Destroying a pool must destroy exactly the objects that are still live,
// for every possible combination of live and free blocks.
void test_destructor() {
    constexpr int n = 5;
    for (unsigned live_mask = 0; live_mask < (1u << n); ++live_mask) {
        {
            memory_pool<Counted, n> pool;
            std::array<Counted*, n> items{};
            int expected = 0;
            for (int i = 0; i < n; ++i) items[i] = pool.allocate(i);
            for (int i = 0; i < n; ++i) {
                if (live_mask & (1u << i)) ++expected;
                else pool.deallocate(items[i]);
            }
            check(Counted::live == expected, "deallocate destroys exactly one object");
        }
        check(Counted::live == 0, "pool destructor destroys every live object once");
    }
}

// Heap-owning type: ASan reports leaks, double frees and clobbered bytes.
void test_strings() {
    memory_pool<std::string, 3> pool;
    std::string* a = pool.allocate(std::string(100, 'a'));
    std::string* b = pool.allocate(std::string(100, 'b'));
    pool.deallocate(a);
    std::string* c = pool.allocate(std::string(100, 'c'));
    check(*b == std::string(100, 'b') && *c == std::string(100, 'c'), "strings survive reuse");
    // b and c stay live on purpose: the pool destructor must free them.
}

// Random allocate/deallocate, checked against a plain vector of live objects.
void test_churn() {
    constexpr std::size_t n = 64;
    {
        memory_pool<Counted, n> pool;
        std::vector<std::pair<Counted*, int>> live;
        std::mt19937 rng{42};
        for (int step = 0; step < 100'000; ++step) {
            if (rng() % 2 == 0) {
                Counted* p = pool.allocate(step);
                check((p == nullptr) == (live.size() == n), "null exactly when full");
                if (p) live.emplace_back(p, step);
            } else if (!live.empty()) {
                const std::size_t i = rng() % live.size();
                check(live[i].first->value == live[i].second, "value intact until freed");
                pool.deallocate(live[i].first);
                live[i] = live.back();
                live.pop_back();
            }
        }
        check(Counted::live == static_cast<int>(live.size()), "live count matches the model");
    }
    check(Counted::live == 0, "nothing left after churn");
}

// Runs f in a child process and reports whether it died from assert().
template <typename F>
bool aborts(F f) {
    const pid_t pid = fork();
    check(pid >= 0, "fork");
    if (pid == 0) {
        std::fclose(stderr);  // hide the expected assert message
        f();
        _exit(0);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    return WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT;
}

void test_bad_pointers() {
    static memory_pool<Order, 4> pool, other;
    Order* foreign = other.allocate(1L, 1, 1);
    Order* valid = pool.allocate(1L, 1, 1);
    check(aborts([] { pool.deallocate(nullptr); }), "null pointer trips the assert");
    check(aborts([=] { pool.deallocate(foreign); }), "foreign pointer trips the assert");
    check(!aborts([=] { pool.deallocate(valid); }), "valid pointer does not");
}

}  // namespace

int main() {
    test_fill_and_exhaust();
    test_last_freed_is_reused_first();
    test_alignment();
    test_destructor();
    test_strings();
    test_churn();
    test_bad_pointers();
    std::println("memory_pool: all tests passed");
}
