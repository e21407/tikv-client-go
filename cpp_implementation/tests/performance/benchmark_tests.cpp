#include <gtest/gtest.h>
#include <chrono>
#include <thread>
#include <vector>
#include <atomic>
#include <memory>
#include <random>
#include "tikv/priority_queue.h"
#include "tikv/batch_commands_entry.h"
#include "tikv/batch_commands_builder.h"
#include "common/types.h"

class BenchmarkTest : public ::testing::Test {
protected:
    void SetUp() override {
        config = std::make_shared<Config>();
        config->max_batch_size = 1000;
        config->batch_wait_size = 16;
        config->batch_wait_timeout_ms = 10;
        config->overload_threshold = 32;
        config->enable_priority_queue = true;
    }

    std::shared_ptr<Config> config;
};

// 优先级队列性能基准测试
TEST_F(BenchmarkTest, PriorityQueueThroughput) {
    PriorityQueue queue(config);
    const int num_operations = 100000;
    
    // 测量入队性能
    auto start = std::chrono::high_resolution_clock::now();
    
    for (int i = 0; i < num_operations; ++i) {
        auto entry = std::make_shared<BatchCommandsEntry>(
            std::make_shared<tikvrpc::Request>(),
            CommandPriority::Normal,
            false
        );
        queue.push(entry);
    }
    
    auto mid = std::chrono::high_resolution_clock::now();
    
    // 测量出队性能
    std::vector<std::shared_ptr<BatchCommandsEntry>> entries;
    int count = 0;
    while (count < num_operations) {
        auto entry = queue.take(std::chrono::milliseconds(1));
        if (entry) {
            entries.push_back(entry);
            count++;
        }
    }
    
    auto end = std::chrono::high_resolution_clock::now();
    
    auto enqueue_duration = std::chrono::duration_cast<std::chrono::microseconds>(mid - start);
    auto dequeue_duration = std::chrono::duration_cast<std::chrono::microseconds>(end - mid);
    
    double enqueue_throughput = (double)num_operations / enqueue_duration.count() * 1000000;
    double dequeue_throughput = (double)num_operations / dequeue_duration.count() * 1000000;
    
    std::cout << "Priority Queue Performance:" << std::endl;
    std::cout << "  Enqueue throughput: " << enqueue_throughput << " ops/sec" << std::endl;
    std::cout << "  Dequeue throughput: " << dequeue_throughput << " ops/sec" << std::endl;
    
    // 基准：期望每秒处理至少50万次操作
    EXPECT_GT(enqueue_throughput, 500000);
    EXPECT_GT(dequeue_throughput, 500000);
}

// 批量构建器性能基准测试
TEST_F(BenchmarkTest, BatchBuilderThroughput) {
    PriorityQueue queue(config);
    BatchCommandsBuilder builder(config);
    
    const int num_batches = 1000;
    const int entries_per_batch = 100;
    
    // 准备测试数据
    for (int i = 0; i < num_batches * entries_per_batch; ++i) {
        auto entry = std::make_shared<BatchCommandsEntry>(
            std::make_shared<tikvrpc::Request>(),
            CommandPriority::Normal,
            false
        );
        queue.push(entry);
    }
    
    auto start = std::chrono::high_resolution_clock::now();
    
    int batches_built = 0;
    while (batches_built < num_batches) {
        std::vector<std::shared_ptr<BatchCommandsEntry>> entries;
        int collected = builder.collect_requests(queue, entries, entries_per_batch);
        
        if (collected > 0) {
            auto batch_commands = builder.build_batch_commands(entries);
            batches_built++;
        }
    }
    
    auto end = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);
    
    double batch_throughput = (double)num_batches / duration.count() * 1000000;
    double request_throughput = (double)(num_batches * entries_per_batch) / duration.count() * 1000000;
    
    std::cout << "Batch Builder Performance:" << std::endl;
    std::cout << "  Batch throughput: " << batch_throughput << " batches/sec" << std::endl;
    std::cout << "  Request throughput: " << request_throughput << " requests/sec" << std::endl;
    
    // 基准：期望每秒处理至少1000个批次
    EXPECT_GT(batch_throughput, 1000);
    EXPECT_GT(request_throughput, 100000);
}

