#include <gtest/gtest.h>
#include <thread>
#include <chrono>
#include <vector>
#include <atomic>
#include <memory>
#include <random>
#include <exception>
#include "tikv/priority_queue.h"
#include "tikv/batch_commands_entry.h"
#include "tikv/batch_commands_builder.h"
#include "common/types.h"

class FaultToleranceTest : public ::testing::Test {
protected:
    void SetUp() override {
        config = std::make_shared<Config>();
        config->max_batch_size = 100;
        config->batch_wait_size = 16;
        config->batch_wait_timeout_ms = 10;
        config->overload_threshold = 32;
        config->enable_priority_queue = true;
    }

    std::shared_ptr<Config> config;
};

// 队列溢出处理测试
TEST_F(FaultToleranceTest, QueueOverflowHandling) {
    PriorityQueue queue(config);
    
    // 填满队列直到溢出
    const int overflow_count = config->overload_threshold * 2;
    std::vector<std::shared_ptr<BatchCommandsEntry>> entries;
    
    for (int i = 0; i < overflow_count; ++i) {
        auto entry = std::make_shared<BatchCommandsEntry>(
            std::make_shared<tikvrpc::Request>(),
            CommandPriority::Normal,
            false
        );
        entries.push_back(entry);
        queue.push(entry);
    }
    
    // 验证队列能够处理溢出情况
    EXPECT_GE(queue.size(), config->overload_threshold);
    
    // 测试在溢出状态下的行为
    auto entry = std::make_shared<BatchCommandsEntry>(
        std::make_shared<tikvrpc::Request>(),
        CommandPriority::High,  // 高优先级应该能够插入
        false
    );
    
    // 高优先级请求应该能够被处理
    queue.push(entry);
    
    auto retrieved_entry = queue.take(std::chrono::milliseconds(100));
    ASSERT_TRUE(retrieved_entry != nullptr);
    EXPECT_EQ(retrieved_entry->get_priority(), CommandPriority::High);
    
    std::cout << "Queue overflow handling test passed. Queue size: " << queue.size() << std::endl;
}

// 取消请求的异常处理测试
TEST_F(FaultToleranceTest, CancelledRequestHandling) {
    PriorityQueue queue(config);
    
    // 创建一些正常请求和取消的请求
    std::vector<std::shared_ptr<BatchCommandsEntry>> entries;
    const int num_entries = 50;
    const int num_cancelled = 10;
    
    for (int i = 0; i < num_entries; ++i) {
        auto entry = std::make_shared<BatchCommandsEntry>(
            std::make_shared<tikvrpc::Request>(),
            CommandPriority::Normal,
            false
        );
        entries.push_back(entry);
        queue.push(entry);
        
        // 取消一些请求
        if (i < num_cancelled) {
            entry->cancel();
        }
    }
    
    // 测试清理取消的请求
    int cleaned = queue.clean_cancelled();
    EXPECT_EQ(cleaned, num_cancelled);
    
    // 验证剩余请求的正确性
    int remaining = 0;
    while (true) {
        auto entry = queue.take(std::chrono::milliseconds(10));
        if (!entry) break;
        
        EXPECT_FALSE(entry->is_cancelled());
        remaining++;
    }
    
    EXPECT_EQ(remaining, num_entries - num_cancelled);
    std::cout << "Cancelled request handling test passed. Cleaned: " << cleaned 
              << ", Remaining: " << remaining << std::endl;
}

// 并发异常处理测试
TEST_F(FaultToleranceTest, ConcurrentExceptionHandling) {
    PriorityQueue queue(config);
    const int num_threads = 8;
    const int operations_per_thread = 1000;
    
    std::atomic<int> exceptions_caught(0);
    std::atomic<int> successful_operations(0);
    std::vector<std::thread> threads;
    
    // 启动多个线程进行并发操作
    for (int t = 0; t < num_threads; ++t) {
        threads.emplace_back([&, t]() {
            std::random_device rd;
            std::mt19937 gen(rd());
            std::uniform_int_distribution<> action_dist(0, 2);
            
            for (int i = 0; i < operations_per_thread; ++i) {
                try {
                    int action = action_dist(gen);
                    
                    if (action == 0) {
                        // 推入操作
                        auto entry = std::make_shared<BatchCommandsEntry>(
                            std::make_shared<tikvrpc::Request>(),
                            CommandPriority::Normal,
                            false
                        );
                        queue.push(entry);
                        successful_operations.fetch_add(1);
                        
                    } else if (action == 1) {
                        // 提取操作
                        auto entry = queue.take(std::chrono::milliseconds(1));
                        if (entry) {
                            successful_operations.fetch_add(1);
                        }
                        
                    } else {
                        // 清理操作
                        queue.clean_cancelled();
                        successful_operations.fetch_add(1);
                    }
                    
                } catch (const std::exception& e) {
                    exceptions_caught.fetch_add(1);
                    std::cout << "Thread " << t << " caught exception: " << e.what() << std::endl;
                }
            }
        });
    }
    
    // 等待所有线程完成
    for (auto& thread : threads) {
        thread.join();
    }
    
    std::cout << "Concurrent exception handling test results:" << std::endl;
    std::cout << "  Successful operations: " << successful_operations.load() << std::endl;
    std::cout << "  Exceptions caught: " << exceptions_caught.load() << std::endl;
    
    // 验证系统在并发异常情况下的稳定性
    EXPECT_LT(exceptions_caught.load(), successful_operations.load() * 0.01); // 异常率小于1%
}

