#pragma once

#include <array>
#include <atomic>
#include <bit>
#include <concepts>
#include <cstddef>
#include <memory>
#include <mutex>
#include <new>

inline constexpr std::size_t cache_line = 128uz;

// "U can be assigned into an lvalue of type T". The deduced type comes first
// so the concept can be used directly as a constrained template parameter.
template <typename U, typename T>
concept assignable_to = std::assignable_from<T&, U>;

// Lock-free version
template <typename T, std::size_t N>
class spsc_queue {
public:
    static_assert(std::has_single_bit(N), "Capacity must be a non-zero power of 2");

    static constexpr std::size_t capacity = N;

    template <assignable_to<T> U>
    bool push(U&& item) {
        auto tail = tail_.load(std::memory_order_relaxed);
        if (tail - head_.load(std::memory_order_acquire) == capacity)
            return false;
        data_[tail & mask] = std::forward<U>(item);
        tail_.store(tail + 1, std::memory_order_release);
        return true;
    }

    bool pop(T& item) {
        auto head = head_.load(std::memory_order_relaxed);
        if (head == tail_.load(std::memory_order_acquire))
            return false;
        item = std::move(data_[head & mask]);
        head_.store(head + 1, std::memory_order_release);
        return true;
    }

private:
    static constexpr std::size_t mask = N - 1;

    alignas(cache_line) std::atomic<std::size_t> head_{};
    alignas(cache_line) std::atomic<std::size_t> tail_{};
    alignas(cache_line) std::array<T, N> data_;
};