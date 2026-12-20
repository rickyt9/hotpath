cmake_minimum_required(VERSION 3.20)
project(hotpath)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(main.tsk
    data_structures/main.cpp
)

target_compile_options(main.tsk PRIVATE
    -fsanitize=thread -O1 -g
)

target_link_options(main.tsk PRIVATE
    -fsanitize=thread
)

# Benchmark: optimized, no sanitizers (they distort timings).
add_executable(bench.tsk
    data_structures/bench.cpp
)

target_compile_options(bench.tsk PRIVATE
    -O3 -DNDEBUG
)
