cmake_minimum_required(VERSION 3.16)
project(OrderMatchingEngine CXX)
 
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
 
# Release build for accurate benchmark numbers
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
 
set(CMAKE_CXX_FLAGS_RELEASE "-O2")
 
# --- Core library (shared by engine and benchmark) ---
add_library(order_book_lib
    src/order_book.cpp
    src/matching_engine.cpp
)
target_include_directories(order_book_lib PUBLIC src)
 
# Link pthreads (needed for std::thread / std::shared_mutex on Linux)
find_package(Threads REQUIRED)
target_link_libraries(order_book_lib PUBLIC Threads::Threads)
 
# --- Benchmark executable ---
add_executable(benchmark src/benchmark.cpp)
target_link_libraries(benchmark PRIVATE order_book_lib)

# --- Demo/test executable ---
add_executable(engine src/main.cpp)
target_link_libraries(engine PRIVATE order_book_lib)