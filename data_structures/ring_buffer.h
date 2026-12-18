#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <memory>
#include <mutex>
#include <new>

constexpr std::size_t cache_line = 128uz;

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

    bool push(const T& item) {
        auto write_idx = write_idx_.load(std::memory_order_relaxed);
        if (write_idx - read_idx_.load(std::memory_order_acquire) == N)
            return false;
        data[write_idx & N - 1] = item;
        write_idx_.store(write_idx + 1, std::memory_order_release);
        return true;
    }

    bool push(T&& item) {
        auto write_idx = write_idx_.load(std::memory_order_relaxed);
        if (write_idx - read_idx_.load(std::memory_order_acquire) == N)
            return false;
        data[write_idx & N - 1] = std::move(item);
        write_idx_.store(write_idx + 1, std::memory_order_release);
        return true;
    }

    bool pop(T& item) {
        auto read_idx = read_idx_.load(std::memory_order_relaxed);
        if (read_idx == write_idx_.load(std::memory_order_acquire))
            return false;
        item = std::move(data[read_idx & N - 1]);
        read_idx_.store(read_idx + 1, std::memory_order_release);
        return true;
    }

private:
    static constexpr std::size_t capacity = N;

    alignas(cache_line) std::atomic<std::size_t> read_idx_{};
    alignas(cache_line) std::atomic<std::size_t> write_idx_{};
    alignas(cache_line) std::array<T, N> data;
};