// 并发性能基准测试
TEST_F(BenchmarkTest, ConcurrentThroughput) {
    PriorityQueue queue(config);
    const int num_threads = 8;
    const int operations_per_thread = 10000;
    
    std::atomic<int> completed_operations(0);
    std::vector<std::thread> threads;
    
    auto start = std::chrono::high_resolution_clock::now();
    
    // 启动生产者线程
    for (int t = 0; t < num_threads / 2; ++t) {
        threads.emplace_back([&queue, operations_per_thread, &completed_operations]() {
            std::random_device rd;
            std::mt19937 gen(rd());
            std::uniform_int_distribution<> priority_dist(0, 2);
            
            for (int i = 0; i < operations_per_thread; ++i) {
                auto priority = static_cast<CommandPriority>(priority_dist(gen));
                auto entry = std::make_shared<BatchCommandsEntry>(
                    std::make_shared<tikvrpc::Request>(),
                    priority,
                    false
                );
                queue.push(entry);
                completed_operations.fetch_add(1);
            }
        });
    }
    
    // 启动消费者线程
    for (int t = 0; t < num_threads / 2; ++t) {
        threads.emplace_back([&queue, operations_per_thread, &completed_operations]() {
            int consumed = 0;
            while (consumed < operations_per_thread) {
                auto entry = queue.take(std::chrono::milliseconds(1));
                if (entry) {
                    consumed++;
                    completed_operations.fetch_add(1);
                }
            }
        });
    }
    
    // 等待所有线程完成
    for (auto& thread : threads) {
        thread.join();
    }
    
    auto end = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);
    
    double throughput = (double)completed_operations.load() / duration.count() * 1000000;
    
    std::cout << "Concurrent Performance:" << std::endl;
    std::cout << "  Threads: " << num_threads << std::endl;
    std::cout << "  Total operations: " << completed_operations.load() << std::endl;
    std::cout << "  Throughput: " << throughput << " ops/sec" << std::endl;
    
    // 基准：期望并发吞吐量至少达到单线程的70%
    EXPECT_GT(throughput, 350000);
}

// 延迟基准测试
TEST_F(BenchmarkTest, LatencyBenchmark) {
    PriorityQueue queue(config);
    const int num_samples = 10000;
    
    std::vector<std::chrono::nanoseconds> latencies;
    latencies.reserve(num_samples);
    
    for (int i = 0; i < num_samples; ++i) {
        auto entry = std::make_shared<BatchCommandsEntry>(
            std::make_shared<tikvrpc::Request>(),
            CommandPriority::Normal,
            false
        );
        
        auto start = std::chrono::high_resolution_clock::now();
        queue.push(entry);
        auto pushed_entry = queue.take(std::chrono::milliseconds(10));
        auto end = std::chrono::high_resolution_clock::now();
        
        ASSERT_TRUE(pushed_entry != nullptr);
        latencies.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(end - start));
    }
    
    // 计算延迟统计
    std::sort(latencies.begin(), latencies.end());
    
    auto min_latency = latencies[0];
    auto max_latency = latencies[num_samples - 1];
    auto p50_latency = latencies[num_samples / 2];
    auto p95_latency = latencies[num_samples * 95 / 100];
    auto p99_latency = latencies[num_samples * 99 / 100];
    
    // 计算平均延迟
    auto total_latency = std::chrono::nanoseconds(0);
    for (const auto& latency : latencies) {
        total_latency += latency;
    }
    auto avg_latency = total_latency / num_samples;
    
    std::cout << "Latency Statistics (nanoseconds):" << std::endl;
    std::cout << "  Min: " << min_latency.count() << " ns" << std::endl;
    std::cout << "  Avg: " << avg_latency.count() << " ns" << std::endl;
    std::cout << "  P50: " << p50_latency.count() << " ns" << std::endl;
    std::cout << "  P95: " << p95_latency.count() << " ns" << std::endl;
    std::cout << "  P99: " << p99_latency.count() << " ns" << std::endl;
    std::cout << "  Max: " << max_latency.count() << " ns" << std::endl;
    
    // 基准：期望P95延迟小于100微秒
    EXPECT_LT(p95_latency.count(), 100000);
    // 基准：期望平均延迟小于10微秒
    EXPECT_LT(avg_latency.count(), 10000);
}

