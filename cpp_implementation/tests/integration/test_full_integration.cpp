#include <cassert>
#include <memory>
#include <vector>
#include <thread>
#include <chrono>
#include <atomic>
#include <future>
#include "tikv/batch_connection.h"
#include "tikv/batch_commands_entry.h"
#include "tikv/priority_queue.h"
#include "tikv/batch_commands_builder.h"
#include "common/types.h"
#include "common/utils.h"

using namespace tikv;

extern void register_test(const std::string& name, std::function<bool()> test_func);

// 模拟的BatchCommandsClient用于测试
class MockBatchCommandsClient : public BatchCommandsClient {
public:
    MockBatchCommandsClient(const std::string& target_address, const Config& config)
        : BatchCommandsClient(target_address, config) {}
    
    // 重写发送方法以进行模拟
    void send(const std::string& forwarded_host, 
              std::shared_ptr<tikvpb::BatchCommandsRequest> request) override {
        sent_requests_count_.fetch_add(1);
        
        // 模拟异步响应
        std::thread([this, request]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            
            // 模拟响应处理
            // TODO: 在真实实现中会处理真实的响应
            
        }).detach();
    }
    
    int64_t available_capacity() const override {
        return 100; // 模拟充足的容量
    }
    
    bool try_lock_for_send() override {
        return true; // 总是可以发送
    }
    
    void unlock_for_send() override {
        // 模拟解锁
    }
    
    std::atomic<int> sent_requests_count_{0};
};

