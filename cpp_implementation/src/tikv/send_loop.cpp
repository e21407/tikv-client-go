#include "tikv/send_loop.h"
#include "tikv/batch_commands_builder.h"
#include "tikv/batch_commands_client.h"
#include "common/utils.h"
#include <algorithm>

namespace tikv {

SendLoop::SendLoop(const Config& config,
                   std::shared_ptr<BatchCommandsBuilder> builder,
                   std::vector<std::shared_ptr<BatchCommandsClient>> clients)
    : config_(config)
    , builder_(std::move(builder))
    , clients_(std::move(clients))
    , last_activity_(std::chrono::steady_clock::now()) {
    
    if (!builder_) {
        throw InvalidRequestError("BatchCommandsBuilder cannot be null");
    }
    
    if (clients_.empty()) {
        throw InvalidRequestError("At least one BatchCommandsClient is required");
    }
}

SendLoop::~SendLoop() {
    stop();
}

void SendLoop::start() {
    if (running_.exchange(true)) {
        return; // 已经在运行
    }
    
    worker_thread_ = std::thread(&SendLoop::send_loop_main, this);
}

void SendLoop::stop() {
    if (!running_.exchange(false)) {
        return; // 已经停止
    }
    
    // 通知工作线程退出
    {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        queue_cv_.notify_all();
    }
    {
        std::lock_guard<std::mutex> lock(idle_mutex_);
        idle_cv_.notify_all();
    }
    
    // 等待工作线程结束
    if (worker_thread_.joinable()) {
        worker_thread_.join();
    }
    
    // 取消所有待处理的请求
    std::lock_guard<std::mutex> lock(queue_mutex_);
    while (!pending_requests_.empty()) {
        auto entry = pending_requests_.front();
        pending_requests_.pop();
        if (entry) {
            entry->set_error(ConnectionClosedError("Send loop stopped"));
        }
    }
}

bool SendLoop::is_running() const {
    return running_.load();
}

bool SendLoop::is_idle() const {
    return idle_.load();
}

bool SendLoop::enqueue_request(BatchCommandsEntryPtr entry) {
    if (!entry || !running_.load()) {
        return false;
    }
    
    std::lock_guard<std::mutex> lock(queue_mutex_);
    
    // 检查队列是否已满
    if (pending_requests_.size() >= config_.max_batch_size * 2) {
        return false; // 队列已满
    }
    
    pending_requests_.push(entry);
    queue_cv_.notify_one();
    
    update_activity();
    return true;
}

void SendLoop::set_idle_callback(std::function<void()> callback) {
    idle_callback_ = std::move(callback);
}

void SendLoop::send_loop_main() {
    try {
        while (running_.load()) {
            builder_->reset();
            
            // 获取所有待处理请求
            auto [head_recv_time, head_arrival_interval] = 
                fetch_all_pending_requests(static_cast<int>(config_.max_batch_size));
            
            if (builder_->empty()) {
                // 检查空闲状态
                check_idle_status();
                continue;
            }
            
            // TODO: 实现 TurboBatch 策略检查
            // 目前使用简单的批量等待策略
            if (builder_->size() < config_.max_batch_size && config_.max_batch_wait_time.count() > 0) {
                fetch_more_pending_requests(
                    static_cast<int>(config_.max_batch_size),
                    static_cast<int>(config_.batch_wait_size),
                    config_.max_batch_wait_time
                );
            }
            
            // 获取客户端并发送
            get_client_and_send();
            
            update_activity();
        }
    } catch (const std::exception& e) {
        // 记录错误并取消所有请求
        builder_->cancel_all(e);
    }
}

std::pair<TimePoint, Duration> SendLoop::fetch_all_pending_requests(int max_batch_size) {
    std::unique_lock<std::mutex> lock(queue_mutex_);
    
    TimePoint head_recv_time;
    Duration head_arrival_interval{0};
    
    // 等待第一个请求或超时
    if (pending_requests_.empty()) {
        queue_cv_.wait_for(lock, config_.idle_timeout, [this] {
            return !pending_requests_.empty() || !running_.load();
        });
    }
    
    if (!running_.load() || pending_requests_.empty()) {
        return {utils::TimeUtils::now(), Duration{0}};
    }
    
    head_recv_time = utils::TimeUtils::now();
    
    // 计算头部到达间隔
    auto latest_start_time = builder_->latest_request_start_time();
    if (latest_start_time != TimePoint{}) {
        auto first_entry = pending_requests_.front();
        if (first_entry && first_entry->start_time() > latest_start_time) {
            head_arrival_interval = std::chrono::duration_cast<Duration>(
                first_entry->start_time() - latest_start_time);
        }
    }
    
    // 非阻塞收集更多请求
    int collected = 0;
    while (!pending_requests_.empty() && collected < max_batch_size) {
        auto entry = pending_requests_.front();
        pending_requests_.pop();
        
        if (entry) {
            builder_->push(entry);
            collected++;
        }
    }
    
    return {head_recv_time, head_arrival_interval};
}

void SendLoop::fetch_more_pending_requests(int max_batch_size, int batch_wait_size, Duration max_wait_time) {
    std::unique_lock<std::mutex> lock(queue_mutex_);
    
    auto deadline = std::chrono::steady_clock::now() + max_wait_time;
    
    // 等待更多请求直到达到 batch_wait_size 或超时
    while (builder_->size() < static_cast<size_t>(batch_wait_size) &&
           std::chrono::steady_clock::now() < deadline) {
        
        if (queue_cv_.wait_until(lock, deadline, [this] {
            return !pending_requests_.empty() || !running_.load();
        })) {
            // 有新请求到达
            if (!running_.load()) break;
            
            while (!pending_requests_.empty() && 
                   builder_->size() < static_cast<size_t>(max_batch_size)) {
                auto entry = pending_requests_.front();
                pending_requests_.pop();
                
                if (entry) {
                    builder_->push(entry);
                }
            }
        }
    }
    
    // 最后一次非阻塞尝试收集更多请求
    utils::ThreadUtils::yield();
    while (!pending_requests_.empty() && 
           builder_->size() < static_cast<size_t>(max_batch_size)) {
        auto entry = pending_requests_.front();
        pending_requests_.pop();
        
        if (entry) {
            builder_->push(entry);
        }
    }
}

void SendLoop::get_client_and_send() {
    auto client = select_available_client();
    if (!client) {
        // 没有可用客户端，取消所有请求
        builder_->cancel_all(NetworkError("No available connections"));
        return;
    }
    
    // 获取可用容量
    int64_t available_capacity = client->available_capacity();
    
    // 构建批量请求
    auto batch_result = builder_->build_with_limit(available_capacity,
        [client](RequestId request_id, BatchCommandsEntryPtr entry) {
            // 记录请求并更新发送时间
            client->record_request(request_id, entry);
            entry->record_send_time();
        });
    
    if (batch_result.empty()) {
        return;
    }
    
    // 发送普通请求
    if (batch_result.normal_request) {
        client->send("", batch_result.normal_request);
    }
    
    // 发送转发请求
    for (const auto& [forwarded_host, request] : batch_result.forwarding_requests) {
        client->send(forwarded_host, request);
    }
}

std::shared_ptr<BatchCommandsClient> SendLoop::select_available_client() {
    if (clients_.empty()) {
        return nullptr;
    }
    
    // 检查是否有高优先级任务
    bool has_high_priority = builder_->has_high_priority_task();
    
    // 轮询选择可用客户端
    for (size_t i = 0; i < clients_.size(); ++i) {
        size_t index = (client_index_.fetch_add(1) % clients_.size());
        auto client = clients_[index];
        
        if (!client) continue;
        
        // 高优先级任务或有可用容量
        if (has_high_priority || client->available_capacity() > 0) {
            if (client->try_lock_for_send()) {
                return client;
            }
        }
    }
    
    return nullptr; // 没有可用客户端
}

void SendLoop::update_activity() {
    last_activity_ = std::chrono::steady_clock::now();
    
    if (idle_.exchange(false)) {
        // 从空闲状态变为活跃状态
        std::lock_guard<std::mutex> lock(idle_mutex_);
        idle_cv_.notify_all();
    }
}

void SendLoop::check_idle_status() {
    auto now = std::chrono::steady_clock::now();
    if (now - last_activity_ > config_.idle_timeout) {
        if (!idle_.exchange(true)) {
            // 从活跃状态变为空闲状态
            if (idle_callback_) {
                idle_callback_();
            }
        }
    }
}

} // namespace tikv