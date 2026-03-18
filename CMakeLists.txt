cmake_minimum_required(VERSION 3.20)
project(cortex VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# ---- 选项 ----
option(CORTEX_BUILD_TESTS "Build Cortex tests" ON)
option(CORTEX_BUILD_EXAMPLES "Build Cortex learning examples" ON)
option(CORTEX_BUILD_BENCHMARKS "Build Cortex benchmarks" OFF)

# ---- 子库：关闭 Cell / Nexus 自身的测试和示例 ----
set(CELL_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(CELL_BUILD_LEARNING OFF CACHE BOOL "" FORCE)
set(CELL_BUILD_BENCHMARKS OFF CACHE BOOL "" FORCE)
set(NEXUS_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(NEXUS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)

add_subdirectory(libs/cell)          # target: cell
add_subdirectory(libs/nexus-async)   # target: nexus_async

# ---- Cortex 核心库 ----
add_library(cortex_core STATIC
    src/tool_registry.cpp
    src/runtime.cpp
)

target_include_directories(cortex_core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_compile_features(cortex_core PUBLIC cxx_std_20)

target_link_libraries(cortex_core
    PUBLIC cell
    PUBLIC nexus_async
)

if(NOT MSVC)
    target_compile_options(cortex_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

# ---- 测试 ----
if(CORTEX_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# ---- 教程实验代码 ----
if(CORTEX_BUILD_EXAMPLES)
    add_subdirectory(examples/learning)
endif()
