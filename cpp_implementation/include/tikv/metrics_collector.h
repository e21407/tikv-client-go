#pragma once

#include <atomic>
#include <mutex>
#include <vector>
#include <chrono>
#include <memory>
#include "common/types.h"

namespace tikv {

/**
 * 性能指标历史数据点
 */
struct MetricDataPoint {
    TimePoint timestamp;
    double value;
    
    MetricDataPoint(double val) : timestamp(std::chrono::steady_clock::now()), value(val) {}
};

/**
 * 滑动窗口统计器
 */
class SlidingWindowStats {
public:
    explicit SlidingWindowStats(Duration window_size = std::chrono::minutes(1));
    
    void record(double value);
    double get_average() const;
    double get_p99() const;
    double get_max() const;
    size_t get_count() const;
    
private:
    Duration window_size_;
    mutable std::mutex mutex_;
    std::vector<MetricDataPoint> data_points_;
    
    void cleanup_old_data() const;
};

/**
 * MetricsCollector 收集和维护性能指标
 * 支持实时统计和历史数据分析
 */
class MetricsCollector {
public:
    /**
     * 构造函数
     * @param target_address 目标地址，用于标识指标来源
     */
    explicit MetricsCollector(const std::string& target_address);
    
    ~MetricsCollector() = default;
    
    // 禁用拷贝和移动
    MetricsCollector(const MetricsCollector&) = delete;
    MetricsCollector& operator=(const MetricsCollector&) = delete;
    MetricsCollector(MetricsCollector&&) = delete;
    MetricsCollector& operator=(MetricsCollector&&) = delete;

    /**
     * 记录批量大小
     * @param size 批量中的请求数量
     */
    void record_batch_size(size_t size);
    
    /**
     * 记录等待时间
     * @param duration 请求在队列中的等待时间
     */
    void record_wait_duration(Duration duration);
    
    /**
     * 记录发送延迟
     * @param duration 从请求开始到发送完成的时间
     */
    void record_send_latency(Duration duration);
    
    /**
     * 记录接收延迟
     * @param duration 从发送到接收响应的时间
     */
    void record_recv_latency(Duration duration);
    
    /**
     * 记录总延迟
     * @param duration 端到端延迟时间
     */
    void record_total_latency(Duration duration);
    
    /**
     * 增加错误计数
     * @param error_type 错误类型
     */
    void increment_error_count(ErrorType error_type);
    
    /**
     * 增加请求计数
     */
    void increment_request_count();
    
    /**
     * 增加响应计数
     */
    void increment_response_count();
    
    /**
     * 记录活跃连接数
     * @param count 当前活跃连接数
     */
    void record_active_connections(size_t count);
    
    /**
     * 记录待处理请求数
     * @param count 当前待处理请求数
     */
    void record_pending_requests(size_t count);
    
    /**
     * 增加重连计数
     */
    void increment_reconnect_count();
    
    /**
     * 记录内存使用量
     * @param bytes 内存使用字节数
     */
    void record_memory_usage(size_t bytes);
    
    /**
     * 记录CPU使用率
     * @param percentage CPU使用百分比
     */
    void record_cpu_usage(double percentage);
    
    /**
     * 获取当前性能指标快照
     * @return 当前的性能指标
     */
    Metrics get_current_metrics() const;
    
    /**
     * 重置所有指标
     */
    void reset_metrics();
    
    /**
     * 获取目标地址
     * @return 目标服务器地址
     */
    const std::string& target_address() const { return target_address_; }

private:
    // 目标地址
    std::string target_address_;
    
    // 计数器（原子操作）
    std::atomic<uint64_t> total_requests_{0};
    std::atomic<uint64_t> total_responses_{0};
    std::atomic<uint64_t> total_errors_{0};
    std::atomic<uint64_t> reconnect_count_{0};
    
    // 当前状态（原子操作）
    std::atomic<size_t> active_connections_{0};
    std::atomic<size_t> pending_requests_{0};
    std::atomic<size_t> memory_usage_{0};
    std::atomic<double> cpu_usage_{0.0};
    
    // 错误类型计数
    mutable std::mutex error_mutex_;
    std::map<ErrorType, uint64_t> error_counts_;
    
    // 延迟统计（滑动窗口）
    std::unique_ptr<SlidingWindowStats> batch_size_stats_;
    std::unique_ptr<SlidingWindowStats> wait_duration_stats_;
    std::unique_ptr<SlidingWindowStats> send_latency_stats_;
    std::unique_ptr<SlidingWindowStats> recv_latency_stats_;
    std::unique_ptr<SlidingWindowStats> total_latency_stats_;
    
    // QPS 计算
    mutable std::mutex qps_mutex_;
    std::vector<TimePoint> request_timestamps_;
    TimePoint last_qps_calculation_;
    double cached_qps_{0.0};
    
    // 辅助方法
    void cleanup_old_timestamps() const;
    double calculate_qps() const;
    Duration to_duration(const std::chrono::steady_clock::duration& d) const;
};

} // namespace tikv