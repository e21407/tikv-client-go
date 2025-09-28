#include <cassert>
#include <memory>
#include "tikv/priority_queue.h"
#include "tikv/batch_commands_entry.h"

using namespace tikv;

extern void register_test(const std::string& name, std::function<bool()> test_func);

// 测试基本的push和pop操作
bool test_basic_operations() {
    PriorityQueue queue;
    
    // 测试空队列
    assert(queue.empty());
    assert(queue.size() == 0);
    assert(queue.highest_priority() == 0);
    
    // 添加一些条目
    auto entry1 = std::make_shared<BatchCommandsEntry>(1, nullptr, 5, "");
    auto entry2 = std::make_shared<BatchCommandsEntry>(2, nullptr, 10, "");
    auto entry3 = std::make_shared<BatchCommandsEntry>(3, nullptr, 3, "");
    
    queue.push(entry1);
    queue.push(entry2);
    queue.push(entry3);
    
    // 测试队列状态
    assert(!queue.empty());
    assert(queue.size() == 3);
    assert(queue.highest_priority() == 10); // entry2 有最高优先级
    
    return true;
}

// 测试优先级排序
bool test_priority_ordering() {
    PriorityQueue queue;
    
    // 按随机顺序添加不同优先级的条目
    auto entry1 = std::make_shared<BatchCommandsEntry>(1, nullptr, 1, "");
    auto entry2 = std::make_shared<BatchCommandsEntry>(2, nullptr, 5, "");
    auto entry3 = std::make_shared<BatchCommandsEntry>(3, nullptr, 3, "");
    auto entry4 = std::make_shared<BatchCommandsEntry>(4, nullptr, 7, "");
    
    queue.push(entry1); // 优先级 1
    queue.push(entry2); // 优先级 5  
    queue.push(entry3); // 优先级 3
    queue.push(entry4); // 优先级 7
    
    // 提取所有条目，应该按优先级降序排列
    auto extracted = queue.take(4);
    
    assert(extracted.size() == 4);
    assert(extracted[0]->priority() == 7); // entry4
    assert(extracted[1]->priority() == 5); // entry2
    assert(extracted[2]->priority() == 3); // entry3
    assert(extracted[3]->priority() == 1); // entry1
    
    // 队列应该为空
    assert(queue.empty());
    
    return true;
}

// 测试部分提取
bool test_partial_take() {
    PriorityQueue queue;
    
    // 添加5个条目
    for (int i = 1; i <= 5; ++i) {
        auto entry = std::make_shared<BatchCommandsEntry>(i, nullptr, i, "");
        queue.push(entry);
    }
    
    assert(queue.size() == 5);
    
    // 只提取3个
    auto extracted = queue.take(3);
    
    assert(extracted.size() == 3);
    assert(queue.size() == 2); // 剩余2个
    
    // 验证提取的是高优先级的
    assert(extracted[0]->priority() == 5);
    assert(extracted[1]->priority() == 4);
    assert(extracted[2]->priority() == 3);
    
    // 验证剩余的是低优先级的
    assert(queue.highest_priority() == 2);
    
    return true;
}

// 测试取消功能
bool test_cancelled_cleanup() {
    PriorityQueue queue;
    
    auto entry1 = std::make_shared<BatchCommandsEntry>(1, nullptr, 5, "");
    auto entry2 = std::make_shared<BatchCommandsEntry>(2, nullptr, 3, "");
    auto entry3 = std::make_shared<BatchCommandsEntry>(3, nullptr, 7, "");
    
    queue.push(entry1);
    queue.push(entry2);
    queue.push(entry3);
    
    assert(queue.size() == 3);
    
    // 取消中间的条目
    entry2->cancel();
    
    // 清理取消的条目
    queue.clean_cancelled();
    
    assert(queue.size() == 2);
    
    // 验证剩余的条目
    auto all_entries = queue.all();
    bool found_entry1 = false, found_entry3 = false;
    for (const auto& entry : all_entries) {
        if (entry->request_id() == 1) found_entry1 = true;
        if (entry->request_id() == 3) found_entry3 = true;
        assert(entry->request_id() != 2); // entry2 应该被移除
    }
    
    assert(found_entry1 && found_entry3);
    
    return true;
}

// 测试边界条件
bool test_edge_cases() {
    PriorityQueue queue;
    
    // 测试空队列的take操作
    auto empty_result = queue.take(5);
    assert(empty_result.empty());
    
    // 测试take数量为0
    auto entry = std::make_shared<BatchCommandsEntry>(1, nullptr, 5, "");
    queue.push(entry);
    
    auto zero_result = queue.take(0);
    assert(zero_result.empty());
    assert(queue.size() == 1); // 条目仍在队列中
    
    // 测试take数量大于队列大小
    auto large_result = queue.take(10);
    assert(large_result.size() == 1);
    assert(queue.empty());
    
    return true;
}

// 测试重置功能
bool test_reset() {
    PriorityQueue queue;
    
    // 添加一些条目
    for (int i = 1; i <= 3; ++i) {
        auto entry = std::make_shared<BatchCommandsEntry>(i, nullptr, i, "");
        queue.push(entry);
    }
    
    assert(queue.size() == 3);
    assert(!queue.empty());
    
    // 重置队列
    queue.reset();
    
    assert(queue.size() == 0);
    assert(queue.empty());
    assert(queue.highest_priority() == 0);
    
    return true;
}

// 注册所有优先级队列测试
void register_priority_queue_tests() {
    register_test("PriorityQueue基本操作", test_basic_operations);
    register_test("PriorityQueue优先级排序", test_priority_ordering);
    register_test("PriorityQueue部分提取", test_partial_take);
    register_test("PriorityQueue取消清理", test_cancelled_cleanup);
    register_test("PriorityQueue边界条件", test_edge_cases);
    register_test("PriorityQueue重置功能", test_reset);
}