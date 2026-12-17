#include <array>
#include <bit>
#include <cstddef>
#include <memory>
#include <mutex>

template <typename T, std::size_t N>
class SpscQueue {
public:
    static_assert(std::has_single_bit(N), "Capacity must be a power of 2");

    SpscQueue() {
    }

    bool push(T item) {
        std::scoped_lock<std::mutex> lock(mut);
        if (back - front == N) {
            return false;
        }
        data[back++ & (N - 1)] = item;
        return true;
    }

    T* top() {
        std::scoped_lock<std::mutex> lock(mut);
    }

    bool pop() {
        std::scoped_lock<std::mutex> lock(mut);
        if (back == front) {
            return false;
        }
        auto index = front & (N - 1);
        front++;
        return true;
    }

private:
    std::size_t size() {
        std::scoped_lock<std::mutex> lock(mut);
        return back - front;
    }

    bool empty() {
        std::scoped_lock<std::mutex> lock(mut);
        return back == front;
    }

private:
    std::array<T, N> data;
    std::mutex mut{};
    std::size_t front{};
    std::size_t back{};
};

// template <typename T, size_t N>
// bool SpscQueue<T, N>::push() {

// }
