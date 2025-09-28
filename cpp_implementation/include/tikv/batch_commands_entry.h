#pragma once

#include <memory>
#include <atomic>
#include <future>
#include <string>
#include "common/types.h"
#include "common/errors.h"

namespace tikv {

// 前向声明 protobuf 消息类型，实际应该从生成的 .pb.h 文件引入
class BatchCommandsRequest_Request;
class BatchCommandsResponse_Response;

/**
 * BatchCommandsEntry 封装了单个批量命令请求的所有信息
 * 这个类管理请求的生命周期，包括请求数据、响应处理、优先级和状态
 */
class BatchCommandsEntry {
public:
    /**
     * 构造函数
     * @param request_id 请求唯一标识符
     * @param request 批量命令请求对象
     * @param priority 请求优先级，值越高优先级越高
     * @param forwarded_host 转发主机地址（可选）
     */
    BatchCommandsEntry(RequestId request_id,
                      std::shared_ptr<BatchCommandsRequest_Request> request,
                      Priority priority = 0,
                      const std::string& forwarded_host = "");
    
    // 禁用拷贝构造和拷贝赋值
    BatchCommandsEntry(const BatchCommandsEntry&) = delete;
    BatchCommandsEntry& operator=(const BatchCommandsEntry&) = delete;
    
    // 允许移动构造和移动赋值
    BatchCommandsEntry(BatchCommandsEntry&&) = default;
    BatchCommandsEntry& operator=(BatchCommandsEntry&&) = default;
    
    ~BatchCommandsEntry() = default;

    // 获取器方法
    RequestId request_id() const { return request_id_; }
    Priority priority() const { return priority_; }
    const std::string& forwarded_host() const { return forwarded_host_; }
    TimePoint start_time() const { return start_time_; }
    bool is_cancelled() const { return cancelled_.load(std::memory_order_acquire); }
    bool is_async() const { return response_callback_ != nullptr; }
    
    /**
     * 获取请求对象
     */
    std::shared_ptr<BatchCommandsRequest_Request> request() const { return request_; }
    
    /**
     * 取消请求
     * 设置取消标志，如果请求还没有被处理，将会被跳过
     */
    void cancel();
    
    /**
     * 设置响应回调（异步模式）
     * @param callback 响应回调函数
     * @param error_callback 错误回调函数
     */
    void set_async_callbacks(ResponseCallback response_callback,
                           ErrorCallback error_callback);
    
    /**
     * 获取响应 Future（同步模式）
     * @return 响应的 Future 对象
     */
    AsyncResult<BatchCommandsResponsePtr> get_response_future();
    
    /**
     * 设置响应（由 BatchCommandsClient 调用）
     * @param response 响应对象
     */
    void set_response(std::shared_ptr<BatchCommandsResponse_Response> response);
    
    /**
     * 设置错误（由 BatchCommandsClient 调用）
     * @param error 错误信息
     */
    void set_error(const std::exception& error);
    
    /**
     * 记录发送时间戳
     */
    void record_send_time();
    
    /**
     * 记录接收时间戳
     */
    void record_recv_time();
    
    /**
     * 获取发送延迟
     */
    Duration get_send_latency() const;
    
    /**
     * 获取接收延迟
     */
    Duration get_recv_latency() const;
    
    /**
     * 获取总延迟
     */
    Duration get_total_latency() const;

private:
    // 基本属性
    RequestId request_id_;
    std::shared_ptr<BatchCommandsRequest_Request> request_;
    Priority priority_;
    std::string forwarded_host_;
    
    // 时间戳
    TimePoint start_time_;
    TimePoint send_time_;
    TimePoint recv_time_;
    
    // 状态管理
    std::atomic<bool> cancelled_{false};
    
    // 同步模式：使用 promise/future
    std::unique_ptr<Promise<BatchCommandsResponsePtr>> response_promise_;
    
    // 异步模式：使用回调函数
    ResponseCallback response_callback_;
    ErrorCallback error_callback_;
    
    // 内部辅助方法
    void notify_response(BatchCommandsResponsePtr response);
    void notify_error(const std::exception& error);
};

} // namespace tikv