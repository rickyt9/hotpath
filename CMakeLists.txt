cmake_minimum_required(VERSION 3.20)
project(hotpath)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(hotpath.tsk
  trading_engine/main.cpp
)
