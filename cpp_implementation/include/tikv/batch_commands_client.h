#pragma once

#include <memory>
#include <string>
#include <atomic>
#include <mutex>
#include <condition_variable>
#include <thread>
#include <map>
#include <grpcpp/grpcpp.h>
#include "common/types.h"
#include "tikv/batch_commands_entry.h"

// 前向声明生成的 gRPC 类型
namespace tikvpb {
class Tikv;
class BatchCommandsRequest;
class BatchCommandsResponse;
} // namespace tikvpb

namespace tikv {

/**
 * gRPC 流的封装类
 */
class BatchCommandsStream {
public:
    BatchCommandsStream(const std::string& forwarded_host = "");
    ~BatchCommandsStream() = default;
    
    // 禁用拷贝和移动
    BatchCommandsStream(const BatchCommandsStream&) = delete;
    BatchCommandsStream& operator=(const BatchCommandsStream&) = delete;
    BatchCommandsStream(BatchCommandsStream&&) = delete;
    BatchCommandsStream& operator=(BatchCommandsStream&&) = delete;
    
    /**
     * 重新创建流
     * @param channel gRPC 通道
     * @return 如果成功返回 true
     */
    bool recreate(std::shared_ptr<grpc::Channel> channel);
    
    /**
     * 发送请求
     * @param request 批量请求
     * @return 如果成功返回 true
     */
    bool send(const std::shared_ptr<tikvpb::BatchCommandsRequest>& request);
    
    /**
     * 接收响应
     * @param response 响应对象（输出参数）
     * @return 如果成功返回 true
     */
    bool receive(std::shared_ptr<tikvpb::BatchCommandsResponse>& response);
    
    /**
     * 检查流是否有效
     * @return 如果流有效返回 true
     */
    bool is_valid() const;
    
    /**
     * 获取转发主机
     * @return 转发主机地址
     */
    const std::string& forwarded_host() const { return forwarded_host_; }

private:
    std::string forwarded_host_;
    // TODO: 添加 gRPC 流对象
    // std::unique_ptr<grpc::ClientReaderWriter<tikvpb::BatchCommandsRequest, tikvpb::BatchCommandsResponse>> stream_;
    std::atomic<bool> valid_{false};
};

/**
 * BatchCommandsClient 处理 gRPC 流通信
 * 负责发送批量请求和接收响应
 */
class BatchCommandsClient {
public:
    /**
     * 构造函数
     * @param target_address 目标服务器地址
     * @param config 配置参数
     */
    BatchCommandsClient(const std::string& target_address, const Config& config);
    
    ~BatchCommandsClient();
    
    // 禁用拷贝和移动
    BatchCommandsClient(const BatchCommandsClient&) = delete;
    BatchCommandsClient& operator=(const BatchCommandsClient&) = delete;
    BatchCommandsClient(BatchCommandsClient&&) = delete;
    BatchCommandsClient& operator=(BatchCommandsClient&&) = delete;

    /**
     * 启动客户端
     * 建立连接并启动接收循环
     */
    void start();
    
    /**
     * 停止客户端
     * 停止接收循环并关闭连接
     */
    void stop();
    
    /**
     * 关闭客户端
     */
    void close();
    
    /**
     * 检查客户端是否已停止
     * @return 如果已停止返回 true
     */
    bool is_stopped() const;
    
    /**
     * 获取可用容量
     * @return 当前可用的并发请求数
     */
    int64_t available_capacity() const;
    
    /**
     * 尝试锁定以便发送
     * @return 如果成功锁定返回 true
     */
    bool try_lock_for_send();
    
    /**
     * 解锁发送锁
     */
    void unlock_for_send();
    
    /**
     * 发送批量请求
     * @param forwarded_host 转发主机地址
     * @param request 批量请求
     */
    void send(const std::string& forwarded_host, 
              std::shared_ptr<tikvpb::BatchCommandsRequest> request);
    
    /**
     * 记录请求
     * @param request_id 请求ID
     * @param entry 请求条目
     */
    void record_request(RequestId request_id, BatchCommandsEntryPtr entry);
    
    /**
     * 设置最大并发限制
     * @param limit 新的并发限制
     */
    void set_max_concurrency_limit(int64_t limit);
    
    /**
     * 获取目标地址
     * @return 目标服务器地址
     */
    const std::string& target_address() const { return target_address_; }

private:
    // 目标服务器地址
    std::string target_address_;
    
    // 配置参数
    Config config_;
    
    // gRPC 通道
    std::shared_ptr<grpc::Channel> channel_;
    
    // 流管理
    std::unique_ptr<BatchCommandsStream> main_stream_;
    std::map<std::string, std::unique_ptr<BatchCommandsStream>> forwarded_streams_;
    
    // 并发控制
    std::atomic<int64_t> sent_requests_{0};
    std::atomic<int64_t> max_concurrency_limit_;
    
    // 状态管理
    std::atomic<bool> closed_{false};
    std::atomic<bool> running_{false};
    std::atomic<uint64_t> epoch_{0};
    
    // 线程安全
    std::mutex send_mutex_;
    std::condition_variable recreate_cv_;
    std::atomic<bool> recreating_{false};
    
    // 待处理请求映射
    std::map<RequestId, BatchCommandsEntryPtr> pending_requests_;
    std::mutex pending_mutex_;
    
    // 接收循环线程
    std::thread recv_thread_;
    
    // 初始化方法
    void initialize_channel();
    void initialize_main_stream(); 
    
    // 流管理方法
    BatchCommandsStream* get_or_create_stream(const std::string& forwarded_host);
    void recreate_stream(BatchCommandsStream* stream);
    bool wait_connection_ready();
    
    // 接收循环
    void receive_loop();
    void process_response(const std::shared_ptr<tikvpb::BatchCommandsResponse>& response);
    
    // 错误处理
    void fail_pending_requests(const std::string& forwarded_host, const std::exception& error);
    void fail_request_by_id(RequestId request_id, const std::exception& error);
    
    // 资源清理
    void cleanup_resources();
};

} // namespace tikv