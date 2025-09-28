#pragma once

#include <memory>
#include <vector>
#include <atomic>
#include <future>
#include <functional>
#include "common/types.h"
#include "tikv/batch_commands_entry.h"

namespace tikv {

// 前向声明
class BatchCommandsBuilder;
class BatchCommandsClient;
class SendLoop;

/**
 * BatchConnection 管理批量连接的整个生命周期
 * 包括发送循环、连接池、基础聚合策略等
 */
class BatchConnection {
public:
    /**
     * 构造函数
     * @param target_address 目标服务器地址
     * @param config 配置参数
     */
    BatchConnection(const std::string& target_address, const Config& config);
    
    ~BatchConnection();
    
    // 禁用拷贝和移动
    BatchConnection(const BatchConnection&) = delete;
    BatchConnection& operator=(const BatchConnection&) = delete;
    BatchConnection(BatchConnection&&) = delete;
    BatchConnection& operator=(BatchConnection&&) = delete;

    /**
     * 启动批量连接
     * 初始化客户端连接池和发送循环
     */
    void start();
    
    /**
     * 停止批量连接
     * 停止发送循环并关闭所有连接
     */
    void stop();
    
    /**
     * 检查是否正在运行
     * @return 如果连接正在运行返回 true
     */
    bool is_running() const;
    
    /**
     * 检查是否空闲
     * @return 如果连接空闲返回 true
     */
    bool is_idle() const;
    
    /**
     * 同步发送请求
     * @param request 请求对象
     * @param timeout 超时时间
     * @param priority 请求优先级
     * @param forwarded_host 转发主机（可选）
     * @return 响应对象的 Future
     */
    AsyncResult<BatchCommandsResponsePtr> send_request(
        std::shared_ptr<tikvpb::BatchCommandsRequest_Request> request,
        Duration timeout = std::chrono::seconds(30),
        Priority priority = 0,
        const std::string& forwarded_host = "");
    
    /**
     * 异步发送请求
     * @param request 请求对象
     * @param response_callback 响应回调
     * @param error_callback 错误回调
     * @param priority 请求优先级
     * @param forwarded_host 转发主机（可选）
     * @return 如果成功提交请求返回 true
     */
    bool send_request_async(
        std::shared_ptr<tikvpb::BatchCommandsRequest_Request> request,
        ResponseCallback response_callback,
        ErrorCallback error_callback,
        Priority priority = 0,
        const std::string& forwarded_host = "");
    
    /**
     * 获取当前配置
     * @return 配置对象的引用
     */
    const Config& config() const { return config_; }
    
    /**
     * 设置空闲通知回调
     * @param callback 空闲通知回调函数
     */
    void set_idle_callback(std::function<void()> callback);

private:
    // 目标服务器地址
    std::string target_address_;
    
    // 配置参数
    Config config_;
    
    // 运行状态
    std::atomic<bool> running_{false};
    std::atomic<bool> closed_{false};
    
    // 核心组件
    std::shared_ptr<BatchCommandsBuilder> builder_;
    std::vector<std::shared_ptr<BatchCommandsClient>> clients_;
    std::unique_ptr<SendLoop> send_loop_;
    
    // 空闲通知回调
    std::function<void()> idle_callback_;
    
    // 初始化方法
    void initialize_builder();
    void initialize_clients();
    void initialize_send_loop();
    
    // 清理方法
    void cleanup_resources();
    
    // 验证请求
    bool validate_request(const std::shared_ptr<tikvpb::BatchCommandsRequest_Request>& request) const;
    
    // 创建请求条目
    BatchCommandsEntryPtr create_request_entry(
        std::shared_ptr<tikvpb::BatchCommandsRequest_Request> request,
        Priority priority,
        const std::string& forwarded_host);
};

} // namespace tikv