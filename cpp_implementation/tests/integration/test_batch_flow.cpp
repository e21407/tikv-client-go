#include <cassert>
#include <memory>
#include <vector>
#include <thread>
#include <chrono>
#include "tikv/priority_queue.h"
#include "tikv/batch_commands_entry.h"
#include "tikv/batch_commands_builder.h"
#include "common/types.h"
#include "common/utils.h"

using namespace tikv;

extern void register_test(const std::string& name, std::function<bool()> test_func);

// 测试完整的批量处理流程
bool test_end_to_end_batch_flow() {
    // 创建组件
    PriorityQueue queue;
    BatchCommandsBuilder builder(10);
    
    std::vector<BatchCommandsEntryPtr> entries;
    
    // 模拟多个客户端请求
    for (int i = 1; i <= 15; ++i) {
        uint64_t priority = (i % 5); // 0-4的优先级
        std::string forwarded_host = (i % 3 == 0) ? "forward-host" : "";
        
        auto entry = std::make_shared<BatchCommandsEntry>(
            i,
            nullptr,
            priority,
            forwarded_host
        );
        
        entries.push_back(entry);
        queue.push(entry);
    }
    
    assert(queue.size() == 15);
    
    // 模拟批量处理循环
    int total_processed = 0;
    while (!queue.empty()) {
        // 从队列中取出一批请求
        auto batch = queue.take(5);
        
        // 添加到构建器
        for (auto& entry : batch) {
            builder.push(entry);
        }
        
        // 构建批量请求
        int batch_processed = 0;
        auto result = builder.build_with_limit(10,
            [&batch_processed](RequestId id, BatchCommandsEntryPtr entry) {
                batch_processed++;
                // 模拟发送
                entry->record_send_time();
            }
        );
        
        // 模拟网络延迟
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        
        // 模拟响应处理
        // (在真实实现中，这里会有响应分发逻辑)
        
        total_processed += batch_processed;
        builder.reset();
    }
    
    assert(total_processed > 0);
    assert(queue.empty());
    
    return true;
}

// 测试优先级处理流程
bool test_priority_handling_flow() {
    PriorityQueue queue;
    BatchCommandsBuilder builder(8);
    
    // 添加混合优先级的请求
    std::vector<std::pair<RequestId, Priority>> test_requests = {
        {1, 2},   // 普通
        {2, 15},  // 高优先级
        {3, 3},   // 普通
        {4, 12},  // 高优先级
        {5, 1},   // 普通
        {6, 20},  // 高优先级
        {7, 4},   // 普通
    };
    
    for (const auto& [id, priority] : test_requests) {
        auto entry = std::make_shared<BatchCommandsEntry>(id, nullptr, priority, "");
        queue.push(entry);
    }
    
    // 提取和构建
    auto batch = queue.take(7);
    for (auto& entry : batch) {
        builder.push(entry);
    }
    
    assert(builder.has_high_priority_task());
    
    // 使用低并发限制构建
    std::vector<Priority> processed_priorities;
    auto result = builder.build_with_limit(2,
        [&processed_priorities](RequestId id, BatchCommandsEntryPtr entry) {
            processed_priorities.push_back(entry->priority());
        }
    );
    
    // 验证所有高优先级任务都被处理了
    int high_priority_count = 0;
    for (Priority p : processed_priorities) {
        if (p >= HIGH_PRIORITY_THRESHOLD) {
            high_priority_count++;
        }
    }
    
    assert(high_priority_count >= 3); // 应该处理了所有3个高优先级任务
    
    return true;
}

