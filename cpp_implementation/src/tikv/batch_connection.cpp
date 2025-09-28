#include "tikv/batch_connection.h"
#include "tikv/batch_commands_builder.h"
#include "tikv/batch_commands_client.h"
#include "tikv/send_loop.h"
#include "common/utils.h"

namespace tikv {

BatchConnection::BatchConnection(const std::string& target_address, const Config& config)
    : target_address_(target_address)
    , config_(config) {
    
    if (target_address_.empty()) {
        throw InvalidRequestError("Target address cannot be empty");
    }
    
    // 验证配置参数
    if (config_.connection_count == 0) {
        throw InvalidRequestError("Connection count must be greater than 0");
    }
    
    if (config_.max_batch_size == 0) {
        throw InvalidRequestError("Max batch size must be greater than 0");
    }
}

BatchConnection::~BatchConnection() {
    stop();
}

void BatchConnection::start() {
    if (running_.exchange(true)) {
        return; // 已经在运行
    }
    
    try {
        // 初始化各个组件
        initialize_builder();
        initialize_clients(); 
        initialize_send_loop();
        
        // 启动发送循环
        send_loop_->start();
        
    } catch (const std::exception& e) {
        running_.store(false);
        cleanup_resources();
        throw;
    }
}

void BatchConnection::stop() {
    if (!running_.exchange(false)) {
        return; // 已经停止
    }
    
    closed_.store(true);
    
    // 停止发送循环
    if (send_loop_) {
        send_loop_->stop();
    }
    
    // 清理资源
    cleanup_resources();
}

bool BatchConnection::is_running() const {
    return running_.load() && !closed_.load();
}

bool BatchConnection::is_idle() const {
    return send_loop_ ? send_loop_->is_idle() : true;
}

AsyncResult<BatchCommandsResponsePtr> BatchConnection::send_request(
    std::shared_ptr<tikvpb::BatchCommandsRequest_Request> request,
    Duration timeout,
    Priority priority,
    const std::string& forwarded_host) {
    
    if (!is_running()) {
        auto promise = std::make_unique<Promise<BatchCommandsResponsePtr>>();
        auto future = promise->get_future();
        promise->set_exception(std::make_exception_ptr(
            ConnectionClosedError("BatchConnection is not running")));
        return future;
    }
    
    if (!validate_request(request)) {
        auto promise = std::make_unique<Promise<BatchCommandsResponsePtr>>();
        auto future = promise->get_future();
        promise->set_exception(std::make_exception_ptr(
            InvalidRequestError("Invalid request")));
        return future;
    }
    
    // 创建请求条目
    auto entry = create_request_entry(request, priority, forwarded_host);
    
    // 获取响应 Future
    auto future = entry->get_response_future();
    
    // 提交到发送循环
    if (!send_loop_->enqueue_request(entry)) {
        auto promise = std::make_unique<Promise<BatchCommandsResponsePtr>>();
        auto failed_future = promise->get_future();
        promise->set_exception(std::make_exception_ptr(
            NetworkError("Failed to enqueue request")));
        return failed_future;
    }
    
    return future;
}

bool BatchConnection::send_request_async(
    std::shared_ptr<tikvpb::BatchCommandsRequest_Request> request,
    ResponseCallback response_callback,
    ErrorCallback error_callback,
    Priority priority,
    const std::string& forwarded_host) {
    
    if (!is_running()) {
        if (error_callback) {
            error_callback(ConnectionClosedError("BatchConnection is not running"));
        }
        return false;
    }
    
    if (!validate_request(request)) {
        if (error_callback) {
            error_callback(InvalidRequestError("Invalid request"));
        }
        return false;
    }
    
    // 创建请求条目
    auto entry = create_request_entry(request, priority, forwarded_host);
    
    // 设置异步回调
    entry->set_async_callbacks(std::move(response_callback), std::move(error_callback));
    
    // 提交到发送循环
    return send_loop_->enqueue_request(entry);
}

void BatchConnection::set_idle_callback(std::function<void()> callback) {
    idle_callback_ = std::move(callback);
    if (send_loop_) {
        send_loop_->set_idle_callback(idle_callback_);
    }
}

void BatchConnection::initialize_builder() {
    builder_ = std::make_shared<BatchCommandsBuilder>(config_.max_batch_size);
}

void BatchConnection::initialize_clients() {
    clients_.clear();
    clients_.reserve(config_.connection_count);
    
    for (size_t i = 0; i < config_.connection_count; ++i) {
        try {
            auto client = std::make_shared<BatchCommandsClient>(target_address_, config_);
            clients_.push_back(client);
        } catch (const std::exception& e) {
            // 清理已创建的客户端
            clients_.clear();
            throw NetworkError("Failed to create batch client: " + std::string(e.what()));
        }
    }
}

void BatchConnection::initialize_send_loop() {
    send_loop_ = std::make_unique<SendLoop>(config_, builder_, clients_);
    if (idle_callback_) {
        send_loop_->set_idle_callback(idle_callback_);
    }
}

void BatchConnection::cleanup_resources() {
    // 停止发送循环
    send_loop_.reset();
    
    // 关闭所有客户端
    for (auto& client : clients_) {
        if (client) {
            client->close();
        }
    }
    clients_.clear();
    
    // 清理构建器
    if (builder_) {
        builder_->cancel_all(ConnectionClosedError("BatchConnection stopped"));
    }
    builder_.reset();
    
    // 清理指标收集器
    metrics_collector_.reset();
}

bool BatchConnection::validate_request(
    const std::shared_ptr<tikvpb::BatchCommandsRequest_Request>& request) const {
    
    if (!request) {
        return false;
    }
    
    // TODO: 添加更多请求验证逻辑
    // 例如：检查请求大小、类型等
    
    return true;
}

BatchCommandsEntryPtr BatchConnection::create_request_entry(
    std::shared_ptr<tikvpb::BatchCommandsRequest_Request> request,
    Priority priority,
    const std::string& forwarded_host) {
    
    // 生成唯一请求ID
    static std::atomic<RequestId> global_request_id{1};
    RequestId request_id = global_request_id.fetch_add(1);
    
    return std::make_shared<BatchCommandsEntry>(
        request_id,
        std::move(request),
        priority,
        forwarded_host
    );
}

} // namespace tikv