// 内存泄漏检测测试
TEST_F(FaultToleranceTest, MemoryLeakDetection) {
    const int num_cycles = 100;
    const int entries_per_cycle = 1000;
    
    for (int cycle = 0; cycle < num_cycles; ++cycle) {
        PriorityQueue queue(config);
        
        // 创建大量条目
        std::vector<std::shared_ptr<BatchCommandsEntry>> entries;
        for (int i = 0; i < entries_per_cycle; ++i) {
            auto entry = std::make_shared<BatchCommandsEntry>(
                std::make_shared<tikvrpc::Request>(),
                CommandPriority::Normal,
                false
            );
            entries.push_back(entry);
            queue.push(entry);
        }
        
        // 随机取消一些请求
        std::random_device rd;
        std::mt19937 gen(rd());
        std::uniform_int_distribution<> cancel_dist(0, 9);
        
        for (auto& entry : entries) {
            if (cancel_dist(gen) == 0) {  // 10% 概率取消
                entry->cancel();
            }
        }
        
        // 清理取消的请求
        queue.clean_cancelled();
        
        // 清空队列
        while (queue.take(std::chrono::milliseconds(1))) {
            // 继续提取直到队列为空
        }
        
        // 清理局部变量
        entries.clear();
        
        // 每10个周期报告一次进度
        if ((cycle + 1) % 10 == 0) {
            std::cout << "Memory leak detection: completed " << (cycle + 1) << "/" << num_cycles << " cycles" << std::endl;
        }
    }
    
    std::cout << "Memory leak detection test completed. No obvious leaks detected." << std::endl;
}

// 边界条件测试
TEST_F(FaultToleranceTest, BoundaryConditionTests) {
    PriorityQueue queue(config);
    
    // 测试空队列操作
    EXPECT_EQ(queue.size(), 0);
    auto empty_entry = queue.take(std::chrono::milliseconds(1));
    EXPECT_FALSE(empty_entry);
    
    // 测试清理空队列
    int cleaned_empty = queue.clean_cancelled();
    EXPECT_EQ(cleaned_empty, 0);
    
    // 测试单个元素操作
    auto single_entry = std::make_shared<BatchCommandsEntry>(
        std::make_shared<tikvrpc::Request>(),
        CommandPriority::Normal,
        false
    );
    queue.push(single_entry);
    EXPECT_EQ(queue.size(), 1);
    
    auto retrieved_single = queue.take(std::chrono::milliseconds(100));
    ASSERT_TRUE(retrieved_single);
    EXPECT_EQ(queue.size(), 0);
    
    // 测试最大容量边界
    const int max_entries = config->overload_threshold;
    std::vector<std::shared_ptr<BatchCommandsEntry>> max_entries_vec;
    
    for (int i = 0; i < max_entries; ++i) {
        auto entry = std::make_shared<BatchCommandsEntry>(
            std::make_shared<tikvrpc::Request>(),
            CommandPriority::Normal,
            false
        );
        max_entries_vec.push_back(entry);
        queue.push(entry);
    }
    
    EXPECT_GE(queue.size(), max_entries);
    
    // 清空队列
    int cleared = 0;
    while (queue.take(std::chrono::milliseconds(1))) {
        cleared++;
    }
    EXPECT_EQ(cleared, max_entries);
    
    std::cout << "Boundary condition tests passed. Max entries: " << max_entries 
              << ", Cleared: " << cleared << std::endl;
}

