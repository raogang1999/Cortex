cmake_minimum_required(VERSION 3.20)
project(cortex VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)   # pybind11 .so 需要所有静态库 -fPIC

# ---- 选项 ----
option(CORTEX_BUILD_TESTS "Build Cortex tests" ON)
option(CORTEX_BUILD_EXAMPLES "Build Cortex learning examples" ON)
option(CORTEX_BUILD_BENCHMARKS "Build Cortex benchmarks" OFF)
option(CORTEX_BUILD_PYTHON "Build pybind11 Python binding" ON)

# ---- 子库：关闭 Cell / Nexus / Engram 自身的测试和示例 ----
set(CELL_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(CELL_BUILD_LEARNING OFF CACHE BOOL "" FORCE)
set(CELL_BUILD_BENCHMARKS OFF CACHE BOOL "" FORCE)
set(NEXUS_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(NEXUS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(ENGRAM_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ENGRAM_BUILD_PYTHON OFF CACHE BOOL "" FORCE)
set(ENGRAM_BUILD_BENCHMARKS OFF CACHE BOOL "" FORCE)
set(ENGRAM_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)

add_subdirectory(libs/cell)          # target: cell
add_subdirectory(libs/nexus-async)   # target: nexus_async
add_subdirectory(libs/engram)        # target: engram_engine

# ---- nlohmann/json (header-only) ----
include(FetchContent)
FetchContent_Declare(
    nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
    URL_HASH SHA256=d6c65aca6b1ed68e7a182f4757257b107ae403032760ed6ef121c9d55e81757d
)
FetchContent_MakeAvailable(nlohmann_json)

# ---- Cortex 核心库 ----
add_library(cortex_core STATIC
    src/tool_registry.cpp
    src/admission_controller.cpp
    src/tool_executor.cpp
    src/agent_state_store.cpp
    src/runtime.cpp
    src/storage_proxy.cpp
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
    PUBLIC engram_engine
    PRIVATE nlohmann_json::nlohmann_json
)

if(NOT MSVC)
    target_compile_options(cortex_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

# ---- Python binding (pybind11) ----
if(CORTEX_BUILD_PYTHON)
    include(FetchContent)
    FetchContent_Declare(
        pybind11
        GIT_REPOSITORY https://github.com/pybind/pybind11.git
        GIT_TAG v2.12.0
    )
    FetchContent_MakeAvailable(pybind11)

    pybind11_add_module(cortex_py python/bindings.cpp)
    target_link_libraries(cortex_py PRIVATE cortex_core)

    # 将 .so 输出到 build 目录下方便 import
    set_target_properties(cortex_py PROPERTIES
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/python"
    )
endif()

# ---- 测试 ----
if(CORTEX_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# ---- 基准测试 ----
if(CORTEX_BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()

# ---- 教程实验代码 ----
if(CORTEX_BUILD_EXAMPLES)
    add_subdirectory(examples/learning)
endif()
