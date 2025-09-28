#include <gtest/gtest.h>
#include <iostream>

// 包含所有性能基准测试
extern int benchmark_main(int argc, char** argv);

int main(int argc, char** argv) {
    std::cout << "\n=== TiKV C++ Client Performance Benchmark Tests ===" << std::endl;
    std::cout << "Running comprehensive performance benchmarks..." << std::endl;
    
    // 初始化 Google Test
    ::testing::InitGoogleTest(&argc, argv);
    
    // 设置测试输出详细信息
    ::testing::FLAGS_gtest_print_time = true;
    
    std::cout << "\nStarting performance benchmark execution..." << std::endl;
    
    // 运行所有基准测试
    int result = RUN_ALL_TESTS();
    
    std::cout << "\n=== Performance Benchmark Summary ===" << std::endl;
    if (result == 0) {
        std::cout << "✓ All performance benchmarks completed successfully!" << std::endl;
        std::cout << "✓ System performance meets the required benchmarks." << std::endl;
    } else {
        std::cout << "✗ Some performance benchmarks failed." << std::endl;
        std::cout << "✗ System performance may need optimization." << std::endl;
    }
    
    std::cout << "\nPerformance testing completed." << std::endl;
    return result;
}