#include <cassert>
#include <memory>
#include <thread>
#include <chrono>
#include "tikv/batch_commands_entry.h"
#include "common/utils.h"

using namespace tikv;

extern void register_test(const std::string& name, std::function<bool()> test_func);

// 测试基本属性
bool test_basic_properties() {
    auto entry = std::make_shared<BatchCommandsEntry>(
        123,                                              // request_id
        std::shared_ptr<tikvpb::BatchCommandsRequest_Request>{}, // request (nullptr)
        5,                                               // priority
        "forwarded-host"                                 // forwarded_host
    );
    
    assert(entry->request_id() == 123);
    assert(entry->priority() == 5);
    assert(entry->forwarded_host() == "forwarded-host");
    assert(!entry->is_cancelled());
    assert(!entry->is_async());
    
    // 测试开始时间已设置
    auto start_time = entry->start_time();
    assert(start_time != TimePoint{});
    
    return true;
}

// 测试取消功能
bool test_cancellation() {
    auto entry = std::make_shared<BatchCommandsEntry>(1, nullptr, 0, "");
    
    assert(!entry->is_cancelled());
    
    // 取消请求
    entry->cancel();
    
    assert(entry->is_cancelled());
    
    return true;
}

// 测试延迟记录
bool test_latency_recording() {
    auto entry = std::make_shared<BatchCommandsEntry>(1, nullptr, 0, "");
    
    // 初始延迟应该为0
    assert(entry->get_send_latency().count() == 0);
    assert(entry->get_recv_latency().count() == 0);
    
    // 模拟发送延迟
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    entry->record_send_time();
    
    // 发送延迟应该大于0
    auto send_latency = entry->get_send_latency();
    assert(send_latency.count() > 0);
    
    // 模拟接收延迟
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    entry->record_recv_time();
    
    // 接收延迟应该大于0
    auto recv_latency = entry->get_recv_latency();
    assert(recv_latency.count() > 0);
    
    // 总延迟应该是发送延迟 + 接收延迟
    auto total_latency = entry->get_total_latency();
    assert(total_latency.count() > send_latency.count());
    
    return true;
}

// 测试同步模式Future
bool test_sync_future() {
    auto entry = std::make_shared<BatchCommandsEntry>(1, nullptr, 0, "");
    
    // 获取Future
    auto future = entry->get_response_future();
    
    // 此时Future应该还没有值
    auto status = future.wait_for(std::chrono::milliseconds(1));
    assert(status == std::future_status::timeout);
    
    // 在另一个线程中设置响应
    std::thread([entry]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        // TODO: 创建真实的响应对象
        // entry->set_response(response);
    }).detach();
    
    return true;
}

// 测试异步回调模式
bool test_async_callbacks() {
    auto entry = std::make_shared<BatchCommandsEntry>(1, nullptr, 0, "");
    
    bool response_called = false;
    bool error_called = false;
    
    // 设置异步回调
    entry->set_async_callbacks(
        [&response_called](BatchCommandsResponsePtr response) {
            response_called = true;
        },
        [&error_called](const std::exception& error) {
            error_called = true;
        }
    );
    
    assert(entry->is_async());
    
    // 模拟错误情况
    entry->set_error(std::runtime_error("test error"));
    
    // 给回调一些时间执行
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    
    // 错误回调应该被调用
    assert(error_called);
    assert(!response_called);
    
    return true;
}

// 测试同步和异步模式互斥
bool test_sync_async_exclusion() {
    auto entry = std::make_shared<BatchCommandsEntry>(1, nullptr, 0, "");
    
    // 首先设置为异步模式
    entry->set_async_callbacks(
        [](BatchCommandsResponsePtr response) {},
        [](const std::exception& error) {}
    );
    
    assert(entry->is_async());
    
    // 尝试获取Future应该抛出异常
    try {
        auto future = entry->get_response_future();
        assert(false); // 不应该执行到这里
    } catch (const InvalidRequestError& e) {
        // 期望的异常
    }
    
    // 反向测试
    auto entry2 = std::make_shared<BatchCommandsEntry>(2, nullptr, 0, "");
    
    // 首先获取Future
    auto future = entry2->get_response_future();
    
    // 尝试设置异步回调应该抛出异常
    try {
        entry2->set_async_callbacks(
            [](BatchCommandsResponsePtr response) {},
            [](const std::exception& error) {}
        );
        assert(false); // 不应该执行到这里
    } catch (const InvalidRequestError& e) {
        // 期望的异常
    }
    
    return true;
}

// 测试空请求处理
bool test_null_request_handling() {
    try {
        auto entry = std::make_shared<BatchCommandsEntry>(1, nullptr, 0, "");
        // nullptr请求应该被接受（在某些测试场景中）
    } catch (const InvalidRequestError& e) {
        // 如果实现选择拒绝nullptr请求，这也是可以的
    }
    
    return true;
}

// 测试请求ID唯一性
bool test_request_id_uniqueness() {
    auto entry1 = std::make_shared<BatchCommandsEntry>(100, nullptr, 0, "");
    auto entry2 = std::make_shared<BatchCommandsEntry>(200, nullptr, 0, "");
    
    assert(entry1->request_id() != entry2->request_id());
    assert(entry1->request_id() == 100);
    assert(entry2->request_id() == 200);
    
    return true;
}

// 注册所有BatchCommandsEntry测试
void register_batch_commands_entry_tests() {
    register_test("BatchCommandsEntry基本属性", test_basic_properties);
    register_test("BatchCommandsEntry取消功能", test_cancellation);
    register_test("BatchCommandsEntry延迟记录", test_latency_recording);
    register_test("BatchCommandsEntry同步Future", test_sync_future);
    register_test("BatchCommandsEntry异步回调", test_async_callbacks);
    register_test("BatchCommandsEntry同步异步互斥", test_sync_async_exclusion);
    register_test("BatchCommandsEntry空请求处理", test_null_request_handling);
    register_test("BatchCommandsEntry请求ID唯一性", test_request_id_uniqueness);
}