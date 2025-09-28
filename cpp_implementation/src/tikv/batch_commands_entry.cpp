#include "tikv/batch_commands_entry.h"
#include "common/utils.h"
#include <iostream>

namespace tikv {

BatchCommandsEntry::BatchCommandsEntry(RequestId request_id,
                                      std::shared_ptr<BatchCommandsRequest_Request> request,
                                      Priority priority,
                                      const std::string& forwarded_host)
    : request_id_(request_id)
    , request_(std::move(request))
    , priority_(priority)
    , forwarded_host_(forwarded_host)
    , start_time_(utils::TimeUtils::now()) {
    
    if (!request_) {
        throw InvalidRequestError("Request cannot be null");
    }
}

void BatchCommandsEntry::cancel() {
    cancelled_.store(true, std::memory_order_release);
    
    // 如果使用同步模式，通过 promise 通知取消
    if (response_promise_) {
        try {
            response_promise_->set_exception(
                std::make_exception_ptr(CanceledError("Request was cancelled"))
            );
        } catch (const std::future_error&) {
            // Promise 已经被设置，忽略错误
        }
    }
    
    // 如果使用异步模式，调用错误回调
    if (error_callback_) {
        try {
            error_callback_(CanceledError("Request was cancelled"));
        } catch (...) {
            // 忽略回调函数中的异常
        }
    }
}

void BatchCommandsEntry::set_async_callbacks(ResponseCallback response_callback,
                                           ErrorCallback error_callback) {
    if (response_promise_) {
        throw InvalidRequestError("Cannot set async callbacks on synchronous request");
    }
    
    response_callback_ = std::move(response_callback);
    error_callback_ = std::move(error_callback);
}

AsyncResult<BatchCommandsResponsePtr> BatchCommandsEntry::get_response_future() {
    if (response_callback_ || error_callback_) {
        throw InvalidRequestError("Cannot get future from asynchronous request");
    }
    
    if (!response_promise_) {
        response_promise_ = std::make_unique<Promise<BatchCommandsResponsePtr>>();
    }
    
    return response_promise_->get_future();
}

void BatchCommandsEntry::set_response(std::shared_ptr<BatchCommandsResponse_Response> response) {
    if (is_cancelled()) {
        return; // 请求已取消，忽略响应
    }
    
    record_recv_time();
    
    // TODO: 这里需要将 BatchCommandsResponse_Response 转换为 BatchCommandsResponsePtr
    // 现在先使用空指针作为占位符
    BatchCommandsResponsePtr tikv_response = nullptr; // 实际需要转换
    
    notify_response(tikv_response);
}

void BatchCommandsEntry::set_error(const std::exception& error) {
    if (is_cancelled()) {
        return; // 请求已取消，忽略错误
    }
    
    notify_error(error);
}

void BatchCommandsEntry::record_send_time() {
    send_time_ = utils::TimeUtils::now();
}

void BatchCommandsEntry::record_recv_time() {
    recv_time_ = utils::TimeUtils::now();
}

Duration BatchCommandsEntry::get_send_latency() const {
    if (send_time_ == TimePoint{}) {
        return Duration{0};
    }
    return std::chrono::duration_cast<Duration>(send_time_ - start_time_);
}

Duration BatchCommandsEntry::get_recv_latency() const {
    if (recv_time_ == TimePoint{} || send_time_ == TimePoint{}) {
        return Duration{0};
    }
    return std::chrono::duration_cast<Duration>(recv_time_ - send_time_);
}

Duration BatchCommandsEntry::get_total_latency() const {
    if (recv_time_ == TimePoint{}) {
        return utils::TimeUtils::since(start_time_);
    }
    return std::chrono::duration_cast<Duration>(recv_time_ - start_time_);
}

void BatchCommandsEntry::notify_response(BatchCommandsResponsePtr response) {
    // 同步模式：设置 promise
    if (response_promise_) {
        try {
            response_promise_->set_value(response);
        } catch (const std::future_error&) {
            // Promise 已经被设置，忽略错误
        }
        return;
    }
    
    // 异步模式：调用回调函数
    if (response_callback_) {
        try {
            response_callback_(response);
        } catch (const std::exception& e) {
            // 回调函数中的异常通过错误回调报告
            if (error_callback_) {
                try {
                    error_callback_(e);
                } catch (...) {
                    // 忽略错误回调中的异常
                }
            }
        }
    }
}

void BatchCommandsEntry::notify_error(const std::exception& error) {
    // 同步模式：设置 promise 异常
    if (response_promise_) {
        try {
            response_promise_->set_exception(std::make_exception_ptr(error));
        } catch (const std::future_error&) {
            // Promise 已经被设置，忽略错误
        }
        return;
    }
    
    // 异步模式：调用错误回调
    if (error_callback_) {
        try {
            error_callback_(error);
        } catch (...) {
            // 忽略错误回调中的异常
        }
    }
}

} // namespace tikv