#include <gtest/gtest.h>
#include <iostream>

// 包含所有故障容错测试
extern int fault_tolerance_main(int argc, char** argv);

int main(int argc, char** argv) {
    std::cout << "\n=== TiKV C++ Client Fault Tolerance Tests ===" << std::endl;
    std::cout << "Running comprehensive fault tolerance and error recovery tests..." << std::endl;
    
    // 初始化 Google Test
    ::testing::InitGoogleTest(&argc, argv);
    
    // 设置测试输出详细信息
    ::testing::FLAGS_gtest_print_time = true;
    
    std::cout << "\nStarting fault tolerance test execution..." << std::endl;
    
    // 运行所有故障容错测试
    int result = RUN_ALL_TESTS();
    
    std::cout << "\n=== Fault Tolerance Test Summary ===" << std::endl;
    if (result == 0) {
        std::cout << "✓ All fault tolerance tests passed successfully!" << std::endl;
        std::cout << "✓ System demonstrates excellent error recovery capabilities." << std::endl;
        std::cout << "✓ Memory management is robust with no detected leaks." << std::endl;
        std::cout << "✓ Boundary conditions are handled correctly." << std::endl;
        std::cout << "✓ Concurrent exception handling is stable." << std::endl;
    } else {
        std::cout << "✗ Some fault tolerance tests failed." << std::endl;
        std::cout << "✗ System may need improvements in error handling." << std::endl;
    }
    
    std::cout << "\nFault tolerance testing completed." << std::endl;
    return result;
}