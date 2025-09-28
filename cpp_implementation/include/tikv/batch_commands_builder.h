#pragma once

#include <vector>
#include <map>
#include <memory>
#include <mutex>
#include "common/types.h"
#include "tikv/batch_commands_entry.h"
#include "tikv/priority_queue.h"

// 前向声明生成的 protobuf 类型
namespace tikvpb {
class BatchCommandsRequest;
class BatchCommandsRequest_Request;
} // namespace tikvpb

namespace tikv {

/**
 * BatchCommandsBuilder 负责将优先级队列中的请求构建为 BatchCommands
 * 支持优先级处理、并发限制、转发主机等功能
 */
class BatchCommandsBuilder {
public:
    /**
     * 构造函数
     * @param max_batch_size 最大批量大小
     */
    explicit BatchCommandsBuilder(size_t max_batch_size);
    
    ~BatchCommandsBuilder() = default;
    
    // 禁用拷贝构造和拷贝赋值
    BatchCommandsBuilder(const BatchCommandsBuilder&) = delete;
    BatchCommandsBuilder& operator=(const BatchCommandsBuilder&) = delete;
    
    // 允许移动构造和移动赋值
    BatchCommandsBuilder(BatchCommandsBuilder&&) = default;
    BatchCommandsBuilder& operator=(BatchCommandsBuilder&&) = default;

    /**
     * 向构建器中添加一个请求条目
     * @param entry 要添加的 BatchCommandsEntry
     */
    void push(BatchCommandsEntryPtr entry);
    
    /**
     * 获取当前队列长度
     * @return 队列中的条目数量
     */
    size_t size() const;
    
    /**
     * 检查队列是否为空
     * @return 如果队列为空返回 true
     */
    bool empty() const;
    
    /**
     * 检查是否有高优先级任务
     * @return 如果队列中有优先级 >= HIGH_PRIORITY_THRESHOLD 的任务返回 true
     */
    bool has_high_priority_task() const;
    
    /**
     * 获取最新请求的开始时间
     * @return 最新请求的时间戳
     */
    TimePoint latest_request_start_time() const;
    
    /**
     * 根据限制构建批量请求
     * @param limit 并发限制，高优先级任务不受限制
     * @param collect_callback 收集回调函数，用于记录请求ID和条目的映射
     * @return BatchResult 包含普通请求和转发请求
     */
    BatchResult build_with_limit(int64_t limit, 
                               std::function<void(RequestId, BatchCommandsEntryPtr)> collect_callback = nullptr);
    
    /**
     * 取消所有请求（主要用于测试）
     * @param error 错误信息
     */
    void cancel_all(const std::exception& error);
    
    /**
     * 重置构建器状态
     * 清理队列和内部状态，准备下一次批量构建
     */
    void reset();

private:
    // 最大批量大小
    size_t max_batch_size_;
    
    // ID 分配器，确保每个请求有唯一ID
    std::atomic<RequestId> id_allocator_{1};
    
    // 优先级队列，存储待处理的请求条目
    std::unique_ptr<PriorityQueue> entries_;
    
    // 普通请求列表
    std::vector<std::shared_ptr<tikvpb::BatchCommandsRequest_Request>> requests_;
    std::vector<RequestId> request_ids_;
    
    // 转发请求映射：主机地址 -> 批量请求
    std::map<std::string, std::shared_ptr<tikvpb::BatchCommandsRequest>> forwarding_requests_;
    
    // 最新请求开始时间
    std::atomic<TimePoint> latest_request_start_time_;
    
    // 线程安全保护
    mutable std::mutex mutex_;
    
    // 内部辅助方法
    void clear_internal_state();
    void process_entries(const std::vector<BatchCommandsEntryPtr>& entries_to_process,
                        int64_t& normal_count,
                        std::function<void(RequestId, BatchCommandsEntryPtr)> collect_callback);
    void add_normal_request(RequestId request_id, 
                          std::shared_ptr<tikvpb::BatchCommandsRequest_Request> request);
    void add_forwarding_request(const std::string& forwarded_host,
                              RequestId request_id,
                              std::shared_ptr<tikvpb::BatchCommandsRequest_Request> request);
    BatchResult create_batch_result();
};

} // namespace tikv