// 测试转发请求分离流程
bool test_forwarding_separation_flow() {
    BatchCommandsBuilder builder(10);
    
    // 创建混合的普通和转发请求
    struct TestRequest {
        RequestId id;
        std::string host;
        Priority priority;
    };
    
    std::vector<TestRequest> test_requests = {
        {1, "", 5},           // 普通请求
        {2, "host1", 3},      // 转发到host1
        {3, "", 7},           // 普通请求
        {4, "host2", 4},      // 转发到host2
        {5, "host1", 2},      // 转发到host1
        {6, "", 6},           // 普通请求
    };
    
    for (const auto& req : test_requests) {
        auto entry = std::make_shared<BatchCommandsEntry>(req.id, nullptr, req.priority, req.host);
        builder.push(entry);
    }
    
    // 构建批量请求
    auto result = builder.build_with_limit(10);
    
    // 验证结果结构
    assert(!result.empty());
    
    // 应该有普通请求（空主机的请求）
    bool has_normal = (result.normal_request != nullptr);
    
    // 应该有转发请求
    bool has_forwarding = !result.forwarding_requests.empty();
    
    // 至少应该有一种类型的请求
    assert(has_normal || has_forwarding);
    
    // 如果有转发请求，检查主机分组
    if (has_forwarding) {
        // 最多应该有2个不同的转发主机
        assert(result.forwarding_requests.size() <= 2);
    }
    
    return true;
}

// 测试并发安全的批量处理
bool test_concurrent_batch_processing() {
    PriorityQueue shared_queue;
    std::mutex queue_mutex;
    
    const int num_producers = 3;
    const int requests_per_producer = 10;
    
    std::vector<std::thread> producers;
    
    // 启动生产者线程
    for (int p = 0; p < num_producers; ++p) {
        producers.emplace_back([&shared_queue, &queue_mutex, p, requests_per_producer]() {
            for (int i = 0; i < requests_per_producer; ++i) {
                auto entry = std::make_shared<BatchCommandsEntry>(
                    p * requests_per_producer + i + 1,
                    nullptr,
                    i % 10, // 0-9的优先级
                    ""
                );
                
                {
                    std::lock_guard<std::mutex> lock(queue_mutex);
                    shared_queue.push(entry);
                }
                
                // 短暂延迟模拟真实场景
                std::this_thread::sleep_for(std::chrono::microseconds(100));
            }
        });
    }
    
    // 消费者线程
    int total_processed = 0;
    std::thread consumer([&shared_queue, &queue_mutex, &total_processed]() {
        BatchCommandsBuilder builder(8);
        
        while (total_processed < num_producers * requests_per_producer) {
            std::vector<BatchCommandsEntryPtr> batch;
            
            // 从队列中取出一批
            {
                std::lock_guard<std::mutex> lock(queue_mutex);
                if (!shared_queue.empty()) {
                    batch = shared_queue.take(5);
                }
            }
            
            if (!batch.empty()) {
                // 处理这批请求
                for (auto& entry : batch) {
                    builder.push(entry);
                }
                
                int batch_count = 0;
                builder.build_with_limit(10,
                    [&batch_count](RequestId id, BatchCommandsEntryPtr entry) {
                        batch_count++;
                    }
                );
                
                total_processed += batch_count;
                builder.reset();
            } else {
                // 短暂等待
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }
    });
    
    // 等待所有线程完成
    for (auto& producer : producers) {
        producer.join();
    }
    consumer.join();
    
    assert(total_processed == num_producers * requests_per_producer);
    
    return true;
}

// 测试错误处理流程
bool test_error_handling_flow() {
    BatchCommandsBuilder builder(5);
    
    // 添加一些请求
    std::vector<BatchCommandsEntryPtr> entries;
    for (int i = 1; i <= 4; ++i) {
        auto entry = std::make_shared<BatchCommandsEntry>(i, nullptr, i, "");
        entries.push_back(entry);
        builder.push(entry);
    }
    
    assert(builder.size() == 4);
    
    // 模拟错误情况 - 取消所有请求
    std::runtime_error test_error("模拟网络错误");
    builder.cancel_all(test_error);
    
    // 验证所有请求都被标记为取消
    for (auto& entry : entries) {
        assert(entry->is_cancelled());
    }
    
    return true;
}

// 注册所有集成测试
void register_batch_flow_tests() {
    register_test("端到端批量处理流程", test_end_to_end_batch_flow);
    register_test("优先级处理流程", test_priority_handling_flow);
    register_test("转发请求分离流程", test_forwarding_separation_flow);
    register_test("并发批量处理", test_concurrent_batch_processing);
    register_test("错误处理流程", test_error_handling_flow);
}