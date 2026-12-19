#include <array>
#include <atomic>
#include <bit>
#include <concepts>
#include <cstddef>
#include <memory>
#include <mutex>
#include <new>

inline constexpr std::size_t cache_line = 128uz;

template <typename T, std::size_t N>
class SpscQueue {
public:
    static_assert(std::has_single_bit(N), "Capacity must be a non-zero power of 2");

    bool push(const T& item) {
        std::scoped_lock<std::mutex> lock(mut);
        if (size() == N)
            return false;
        data[back++ & N - 1] = item;
        return true;
    }

    bool push(T&& item) {
        std::scoped_lock<std::mutex> lock(mut);
        if (size() == N)
            return false;
        data[back++ & N - 1] = std::move(item);
        return true;
    }

    bool pop(T& item) {
        std::scoped_lock<std::mutex> lock(mut);
        if (empty())
            return false;
        item = std::move(data[front++ & N - 1]);
        return true;
    }

private:
    std::size_t size() {
        return back - front;
    }

    bool empty() {
        return back == front;
    }

private:
    static constexpr std::size_t capacity = N;
    std::array<T, N> data;
    std::mutex mut{};
    std::size_t front{};
    std::size_t back{};
};

// Lock-free version
template <typename T, std::size_t N>
class LockFreeSpscQueue {
public:
    static_assert(std::has_single_bit(N), "Capacity must be a non-zero power of 2");

    static constexpr std::size_t capacity = N;

    template <typename U> requires std::assignable_from<T&, U>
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
