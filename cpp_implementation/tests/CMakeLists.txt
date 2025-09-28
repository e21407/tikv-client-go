# 测试 CMakeLists.txt

# 查找 gtest
find_package(GTest)
if(NOT GTest_FOUND)
    # 如果系统没有安装 gtest，尝试使用简单的测试框架
    message(WARNING "GTest not found, using simple test framework")
    
    # 简单测试执行器
    add_executable(simple_tests
        unit/test_priority_queue.cpp
        unit/test_batch_commands_entry.cpp
        unit/test_batch_commands_builder.cpp
        unit/simple_test_main.cpp
    )
    
    target_link_libraries(simple_tests tikv_batch_client)
    
    # 添加测试
    add_test(NAME simple_tests COMMAND simple_tests)
    
else()
    # 使用 GTest
    add_executable(unit_tests
        unit/test_priority_queue.cpp
        unit/test_batch_commands_entry.cpp
        unit/test_batch_commands_builder.cpp
        unit/gtest_main.cpp
    )
    
    target_link_libraries(unit_tests tikv_batch_client GTest::GTest GTest::Main)
    
    # 添加测试
    add_test(NAME unit_tests COMMAND unit_tests)
endif()

# 集成测试
add_executable(integration_tests
    integration/test_batch_flow.cpp
    integration/test_full_integration.cpp
    integration/simple_test_main.cpp
)

target_link_libraries(integration_tests tikv_batch_client)
add_test(NAME integration_tests COMMAND integration_tests)

# 安装测试
install(TARGETS simple_tests integration_tests
    RUNTIME DESTINATION bin/tests
)

# Add performance benchmarks
add_subdirectory(performance)

# Add fault tolerance tests
add_subdirectory(fault_tolerance)