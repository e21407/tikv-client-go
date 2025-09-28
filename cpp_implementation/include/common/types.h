#pragma once

#include <cstdint>
#include <string>
#include <memory>
#include <chrono>
#include <future>
#include <functional>

namespace tikv {

// 基础类型定义
using RequestId = uint64_t;
using Priority = uint64_t;
using Duration = std::chrono::duration<double>;
using TimePoint = std::chrono::time_point<std::chrono::steady_clock>;

// 前向声明
class BatchCommandsEntry;
class BatchCommandsRequest;
class BatchCommandsResponse;
class PriorityQueue;
class BatchCommandsBuilder;
class BatchConnection;
class BatchCommandsClient;
class TurboBatchTrigger;
class MetricsCollector;
class ConfigManager;

// 智能指针类型别名
using BatchCommandsEntryPtr = std::shared_ptr<BatchCommandsEntry>;
using BatchCommandsRequestPtr = std::shared_ptr<BatchCommandsRequest>;
using BatchCommandsResponsePtr = std::shared_ptr<BatchCommandsResponse>;

// 回调函数类型
using ResponseCallback = std::function<void(BatchCommandsResponsePtr response)>;
using ErrorCallback = std::function<void(const std::exception& error)>;

// 异步结果类型
template<typename T>
using AsyncResult = std::future<T>;

// Promise 类型
template<typename T>
using Promise = std::promise<T>;

// 常量定义
constexpr Priority HIGH_PRIORITY_THRESHOLD = 10;
constexpr size_t DEFAULT_MAX_BATCH_SIZE = 128;
constexpr size_t DEFAULT_BATCH_WAIT_SIZE = 8;
constexpr auto DEFAULT_MAX_BATCH_WAIT_TIME = std::chrono::microseconds(100);
constexpr auto DEFAULT_IDLE_TIMEOUT = std::chrono::minutes(3);
constexpr auto DEFAULT_DIAL_TIMEOUT = std::chrono::seconds(5);

// 错误类型枚举
enum class ErrorType {
    SUCCESS = 0,
    NETWORK_ERROR,
    TIMEOUT_ERROR,
    CANCELED_ERROR,
    PROTOCOL_ERROR,
    INTERNAL_ERROR,
    CONNECTION_CLOSED,
    INVALID_REQUEST,
    SERVER_ERROR
};

// 聚合策略枚举
// 简化的批量策略枚举
enum class BatchPolicy {
    BASIC = 0,      // 基础策略
    STANDARD        // 标准策略
};

// 连接状态枚举
enum class ConnectionState {
    IDLE = 0,
    CONNECTING,
    READY,
    TRANSIENT_FAILURE,
    SHUTDOWN
};

// 批量请求结果结构
struct BatchResult {
    BatchCommandsRequestPtr normal_request;
    std::map<std::string, BatchCommandsRequestPtr> forwarding_requests;
    size_t total_requests = 0;
    
    bool empty() const {
        return total_requests == 0;
    }
};

// 简化的配置结构
struct Config {
    // 批量处理配置
    size_t max_batch_size = DEFAULT_MAX_BATCH_SIZE;
    size_t batch_wait_size = DEFAULT_BATCH_WAIT_SIZE;
    Duration max_batch_wait_time = DEFAULT_MAX_BATCH_WAIT_TIME;
    
    // 连接配置
    size_t connection_count = 4;
    Duration dial_timeout = DEFAULT_DIAL_TIMEOUT;
    Duration idle_timeout = DEFAULT_IDLE_TIMEOUT;
    int64_t max_concurrency_limit = 1000;
    
    // gRPC 配置
    std::string compression_type = "none";
    int32_t initial_window_size = 65536;
    int32_t initial_conn_window_size = 65536;
};

} // namespace tikv