// 测试完整的批量处理流程
bool test_complete_batch_flow() {
    Config config;
    config.max_batch_size = 10;
    config.batch_wait_size = 5;
    config.max_batch_wait_time = std::chrono::milliseconds(50);
    config.connection_count = 2;
    
    // 注意：这里只是测试核心逻辑，不创建真实的BatchConnection
    // 因为那需要真实的TiKV服务器
    
    PriorityQueue queue;
    BatchCommandsBuilder builder(config.max_batch_size);
    
    // 模拟多个并发客户端发送请求
    const int num_clients = 5;
    const int requests_per_client = 20;
    std::atomic<int> completed_requests{0};
    
    std::vector<std::thread> client_threads;
    
    for (int client_id = 0; client_id < num_clients; ++client_id) {
        client_threads.emplace_back([&, client_id]() {
            for (int req_id = 0; req_id < requests_per_client; ++req_id) {
                auto entry = std::make_shared<BatchCommandsEntry>(
                    client_id * requests_per_client + req_id + 1,
                    nullptr,
                    req_id % 10, // 优先级0-9
                    (req_id % 3 == 0) ? "forward-host" : ""
                );
                
                queue.push(entry);
                
                // 模拟客户端请求间隔
                std::this_thread::sleep_for(std::chrono::microseconds(100));
            }
        });
    }
    
    // 批量处理线程
    std::thread batch_processor([&]() {
        while (completed_requests.load() < num_clients * requests_per_client) {
            if (!queue.empty()) {
                // 取出一批请求
                auto batch = queue.take(config.batch_wait_size);
                
                if (!batch.empty()) {
                    // 添加到构建器
                    for (auto& entry : batch) {
                        builder.push(entry);
                    }
                    
                    // 构建批量请求
                    int batch_size = 0;
                    auto result = builder.build_with_limit(config.max_batch_size,
                        [&batch_size](RequestId id, BatchCommandsEntryPtr entry) {
                            batch_size++;
                            entry->record_send_time();
                            
                            // 模拟处理完成
                            std::this_thread::sleep_for(std::chrono::microseconds(50));
                            entry->record_recv_time();
                        }
                    );
                    
                    completed_requests.fetch_add(batch_size);
                    builder.reset();
                }
            } else {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }
    });
    
    // 等待所有线程完成
    for (auto& thread : client_threads) {
        thread.join();
    }
    batch_processor.join();
    
    assert(completed_requests.load() == num_clients * requests_per_client);
    assert(queue.empty());
    
    return true;
}

// 测试高优先级任务的端到端处理
bool test_high_priority_end_to_end() {
    PriorityQueue queue;
    BatchCommandsBuilder builder(10);
    
    // 添加混合优先级请求
    std::vector<std::pair<RequestId, Priority>> requests = {
        {1, 3},   // 普通
        {2, 15},  // 高优先级
        {3, 5},   // 普通
        {4, 12},  // 高优先级
        {5, 2},   // 普通
        {6, 20},  // 高优先级
    };
    
    for (auto& [id, priority] : requests) {
        auto entry = std::make_shared<BatchCommandsEntry>(id, nullptr, priority, "");
        queue.push(entry);
    }
    
    // 取出所有请求
    auto all_entries = queue.take(10);
    for (auto& entry : all_entries) {
        builder.push(entry);
    }
    
    // 用很小的并发限制来测试高优先级绕过
    std::vector<Priority> processed_priorities;
    auto result = builder.build_with_limit(1, // 只允许1个普通优先级请求
        [&processed_priorities](RequestId id, BatchCommandsEntryPtr entry) {
            processed_priorities.push_back(entry->priority());
        }
    );
    
    // 验证所有高优先级任务都被处理（不受并发限制）
    int high_priority_processed = 0;
    for (Priority p : processed_priorities) {
        if (p >= HIGH_PRIORITY_THRESHOLD) {
            high_priority_processed++;
        }
    }
    
    assert(high_priority_processed == 3); // 应该处理了所有3个高优先级任务
    
    return true;
}

// 测试转发请求的完整流程
bool test_forwarding_end_to_end() {
    BatchCommandsBuilder builder(20);
    
    // 创建不同类型的请求
    struct RequestInfo {
        RequestId id;
        std::string host;
        Priority priority;
    };
    
    std::vector<RequestInfo> test_requests = {
        {1, "", 5},           // 普通请求
        {2, "host1", 3},      // 转发到host1
        {3, "", 7},           // 普通请求  
        {4, "host2", 4},      // 转发到host2
        {5, "host1", 2},      // 转发到host1
        {6, "", 6},           // 普通请求
        {7, "host3", 8},      // 转发到host3
        {8, "host1", 1},      // 转发到host1
    };
    
    // 模拟请求到达
    for (auto& req_info : test_requests) {
        auto entry = std::make_shared<BatchCommandsEntry>(
            req_info.id, nullptr, req_info.priority, req_info.host);
        builder.push(entry);
    }
    
    // 构建批量请求
    std::map<std::string, int> host_request_counts;
    auto result = builder.build_with_limit(100,
        [&host_request_counts](RequestId id, BatchCommandsEntryPtr entry) {
            host_request_counts[entry->forwarded_host()]++;
        }
    );
    
    // 验证请求分组
    assert(host_request_counts[""] >= 3);      // 普通请求
    assert(host_request_counts["host1"] == 3); // host1的请求
    assert(host_request_counts["host2"] == 1); // host2的请求
    assert(host_request_counts["host3"] == 1); // host3的请求
    
    // 验证BatchResult结构
    assert(!result.empty());
    assert(result.total_requests == 8);
    
    return true;
}

// 测试批量大小限制的端到端处理
bool test_batch_size_limits() {
    BatchCommandsBuilder builder(5); // 小的最大批量大小
    
    // 添加超过限制的请求数量
    for (int i = 1; i <= 10; ++i) {
        auto entry = std::make_shared<BatchCommandsEntry>(i, nullptr, i % 5, "");
        builder.push(entry);
    }
    
    assert(builder.size() == 10);
    
    // 第一次构建
    int first_batch_size = 0;
    auto result1 = builder.build_with_limit(100,
        [&first_batch_size](RequestId id, BatchCommandsEntryPtr entry) {
            first_batch_size++;
        }
    );
    
    // 应该处理最多5个请求（受最大批量大小限制）
    assert(first_batch_size <= 5);
    assert(builder.size() == 10 - first_batch_size);
    
    // 第二次构建处理剩余的
    int second_batch_size = 0;
    builder.reset(); // 重置但保留未处理的请求
    auto result2 = builder.build_with_limit(100,
        [&second_batch_size](RequestId id, BatchCommandsEntryPtr entry) {
            second_batch_size++;
        }
    );
    
    assert(first_batch_size + second_batch_size <= 10);
    
    return true;
}

// 测试请求取消的端到端处理
bool test_cancellation_end_to_end() {
    PriorityQueue queue;
    BatchCommandsBuilder builder(10);
    
    std::vector<BatchCommandsEntryPtr> entries;
    
    // 创建多个请求
    for (int i = 1; i <= 8; ++i) {
        auto entry = std::make_shared<BatchCommandsEntry>(i, nullptr, i, "");
        entries.push_back(entry);
        queue.push(entry);
    }
    
    // 取消其中一些请求
    entries[1]->cancel(); // ID=2
    entries[4]->cancel(); // ID=5
    entries[6]->cancel(); // ID=7
    
    // 从队列取出并构建
    auto batch = queue.take(10);
    for (auto& entry : batch) {
        builder.push(entry);
    }
    
    // 构建时应该跳过已取消的请求
    std::vector<RequestId> processed_ids;
    auto result = builder.build_with_limit(100,
        [&processed_ids](RequestId id, BatchCommandsEntryPtr entry) {
            processed_ids.push_back(entry->request_id());
        }
    );
    
    // 验证取消的请求没有被处理
    assert(std::find(processed_ids.begin(), processed_ids.end(), 2) == processed_ids.end());
    assert(std::find(processed_ids.begin(), processed_ids.end(), 5) == processed_ids.end());
    assert(std::find(processed_ids.begin(), processed_ids.end(), 7) == processed_ids.end());
    
    // 验证其他请求被正常处理
    assert(std::find(processed_ids.begin(), processed_ids.end(), 1) != processed_ids.end());
    assert(std::find(processed_ids.begin(), processed_ids.end(), 3) != processed_ids.end());
    assert(std::find(processed_ids.begin(), processed_ids.end(), 4) != processed_ids.end());
    
    return true;
}

// 测试延迟记录的端到端流程
bool test_latency_tracking_end_to_end() {
    PriorityQueue queue;
    BatchCommandsBuilder builder(5);
    
    std::vector<BatchCommandsEntryPtr> entries;
    
    // 创建请求并记录开始时间
    for (int i = 1; i <= 5; ++i) {
        auto entry = std::make_shared<BatchCommandsEntry>(i, nullptr, i, "");
        entries.push_back(entry);
        queue.push(entry);
        
        // 模拟请求间隔
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
    
    // 处理请求并记录时间
    auto batch = queue.take(5);
    for (auto& entry : batch) {
        builder.push(entry);
    }
    
    // 模拟批量发送过程
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    
    auto result = builder.build_with_limit(100,
        [](RequestId id, BatchCommandsEntryPtr entry) {
            entry->record_send_time();
            
            // 模拟网络延迟
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            entry->record_recv_time();
        }
    );
    
    // 验证所有请求都有合理的延迟记录
    for (auto& entry : entries) {
        auto send_latency = entry->get_send_latency();
        auto recv_latency = entry->get_recv_latency();
        auto total_latency = entry->get_total_latency();
        
        assert(send_latency.count() > 0);
        assert(recv_latency.count() > 0);
        assert(total_latency.count() > send_latency.count());
        assert(total_latency.count() > recv_latency.count());
    }
    
    return true;
}

// 注册完整集成测试
void register_full_integration_tests() {
    register_test("完整批量处理流程", test_complete_batch_flow);
    register_test("高优先级端到端处理", test_high_priority_end_to_end);
    register_test("转发请求端到端流程", test_forwarding_end_to_end);
    register_test("批量大小限制处理", test_batch_size_limits);
    register_test("请求取消端到端处理", test_cancellation_end_to_end);
    register_test("延迟跟踪端到端流程", test_latency_tracking_end_to_end);
}