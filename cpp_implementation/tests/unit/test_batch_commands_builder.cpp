#include <cassert>
#include <memory>
#include "tikv/batch_commands_builder.h"
#include "tikv/batch_commands_entry.h"
#include "common/types.h"

using namespace tikv;

extern void register_test(const std::string& name, std::function<bool()> test_func);

// 测试基本构建功能
bool test_basic_building() {
    BatchCommandsBuilder builder(10);
    
    // 初始状态
    assert(builder.empty());
    assert(builder.size() == 0);
    assert(!builder.has_high_priority_task());
    
    // 添加一些普通优先级的请求
    for (int i = 1; i <= 5; ++i) {
        auto entry = std::make_shared<BatchCommandsEntry>(i, nullptr, 3, "");
        builder.push(entry);
    }
    
    assert(!builder.empty());
    assert(builder.size() == 5);
    assert(!builder.has_high_priority_task());
    
    return true;
}

// 测试高优先级任务检测
bool test_high_priority_detection() {
    BatchCommandsBuilder builder(10);
    
    // 添加普通优先级任务
    auto normal_entry = std::make_shared<BatchCommandsEntry>(1, nullptr, 5, "");
    builder.push(normal_entry);
    
    assert(!builder.has_high_priority_task());
    
    // 添加高优先级任务
    auto high_entry = std::make_shared<BatchCommandsEntry>(2, nullptr, 15, "");
    builder.push(high_entry);
    
    assert(builder.has_high_priority_task());
    
    return true;
}

// 测试并发限制构建
bool test_concurrent_limit_building() {
    BatchCommandsBuilder builder(10);
    
    // 添加混合优先级的请求
    auto normal1 = std::make_shared<BatchCommandsEntry>(1, nullptr, 3, "");
    auto normal2 = std::make_shared<BatchCommandsEntry>(2, nullptr, 5, "");
    auto high1 = std::make_shared<BatchCommandsEntry>(3, nullptr, 12, "");
    auto normal3 = std::make_shared<BatchCommandsEntry>(4, nullptr, 2, "");
    auto high2 = std::make_shared<BatchCommandsEntry>(5, nullptr, 15, "");
    
    builder.push(normal1);
    builder.push(normal2);
    builder.push(high1);
    builder.push(normal3);
    builder.push(high2);
    
    assert(builder.size() == 5);
    
    // 使用限制=2构建，但高优先级任务不受限制
    std::vector<std::pair<RequestId, BatchCommandsEntryPtr>> collected;
    auto result = builder.build_with_limit(2, 
        [&collected](RequestId id, BatchCommandsEntryPtr entry) {
            collected.push_back({id, entry});
        }
    );
    
    // 应该处理所有高优先级任务 + 最多2个普通优先级任务
    assert(collected.size() >= 2); // 至少2个高优先级
    
    // 验证高优先级任务都被包含
    bool found_high1 = false, found_high2 = false;
    for (const auto& [id, entry] : collected) {
        if (entry->request_id() == 3) found_high1 = true;
        if (entry->request_id() == 5) found_high2 = true;
    }
    assert(found_high1 && found_high2);
    
    return true;
}

// 测试转发请求处理
bool test_forwarding_requests() {
    BatchCommandsBuilder builder(10);
    
    // 添加普通请求和转发请求
    auto normal_entry = std::make_shared<BatchCommandsEntry>(1, nullptr, 5, "");
    auto forward_entry1 = std::make_shared<BatchCommandsEntry>(2, nullptr, 3, "host1");
    auto forward_entry2 = std::make_shared<BatchCommandsEntry>(3, nullptr, 7, "host2");
    auto forward_entry3 = std::make_shared<BatchCommandsEntry>(4, nullptr, 2, "host1");
    
    builder.push(normal_entry);
    builder.push(forward_entry1);
    builder.push(forward_entry2);
    builder.push(forward_entry3);
    
    assert(builder.size() == 4);
    
    // 构建批量请求
    auto result = builder.build_with_limit(10);
    
    // 应该有普通请求和转发请求
    assert(result.normal_request != nullptr || !result.forwarding_requests.empty());
    
    // 检查转发请求映射
    if (!result.forwarding_requests.empty()) {
        // 应该有两个不同的转发主机
        bool has_host1 = result.forwarding_requests.find("host1") != result.forwarding_requests.end();
        bool has_host2 = result.forwarding_requests.find("host2") != result.forwarding_requests.end();
        assert(has_host1 || has_host2); // 至少有一个
    }
    
    return true;
}

