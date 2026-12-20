#pragma once

#include <cstddef>

// Distance that keeps data written by different threads from interfering.
// 128, not 64: Apple silicon has 128-byte lines, and Intel prefetches
// 64-byte lines in adjacent pairs.
inline constexpr std::size_t cache_line = 128uz;
