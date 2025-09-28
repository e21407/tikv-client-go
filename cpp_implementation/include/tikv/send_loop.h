#pragma once

#include <atomic>
#include <thread>
#include <condition_variable>
#include <queue>
#include <chrono>
#include "common/types.h"
#include "tikv/batch_commands_entry.h"

namespace tikv {

// 前向声明
class BatchCommandsBuilder;
class BatchCommandsClient;

/**
 * SendLoop 实现基础的发送循环逻辑
 * 负责收集请求、构建批量、发送到 gRPC 流
 */
class SendLoop {
public:
    /**
     * 构造函数
     * @param config 配置参数
     * @param builder 批量构建器
     * @param clients 批量客户端列表
     */
    SendLoop(const Config& config,
             std::shared_ptr<BatchCommandsBuilder> builder,
             std::vector<std::shared_ptr<BatchCommandsClient>> clients);
    
    ~SendLoop();
    
    // 禁用拷贝和移动
    SendLoop(const SendLoop&) = delete;
    SendLoop& operator=(const SendLoop&) = delete;
    SendLoop(SendLoop&&) = delete;
    SendLoop& operator=(SendLoop&&) = delete;

    /**
     * 启动发送循环
     */
    void start();
    
    /**
     * 停止发送循环
     */
    void stop();
    
    /**
     * 检查是否正在运行
     * @return 如果发送循环正在运行返回 true
     */
    bool is_running() const;
    
    /**
     * 检查是否空闲
     * @return 如果发送循环空闲返回 true
     */
    bool is_idle() const;
    
    /**
     * 添加请求到待处理队列
     * @param entry 请求条目
     * @return 如果成功添加返回 true，如果队列已满或已关闭返回 false
     */
    bool enqueue_request(BatchCommandsEntryPtr entry);
    
    /**
     * 设置空闲通知回调
     * @param callback 空闲通知回调函数
     */
    void set_idle_callback(std::function<void()> callback);

private:
    // 配置参数
    Config config_;
    
    // 批量构建器
    std::shared_ptr<BatchCommandsBuilder> builder_;
    
    // 批量客户端列表
    std::vector<std::shared_ptr<BatchCommandsClient>> clients_;
    
    // 运行状态
    std::atomic<bool> running_{false};
    std::atomic<bool> idle_{true};
    
    // 工作线程
    std::thread worker_thread_;
    
    // 请求队列
    std::queue<BatchCommandsEntryPtr> pending_requests_;
    std::mutex queue_mutex_;
    std::condition_variable queue_cv_;
    
    // 空闲检测
    std::chrono::steady_clock::time_point last_activity_;
    std::mutex idle_mutex_;
    std::condition_variable idle_cv_;
    
    // 空闲通知回调
    std::function<void()> idle_callback_;
    
    // 客户端轮询索引
    std::atomic<size_t> client_index_{0};
    
    // 发送循环主函数
    void send_loop_main();
    
    // 等待头部请求
    std::pair<TimePoint, Duration> fetch_all_pending_requests(int max_batch_size);
    
    // 获取更多待处理请求
    void fetch_more_pending_requests(int max_batch_size, int batch_wait_size, Duration max_wait_time);
    
    // 获取客户端并发送
    void get_client_and_send();
    
    // 选择可用的客户端
    std::shared_ptr<BatchCommandsClient> select_available_client();
    
    // 更新活动时间
    void update_activity();
    
    // 检查空闲状态
    void check_idle_status();
    
    // 记录发送延迟
    void record_send_latency();
};

} // namespace tikv