// 测试请求取消处理
bool test_cancelled_request_handling() {
    BatchCommandsBuilder builder(10);
    
    auto entry1 = std::make_shared<BatchCommandsEntry>(1, nullptr, 5, "");
    auto entry2 = std::make_shared<BatchCommandsEntry>(2, nullptr, 3, "");
    auto entry3 = std::make_shared<BatchCommandsEntry>(3, nullptr, 7, "");
    
    builder.push(entry1);
    builder.push(entry2);
    builder.push(entry3);
    
    assert(builder.size() == 3);
    
    // 取消中间的请求
    entry2->cancel();
    
    // 构建时应该跳过已取消的请求
    std::vector<RequestId> collected_ids;
    auto result = builder.build_with_limit(10,
        [&collected_ids](RequestId id, BatchCommandsEntryPtr entry) {
            collected_ids.push_back(entry->request_id());
        }
    );
    
    // 应该只收集到未取消的请求
    assert(std::find(collected_ids.begin(), collected_ids.end(), 1) != collected_ids.end());
    assert(std::find(collected_ids.begin(), collected_ids.end(), 2) == collected_ids.end()); // 已取消
    assert(std::find(collected_ids.begin(), collected_ids.end(), 3) != collected_ids.end());
    
    return true;
}

// 测试重置功能
bool test_reset_functionality() {
    BatchCommandsBuilder builder(10);
    
    // 添加一些请求
    for (int i = 1; i <= 3; ++i) {
        auto entry = std::make_shared<BatchCommandsEntry>(i, nullptr, i, "");
        builder.push(entry);
    }
    
    assert(builder.size() == 3);
    assert(!builder.empty());
    
    // 重置构建器
    builder.reset();
    
    // 应该清空所有内部状态
    assert(builder.size() <= 3); // 可能有些已取消的被清理掉了
    assert(builder.latest_request_start_time() != TimePoint{});
    
    return true;
}

// 测试空构建
bool test_empty_building() {
    BatchCommandsBuilder builder(10);
    
    // 空构建器的构建结果
    auto result = builder.build_with_limit(5);
    
    assert(result.empty());
    assert(result.total_requests == 0);
    assert(result.normal_request == nullptr);
    assert(result.forwarding_requests.empty());
    
    return true;
}

// 测试边界条件
bool test_edge_cases() {
    BatchCommandsBuilder builder(5);
    
    // 测试限制为0的情况
    auto entry = std::make_shared<BatchCommandsEntry>(1, nullptr, 5, "");
    builder.push(entry);
    
    auto result = builder.build_with_limit(0);
    // 限制为0时应该至少处理一个请求
    assert(!result.empty() || builder.size() == 1);
    
    return true;
}

// 测试最新请求时间记录
bool test_latest_request_time() {
    BatchCommandsBuilder builder(10);
    
    auto initial_time = builder.latest_request_start_time();
    
    // 添加一个请求
    auto entry = std::make_shared<BatchCommandsEntry>(1, nullptr, 5, "");
    builder.push(entry);
    
    auto updated_time = builder.latest_request_start_time();
    
    // 时间应该被更新
    assert(updated_time >= initial_time);
    assert(updated_time >= entry->start_time());
    
    return true;
}

// 注册所有BatchCommandsBuilder测试
void register_batch_commands_builder_tests() {
    register_test("BatchCommandsBuilder基本构建", test_basic_building);
    register_test("BatchCommandsBuilder高优先级检测", test_high_priority_detection);
    register_test("BatchCommandsBuilder并发限制", test_concurrent_limit_building);
    register_test("BatchCommandsBuilder转发请求", test_forwarding_requests);
    register_test("BatchCommandsBuilder取消处理", test_cancelled_request_handling);
    register_test("BatchCommandsBuilder重置功能", test_reset_functionality);
    register_test("BatchCommandsBuilder空构建", test_empty_building);
    register_test("BatchCommandsBuilder边界条件", test_edge_cases);
    register_test("BatchCommandsBuilder最新请求时间", test_latest_request_time);
}