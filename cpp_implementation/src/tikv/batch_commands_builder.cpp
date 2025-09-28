#include "tikv/batch_commands_builder.h"
#include "common/utils.h"
#include <algorithm>

// 前向声明，实际需要包含生成的 protobuf 头文件
// #include "tikvpb.pb.h"

namespace tikv {

BatchCommandsBuilder::BatchCommandsBuilder(size_t max_batch_size)
    : max_batch_size_(max_batch_size)
    , entries_(std::make_unique<PriorityQueue>())
    , latest_request_start_time_(TimePoint{}) {
    
    // 预分配容器空间以避免频繁重新分配
    requests_.reserve(max_batch_size_);
    request_ids_.reserve(max_batch_size_);
}

void BatchCommandsBuilder::push(BatchCommandsEntryPtr entry) {
    if (!entry) {
        return; // 忽略空指针
    }
    
    std::lock_guard<std::mutex> lock(mutex_);
    
    entries_->push(entry);
    
    // 更新最新请求开始时间
    if (entry->start_time() > latest_request_start_time_.load()) {
        latest_request_start_time_.store(entry->start_time());
    }
}

size_t BatchCommandsBuilder::size() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return entries_->size();
}

bool BatchCommandsBuilder::empty() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return entries_->empty();
}

bool BatchCommandsBuilder::has_high_priority_task() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return entries_->highest_priority() >= HIGH_PRIORITY_THRESHOLD;
}

TimePoint BatchCommandsBuilder::latest_request_start_time() const {
    return latest_request_start_time_.load();
}

BatchResult BatchCommandsBuilder::build_with_limit(int64_t limit,
                                                   std::function<void(RequestId, BatchCommandsEntryPtr)> collect_callback) {
    std::lock_guard<std::mutex> lock(mutex_);
    
    if (entries_->empty()) {
        return BatchResult{}; // 返回空结果
    }
    
    int64_t normal_count = 0;
    
    // 循环处理请求，直到达到限制或没有更多请求
    while ((normal_count < limit && !entries_->empty()) || has_high_priority_task()) {
        // 计算本次提取的数量
        size_t n = static_cast<size_t>(limit);
        if (limit == 0) {
            n = 1; // 至少提取一个
        }
        
        // 从优先级队列中提取请求
        auto entries_to_process = entries_->take(n);
        if (entries_to_process.empty()) {
            break;
        }
        
        // 处理提取的请求
        process_entries(entries_to_process, normal_count, collect_callback);
    }
    
    return create_batch_result();
}

void BatchCommandsBuilder::cancel_all(const std::exception& error) {
    std::lock_guard<std::mutex> lock(mutex_);
    
    // 获取所有条目
    auto all_entries = entries_->all();
    for (auto& entry : all_entries) {
        if (entry) {
            entry->set_error(error);
        }
    }
    
    // 重置队列
    entries_->reset();
}

void BatchCommandsBuilder::reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    
    // 清理已取消的条目
    entries_->clean_cancelled();
    
    // 清理内部状态
    clear_internal_state();
}

void BatchCommandsBuilder::clear_internal_state() {
    // 清空请求向量，但不释放容量
    for (auto& request : requests_) {
        request.reset();
    }
    requests_.clear();
    request_ids_.clear();
    
    // 清空转发请求映射
    forwarding_requests_.clear();
}

void BatchCommandsBuilder::process_entries(const std::vector<BatchCommandsEntryPtr>& entries_to_process,
                                         int64_t& normal_count,
                                         std::function<void(RequestId, BatchCommandsEntryPtr)> collect_callback) {
    for (const auto& entry : entries_to_process) {
        if (!entry || entry->is_cancelled()) {
            continue; // 跳过空指针或已取消的条目
        }
        
        // 检查优先级，高优先级任务不计入并发限制
        if (entry->priority() < HIGH_PRIORITY_THRESHOLD) {
            normal_count++;
        }
        
        // 分配请求ID
        RequestId request_id = id_allocator_.fetch_add(1);
        
        // 调用收集回调（如果提供）
        if (collect_callback) {
            collect_callback(request_id, entry);
        }
        
        // 根据转发主机决定添加到普通请求还是转发请求
        auto request = entry->request();
        if (entry->forwarded_host().empty()) {
            add_normal_request(request_id, request);
        } else {
            add_forwarding_request(entry->forwarded_host(), request_id, request);
        }
    }
}

void BatchCommandsBuilder::add_normal_request(RequestId request_id,
                                            std::shared_ptr<tikvpb::BatchCommandsRequest_Request> request) {
    request_ids_.push_back(request_id);
    requests_.push_back(request);
}

void BatchCommandsBuilder::add_forwarding_request(const std::string& forwarded_host,
                                                RequestId request_id,
                                                std::shared_ptr<tikvpb::BatchCommandsRequest_Request> request) {
    auto it = forwarding_requests_.find(forwarded_host);
    if (it == forwarding_requests_.end()) {
        // 创建新的批量请求
        auto batch_request = std::make_shared<tikvpb::BatchCommandsRequest>();
        forwarding_requests_[forwarded_host] = batch_request;
        it = forwarding_requests_.find(forwarded_host);
    }
    
    // TODO: 添加请求到 protobuf 批量请求
    // it->second->add_request_ids(request_id);
    // it->second->add_requests()->CopyFrom(*request);
}

BatchResult BatchCommandsBuilder::create_batch_result() {
    BatchResult result;
    
    // 创建普通请求
    if (!requests_.empty()) {
        auto normal_request = std::make_shared<tikvpb::BatchCommandsRequest>();
        // TODO: 填充 protobuf 请求
        // for (size_t i = 0; i < requests_.size(); ++i) {
        //     normal_request->add_request_ids(request_ids_[i]);
        //     normal_request->add_requests()->CopyFrom(*requests_[i]);
        // }
        result.normal_request = normal_request;
    }
    
    // 复制转发请求
    result.forwarding_requests = forwarding_requests_;
    
    // 设置总请求数
    result.total_requests = requests_.size();
    for (const auto& pair : forwarding_requests_) {
        // TODO: 获取实际请求数量
        // result.total_requests += pair.second->requests_size();
    }
    
    return result;
}

} // namespace tikv