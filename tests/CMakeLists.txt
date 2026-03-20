# Cortex tests — Phase 1 开始添加测试文件
# GoogleTest via FetchContent
include(FetchContent)

FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.14.0
)

set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

# ---- 用户态测试（不需要 root）----
add_executable(test_tool_registry test_tool_registry.cpp)
target_link_libraries(test_tool_registry PRIVATE cortex_core GTest::gtest_main)
add_test(NAME test_tool_registry COMMAND test_tool_registry)
set_tests_properties(test_tool_registry PROPERTIES LABELS "user-tests")

add_executable(test_admission test_admission.cpp)
target_link_libraries(test_admission PRIVATE cortex_core GTest::gtest_main)
add_test(NAME test_admission COMMAND test_admission)
set_tests_properties(test_admission PROPERTIES LABELS "user-tests")

add_executable(test_lifecycle test_lifecycle.cpp)
target_link_libraries(test_lifecycle PRIVATE cortex_core GTest::gtest_main)
add_test(NAME test_lifecycle COMMAND test_lifecycle)
set_tests_properties(test_lifecycle PROPERTIES LABELS "user-tests")

add_executable(test_storage test_storage.cpp)
target_link_libraries(test_storage PRIVATE cortex_core GTest::gtest_main)
add_test(NAME test_storage COMMAND test_storage)
set_tests_properties(test_storage PROPERTIES LABELS "user-tests")
