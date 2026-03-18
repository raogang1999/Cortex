# Unit 0: CMake 多库项目基础 — 验证 Cell + Nexus 链接
add_executable(verify_linkage verify_linkage.cpp)
target_link_libraries(verify_linkage PRIVATE cortex_core)
