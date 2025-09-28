#include "tikv/priority_queue.h"
#include <algorithm>

namespace tikv {

PriorityQueue::PriorityQueue() {
    // 预分配一些空间以避免频繁重新分配
    heap_.reserve(128);
}

void PriorityQueue::push(BatchCommandsEntryPtr entry) {
    if (!entry) {
        return; // 忽略空指针
    }
    
    std::lock_guard<std::mutex> lock(mutex_);
    push_heap(std::move(entry));
}

size_t PriorityQueue::size() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return heap_.size();
}

bool PriorityQueue::empty() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return heap_.empty();
}

Priority PriorityQueue::highest_priority() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (heap_.empty()) {
        return 0;
    }
    return heap_.front()->priority();
}

std::vector<BatchCommandsEntryPtr> PriorityQueue::take(size_t n) {
    std::lock_guard<std::mutex> lock(mutex_);
    
    if (n == 0 || heap_.empty()) {
        return {};
    }
    
    // 限制提取数量不超过队列大小
    n = std::min(n, heap_.size());
    
    std::vector<BatchCommandsEntryPtr> result;
    result.reserve(n);
    
    // 提取 n 个最高优先级的元素
    for (size_t i = 0; i < n && !heap_.empty(); ++i) {
        result.push_back(pop_heap());
    }
    
    return result;
}

std::vector<BatchCommandsEntryPtr> PriorityQueue::all() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return heap_; // 返回堆的副本
}

void PriorityQueue::clean_cancelled() {
    std::lock_guard<std::mutex> lock(mutex_);
    remove_cancelled_entries();
}

void PriorityQueue::reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    heap_.clear();
}

void PriorityQueue::make_heap() {
    std::make_heap(heap_.begin(), heap_.end(), EntryComparator{});
}

void PriorityQueue::push_heap(BatchCommandsEntryPtr entry) {
    heap_.push_back(std::move(entry));
    std::push_heap(heap_.begin(), heap_.end(), EntryComparator{});
}

BatchCommandsEntryPtr PriorityQueue::pop_heap() {
    if (heap_.empty()) {
        return nullptr;
    }
    
    std::pop_heap(heap_.begin(), heap_.end(), EntryComparator{});
    auto result = std::move(heap_.back());
    heap_.pop_back();
    return result;
}

void PriorityQueue::remove_cancelled_entries() {
    // 使用 std::remove_if 移除已取消的元素
    auto new_end = std::remove_if(heap_.begin(), heap_.end(),
        [](const BatchCommandsEntryPtr& entry) {
            return entry && entry->is_cancelled();
        });
    
    // 实际删除元素
    heap_.erase(new_end, heap_.end());
    
    // 重新构建堆
    if (!heap_.empty()) {
        make_heap();
    }
}

} // namespace tikv