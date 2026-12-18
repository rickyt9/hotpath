#include <array>
#include <bit>
#include <cstddef>
#include <memory>
#include <mutex>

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

// template <typename T, size_t N>
// bool SpscQueue<T, N>::push() {

// }
