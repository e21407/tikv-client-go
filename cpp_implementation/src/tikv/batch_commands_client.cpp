#include "tikv/batch_commands_client.h"
#include "common/utils.h"
#include <grpcpp/create_channel.h>
#include <algorithm>

// TODO: Include generated protobuf headers
// #include "tikvpb.grpc.pb.h"

namespace tikv {

// BatchCommandsStream 实现
BatchCommandsStream::BatchCommandsStream(const std::string& forwarded_host)
    : forwarded_host_(forwarded_host) {
}

bool BatchCommandsStream::recreate(std::shared_ptr<grpc::Channel> channel) {
    if (!channel) {
        valid_.store(false);
        return false;
    }
    
    try {
        // TODO: 创建 gRPC 流
        // auto stub = tikvpb::Tikv::NewStub(channel);
        // grpc::ClientContext context;
        // 
        // if (!forwarded_host_.empty()) {
        //     context.AddMetadata("forwarded-host", forwarded_host_);
        // }
        // 
        // stream_ = stub->BatchCommands(&context);
        // valid_.store(stream_ != nullptr);
        
        // 暂时返回 true 作为占位符
        valid_.store(true);
        return true;
        
    } catch (const std::exception& e) {
        valid_.store(false);
        return false;
    }
}

bool BatchCommandsStream::send(const std::shared_ptr<tikvpb::BatchCommandsRequest>& request) {
    if (!is_valid() || !request) {
        return false;
    }
    
    try {
        // TODO: 发送请求
        // return stream_->Write(*request);
        return true; // 占位符
    } catch (const std::exception& e) {
        valid_.store(false);
        return false;
    }
}

bool BatchCommandsStream::receive(std::shared_ptr<tikvpb::BatchCommandsResponse>& response) {
    if (!is_valid()) {
        return false;
    }
    
    try {
        // TODO: 接收响应
        // response = std::make_shared<tikvpb::BatchCommandsResponse>();
        // return stream_->Read(response.get());
        return false; // 占位符
    } catch (const std::exception& e) {
        valid_.store(false);
        return false;
    }
}

bool BatchCommandsStream::is_valid() const {
    return valid_.load();
}

// BatchCommandsClient 实现
BatchCommandsClient::BatchCommandsClient(const std::string& target_address, const Config& config)
    : target_address_(target_address)
    , config_(config)
    , max_concurrency_limit_(config.max_concurrency_limit) {
    
    if (target_address_.empty()) {
        throw InvalidRequestError("Target address cannot be empty");
    }
}

BatchCommandsClient::~BatchCommandsClient() {
    stop();
}

void BatchCommandsClient::start() {
    if (running_.exchange(true)) {
        return; // 已经在运行
    }
    
    try {
        initialize_channel();
        initialize_main_stream();
        
        // 启动接收循环
        recv_thread_ = std::thread(&BatchCommandsClient::receive_loop, this);
        
    } catch (const std::exception& e) {
        running_.store(false);
        cleanup_resources();
        throw;
    }
}

void BatchCommandsClient::stop() {
    if (!running_.exchange(false)) {
        return; // 已经停止
    }
    
    close();
}

void BatchCommandsClient::close() {
    closed_.store(true);
    
    // 等待接收线程结束
    if (recv_thread_.joinable()) {
        recv_thread_.join();
    }
    
    // 清理资源
    cleanup_resources();
}

bool BatchCommandsClient::is_stopped() const {
    return closed_.load();
}

int64_t BatchCommandsClient::available_capacity() const {
    int64_t limit = max_concurrency_limit_.load();
    int64_t sent = sent_requests_.load();
    
    if (sent > 0) {
        return std::max(int64_t(0), limit - sent);
    }
    return limit;
}

bool BatchCommandsClient::try_lock_for_send() {
    std::unique_lock<std::mutex> lock(send_mutex_, std::try_to_lock);
    if (!lock.owns_lock()) {
        return false;
    }
    
    // 检查是否正在重建流
    if (recreating_.load()) {
        return false;
    }
    
    lock.release(); // 保持锁定状态
    return true;
}

void BatchCommandsClient::unlock_for_send() {
    send_mutex_.unlock();
}

void BatchCommandsClient::send(const std::string& forwarded_host,
                              std::shared_ptr<tikvpb::BatchCommandsRequest> request) {
    if (!request || is_stopped()) {
        return;
    }
    
    auto stream = get_or_create_stream(forwarded_host);
    if (!stream) {
        // 无法获取流，快速失败
        // TODO: 从请求中提取 request_ids 并失败这些请求
        return;
    }
    
    if (!stream->send(request)) {
        // 发送失败，可能需要重建流
        recreate_stream(stream);
        // TODO: 快速失败这批请求
    }
}

void BatchCommandsClient::record_request(RequestId request_id, BatchCommandsEntryPtr entry) {
    if (!entry) {
        return;
    }
    
    std::lock_guard<std::mutex> lock(pending_mutex_);
    pending_requests_[request_id] = entry;
    sent_requests_.fetch_add(1);
}

void BatchCommandsClient::set_max_concurrency_limit(int64_t limit) {
    max_concurrency_limit_.store(limit);
}

void BatchCommandsClient::initialize_channel() {
    grpc::ChannelArguments args;
    
    // 设置 gRPC 参数
    if (config_.initial_window_size > 0) {
        args.SetInt(GRPC_ARG_HTTP2_STREAM_LOOKAHEAD_BYTES, config_.initial_window_size);
    }
    
    if (config_.initial_conn_window_size > 0) {
        args.SetInt(GRPC_ARG_HTTP2_BDP_PROBE, config_.initial_conn_window_size);
    }
    
    // 设置压缩类型
    if (config_.compression_type == "gzip") {
        args.SetCompressionAlgorithm(GRPC_COMPRESS_GZIP);
    }
    
    // 创建通道
    channel_ = grpc::CreateCustomChannel(
        target_address_,
        grpc::InsecureChannelCredentials(), // TODO: 使用安全凭证
        args
    );
    
    if (!channel_) {
        throw NetworkError("Failed to create gRPC channel");
    }
}

void BatchCommandsClient::initialize_main_stream() {
    main_stream_ = std::make_unique<BatchCommandsStream>("");
    if (!main_stream_->recreate(channel_)) {
        throw NetworkError("Failed to create main BatchCommands stream");
    }
}

BatchCommandsStream* BatchCommandsClient::get_or_create_stream(const std::string& forwarded_host) {
    if (forwarded_host.empty()) {
        return main_stream_.get();
    }
    
    auto it = forwarded_streams_.find(forwarded_host);
    if (it != forwarded_streams_.end() && it->second->is_valid()) {
        return it->second.get();
    }
    
    // 创建新的转发流
    auto stream = std::make_unique<BatchCommandsStream>(forwarded_host);
    if (!stream->recreate(channel_)) {
        return nullptr;
    }
    
    auto* stream_ptr = stream.get();
    forwarded_streams_[forwarded_host] = std::move(stream);
    return stream_ptr;
}

void BatchCommandsClient::recreate_stream(BatchCommandsStream* stream) {
    if (!stream) {
        return;
    }
    
    // 设置重建标志
    recreating_.store(true);
    
    try {
        // 等待连接就绪
        if (wait_connection_ready()) {
            stream->recreate(channel_);
        }
    } catch (const std::exception& e) {
        // 重建失败，失败相关请求
        fail_pending_requests(stream->forwarded_host(), e);
    }
    
    recreating_.store(false);
    recreate_cv_.notify_all();
}

bool BatchCommandsClient::wait_connection_ready() {
    auto deadline = std::chrono::steady_clock::now() + config_.dial_timeout;
    
    while (std::chrono::steady_clock::now() < deadline) {
        auto state = channel_->GetState(false);
        if (state == GRPC_CHANNEL_READY) {
            return true;
        }
        
        if (!channel_->WaitForStateChange(state, deadline)) {
            break;
        }
    }
    
    return false;
}

void BatchCommandsClient::receive_loop() {
    try {
        while (running_.load() && !closed_.load()) {
            if (!main_stream_ || !main_stream_->is_valid()) {
                // 主流无效，尝试重建
                recreate_stream(main_stream_.get());
                if (!main_stream_ || !main_stream_->is_valid()) {
                    utils::ThreadUtils::sleep_for(std::chrono::milliseconds(100));
                    continue;
                }
            }
            
            std::shared_ptr<tikvpb::BatchCommandsResponse> response;
            if (main_stream_->receive(response)) {
                process_response(response);
            } else {
                // 接收失败，可能需要重建流
                recreate_stream(main_stream_.get());
            }
        }
    } catch (const std::exception& e) {
        // 接收循环异常，失败所有待处理请求
        fail_pending_requests("", e);
    }
}

void BatchCommandsClient::process_response(const std::shared_ptr<tikvpb::BatchCommandsResponse>& response) {
    if (!response) {
        return;
    }
    
    // TODO: 处理响应
    // const auto& request_ids = response->request_ids();
    // const auto& responses = response->responses();
    // 
    // for (size_t i = 0; i < request_ids.size() && i < responses.size(); ++i) {
    //     RequestId request_id = request_ids[i];
    //     
    //     std::lock_guard<std::mutex> lock(pending_mutex_);
    //     auto it = pending_requests_.find(request_id);
    //     if (it != pending_requests_.end()) {
    //         auto entry = it->second;
    //         pending_requests_.erase(it);
    //         sent_requests_.fetch_sub(1);
    //         
    //         if (entry && !entry->is_cancelled()) {
    //             entry->record_recv_time();
    //             entry->set_response(std::make_shared<tikvpb::BatchCommandsResponse_Response>(responses[i]));
    //         }
    //     }
    // }
}

void BatchCommandsClient::fail_pending_requests(const std::string& forwarded_host, const std::exception& error) {
    std::lock_guard<std::mutex> lock(pending_mutex_);
    
    auto it = pending_requests_.begin();
    while (it != pending_requests_.end()) {
        auto entry = it->second;
        
        // 只失败匹配转发主机的请求
        if (entry && entry->forwarded_host() == forwarded_host) {
            entry->set_error(error);
            sent_requests_.fetch_sub(1);
            it = pending_requests_.erase(it);
        } else {
            ++it;
        }
    }
}

void BatchCommandsClient::fail_request_by_id(RequestId request_id, const std::exception& error) {
    std::lock_guard<std::mutex> lock(pending_mutex_);
    
    auto it = pending_requests_.find(request_id);
    if (it != pending_requests_.end()) {
        auto entry = it->second;
        pending_requests_.erase(it);
        sent_requests_.fetch_sub(1);
        
        if (entry) {
            entry->set_error(error);
        }
    }
}

void BatchCommandsClient::cleanup_resources() {
    // 失败所有待处理请求
    {
        std::lock_guard<std::mutex> lock(pending_mutex_);
        for (auto& [request_id, entry] : pending_requests_) {
            if (entry) {
                entry->set_error(ConnectionClosedError("BatchCommandsClient closed"));
            }
        }
        pending_requests_.clear();
        sent_requests_.store(0);
    }
    
    // 清理流
    main_stream_.reset();
    forwarded_streams_.clear();
    
    // 重置通道
    channel_.reset();
}

} // namespace tikv