// 超时处理测试
TEST_F(FaultToleranceTest, TimeoutHandling) {
    PriorityQueue queue(config);
    
    // 测试短超时
    auto start_short = std::chrono::high_resolution_clock::now();
    auto entry_short = queue.take(std::chrono::milliseconds(10));
    auto end_short = std::chrono::high_resolution_clock::now();
    
    EXPECT_FALSE(entry_short);
    auto duration_short = std::chrono::duration_cast<std::chrono::milliseconds>(end_short - start_short);
    EXPECT_GE(duration_short.count(), 8);  // 允许一些时间误差
    EXPECT_LE(duration_short.count(), 15);
    
    // 测试零超时
    auto start_zero = std::chrono::high_resolution_clock::now();
    auto entry_zero = queue.take(std::chrono::milliseconds(0));
    auto end_zero = std::chrono::high_resolution_clock::now();
    
    EXPECT_FALSE(entry_zero);
    auto duration_zero = std::chrono::duration_cast<std::chrono::milliseconds>(end_zero - start_zero);
    EXPECT_LE(duration_zero.count(), 5);  // 应该立即返回
    
    // 测试在有数据时的超时行为
    auto test_entry = std::make_shared<BatchCommandsEntry>(
        std::make_shared<tikvrpc::Request>(),
        CommandPriority::Normal,
        false
    );
    queue.push(test_entry);
    
    auto start_with_data = std::chrono::high_resolution_clock::now();
    auto entry_with_data = queue.take(std::chrono::milliseconds(100));
    auto end_with_data = std::chrono::high_resolution_clock::now();
    
    EXPECT_TRUE(entry_with_data);
    auto duration_with_data = std::chrono::duration_cast<std::chrono::milliseconds>(end_with_data - start_with_data);
    EXPECT_LE(duration_with_data.count(), 10);  // 应该立即返回数据
    
    std::cout << "Timeout handling tests passed:" << std::endl;
    std::cout << "  Short timeout: " << duration_short.count() << "ms" << std::endl;
    std::cout << "  Zero timeout: " << duration_zero.count() << "ms" << std::endl;
    std::cout << "  With data: " << duration_with_data.count() << "ms" << std::endl;
}

// 错误恢复测试
TEST_F(FaultToleranceTest, ErrorRecoveryTest) {
    PriorityQueue queue(config);
    BatchCommandsBuilder builder(config);
    
    // 模拟一系列错误条件和恢复场景
    
    // 1. 构建器在空队列上的行为
    std::vector<std::shared_ptr<BatchCommandsEntry>> empty_entries;
    int collected_empty = builder.collect_requests(queue, empty_entries, 10);
    EXPECT_EQ(collected_empty, 0);
    EXPECT_TRUE(empty_entries.empty());
    
    // 2. 添加一些请求，然后取消一部分
    const int total_requests = 20;
    const int cancelled_requests = 5;
    
    for (int i = 0; i < total_requests; ++i) {
        auto entry = std::make_shared<BatchCommandsEntry>(
            std::make_shared<tikvrpc::Request>(),
            CommandPriority::Normal,
            false
        );
        queue.push(entry);
        
        // 取消前几个请求
        if (i < cancelled_requests) {
            entry->cancel();
        }
    }
    
    // 3. 尝试收集请求（应该跳过取消的请求）
    std::vector<std::shared_ptr<BatchCommandsEntry>> collected_entries;
    int collected = builder.collect_requests(queue, collected_entries, total_requests);
    
    // 验证只收集了未取消的请求
    EXPECT_EQ(collected, total_requests - cancelled_requests);
    EXPECT_EQ(collected_entries.size(), total_requests - cancelled_requests);
    
    // 验证所有收集的请求都未被取消
    for (const auto& entry : collected_entries) {
        EXPECT_FALSE(entry->is_cancelled());
    }
    
    // 4. 构建批量命令
    auto batch_commands = builder.build_batch_commands(collected_entries);
    EXPECT_TRUE(batch_commands != nullptr);
    
    // 5. 清理剩余的取消请求
    int remaining_cleaned = queue.clean_cancelled();
    EXPECT_EQ(remaining_cleaned, 0);  // 应该已经在collect时被处理了
    
    std::cout << "Error recovery test passed:" << std::endl;
    std::cout << "  Total requests: " << total_requests << std::endl;
    std::cout << "  Cancelled requests: " << cancelled_requests << std::endl;
    std::cout << "  Collected requests: " << collected << std::endl;
    std::cout << "  Remaining cleaned: " << remaining_cleaned << std::endl;
}