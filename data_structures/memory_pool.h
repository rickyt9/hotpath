#pragma once

#include <bitset>
#include <cassert>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <type_traits>
#include <utility>

inline constexpr std::size_t cache_line = 128uz;

template <typename T, std::size_t N>
class memory_pool {
public:
    static_assert(N > 0, "Capacity must be greater than 0");
    static_assert(N <= std::numeric_limits<std::uint32_t>::max(),
                  "Capacity must fit in the 32-bit free-list index");

    memory_pool() {
        for (std::uint32_t i{}; i < N; ++i)
            blocks_[i].next = i + 1;
    }

    // No copy operations
    memory_pool(const memory_pool&) = delete;
    memory_pool& operator=(const memory_pool&) = delete;

    // No move operations
    memory_pool(memory_pool&&) = delete;
    memory_pool& operator=(memory_pool&&) = delete;

    ~memory_pool() {
        std::bitset<N> is_free{};
        for (std::uint32_t i{free_head_}; i < N; i = blocks_[i].next)
            is_free.set(i);
        for (std::uint32_t i{}; i < N; ++i) {
            if (!is_free[i])
                std::destroy_at(&blocks_[i].item);
        } 
    }

    template <typename... Args>
    requires std::is_nothrow_constructible_v<T, Args...>
    T* allocate(Args&&... args) {
        if (free_head_ == N)
            return nullptr;
        
        block& free_block = blocks_[free_head_];
        free_head_ = free_block.next;
        return std::construct_at(&free_block.item, std::forward<Args>(args)...);
    }

    void deallocate(T* item) {
        auto index = reinterpret_cast<block*>(item) - blocks_;
        assert(index >= 0 && std::cmp_less(index, N));

        auto new_head = static_cast<std::uint32_t>(index);
        std::destroy_at(item);
        blocks_[new_head].next = free_head_;
        free_head_ = new_head;
    }

private:
    union block {
        T item;
        std::uint32_t next;
        block() {}
        ~block() {}
    };

    alignas(cache_line) block blocks_[N];
    std::uint32_t free_head_{};
};


