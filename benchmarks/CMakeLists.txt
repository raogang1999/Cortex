# Cortex 基准测试
add_executable(bench_cortex bench_cortex.cpp)
target_link_libraries(bench_cortex PRIVATE cortex_core)
