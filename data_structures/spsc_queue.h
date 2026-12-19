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

/**
 * Lock-free Queue
 * Invariants:
 * - Slots before head and tail hold LIVE objects. Every other slot is raw bytes, no object.
*/
template <typename T, std::size_t N>
class spsc_queue {
public:
    static_assert(std::has_single_bit(N), "Capacity must be a non-zero power of 2");

    static constexpr std::size_t capacity = N;

    ~spsc_queue() {
        auto head = head_.load(std::memory_order_relaxed);
        auto tail = tail_.load(std::memory_order_relaxed);
        for (;head != tail; ++head)
            std::destroy_at(std::launder(to_slot(head)));
    }

    template <typename Arg>
    requires std::constructible_from<T, Arg>
    bool push(Arg&& item) {
        auto tail = tail_.load(std::memory_order_relaxed);
        if (tail - head_.load(std::memory_order_acquire) == capacity)
            return false;
        
        // If we reach this point, it's guaranteed there is a slot to construct
        std::construct_at(to_slot(tail), std::forward<Arg>(item));

        tail_.store(tail + 1, std::memory_order_release);
        return true;
    }

    bool pop(T& item) {
        auto head = head_.load(std::memory_order_relaxed);
        if (head == tail_.load(std::memory_order_acquire))
            return false;
        
        // If we reach this point, it's guaranteed there is something to pop
        T* source = std::launder(to_slot(head));
        item = std::move(*source);
        std::destroy_at(source);

        head_.store(head + 1, std::memory_order_release);
        return true;
    }

private:
    T* to_slot(std::size_t index) {
        return reinterpret_cast<T*>(buffer_ + (index & mask) * sizeof(T));
    }

private:
    static constexpr std::size_t mask = N - 1;

    alignas(cache_line) std::atomic<std::size_t> head_{};
    alignas(cache_line) std::atomic<std::size_t> tail_{};
    // Strictest alignment wins: own cache line, and valid for over-aligned T.
    alignas(cache_line) alignas(T) std::byte buffer_[sizeof(T) * N];
};