// 内存使用基准测试
TEST_F(BenchmarkTest, MemoryUsageBenchmark) {
    PriorityQueue queue(config);
    const int num_entries = 100000;
    
    // 测量内存使用情况
    size_t estimated_memory = 0;
    
    for (int i = 0; i < num_entries; ++i) {
        auto entry = std::make_shared<BatchCommandsEntry>(
            std::make_shared<tikvrpc::Request>(),
            CommandPriority::Normal,
            false
        );
        queue.push(entry);
        
        // 估算每个条目的内存使用（粗略估计）
        estimated_memory += sizeof(BatchCommandsEntry) + sizeof(tikvrpc::Request);
    }
    
    // 计算每个条目的平均内存使用
    double memory_per_entry = (double)estimated_memory / num_entries;
    
    std::cout << "Memory Usage:" << std::endl;
    std::cout << "  Total entries: " << num_entries << std::endl;
    std::cout << "  Estimated memory: " << estimated_memory / 1024 << " KB" << std::endl;
    std::cout << "  Memory per entry: " << memory_per_entry << " bytes" << std::endl;
    
    // 基准：期望每个条目的内存使用小于1KB
    EXPECT_LT(memory_per_entry, 1024);
    
    // 清理队列
    int cleaned = 0;
    while (cleaned < num_entries) {
        auto entry = queue.take(std::chrono::milliseconds(1));
        if (entry) {
            cleaned++;
        }
    }
    
    std::cout << "  Cleaned entries: " << cleaned << std::endl;
    EXPECT_EQ(cleaned, num_entries);
}

// 批量大小优化基准测试
TEST_F(BenchmarkTest, BatchSizeOptimizationBenchmark) {
    const std::vector<int> batch_sizes = {1, 8, 16, 32, 64, 128, 256, 512, 1000};
    const int num_requests = 10000;
    
    std::cout << "Batch Size Optimization Results:" << std::endl;
    
    for (int batch_size : batch_sizes) {
        auto test_config = std::make_shared<Config>(*config);
        test_config->max_batch_size = batch_size;
        test_config->batch_wait_size = std::min(batch_size, 16);
        
        PriorityQueue queue(test_config);
        BatchCommandsBuilder builder(test_config);
        
        // 准备测试数据
        for (int i = 0; i < num_requests; ++i) {
            auto entry = std::make_shared<BatchCommandsEntry>(
                std::make_shared<tikvrpc::Request>(),
                CommandPriority::Normal,
                false
            );
            queue.push(entry);
        }
        
        auto start = std::chrono::high_resolution_clock::now();
        
        int batches_created = 0;
        int requests_processed = 0;
        
        while (requests_processed < num_requests) {
            std::vector<std::shared_ptr<BatchCommandsEntry>> entries;
            int collected = builder.collect_requests(queue, entries, batch_size);
            
            if (collected > 0) {
                auto batch_commands = builder.build_batch_commands(entries);
                batches_created++;
                requests_processed += collected;
            }
        }
        
        auto end = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);
        
        double throughput = (double)requests_processed / duration.count() * 1000000;
        double avg_batch_size = (double)requests_processed / batches_created;
        
        std::cout << "  Batch size " << batch_size 
                  << ": " << throughput << " req/sec"
                  << ", " << batches_created << " batches"
                  << ", avg size " << avg_batch_size << std::endl;
    }
}