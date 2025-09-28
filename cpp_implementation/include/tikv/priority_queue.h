#pragma once

#include <vector>
#include <memory>
#include <mutex>
#include <algorithm>
#include "common/types.h"
#include "tikv/batch_commands_entry.h"

namespace tikv {

/**
 * PriorityQueue 是一个线程安全的优先级队列实现
 * 基于堆数据结构，支持按优先级提取元素
 * 高优先级的元素会被优先处理
 */
class PriorityQueue {
public:
    PriorityQueue();
    ~PriorityQueue() = default;
    
    // 禁用拷贝构造和拷贝赋值
    PriorityQueue(const PriorityQueue&) = delete;
    PriorityQueue& operator=(const PriorityQueue&) = delete;
    
    // 允许移动构造和移动赋值
    PriorityQueue(PriorityQueue&&) = default;  
    PriorityQueue& operator=(PriorityQueue&&) = default;

    /**
     * 向队列中添加一个元素
     * @param entry 要添加的 BatchCommandsEntry
     */
    void push(BatchCommandsEntryPtr entry);
    
    /**
     * 获取队列长度
     * @return 队列中的元素数量
     */
    size_t size() const;
    
    /**
     * 检查队列是否为空
     * @return 如果队列为空返回 true，否则返回 false
     */
    bool empty() const;
    
    /**
     * 获取最高优先级
     * @return 队列中最高优先级的值，如果队列为空返回 0
     */
    Priority highest_priority() const;
    
    /**
     * 从队列中提取指定数量的最高优先级元素
     * @param n 要提取的元素数量
     * @return 提取的元素向量，按优先级降序排列
     */
    std::vector<BatchCommandsEntryPtr> take(size_t n);
    
    /**
     * 获取队列中的所有元素（不保证顺序）
     * 主要用于调试和测试
     * @return 所有元素的向量
     */
    std::vector<BatchCommandsEntryPtr> all() const;
    
    /**
     * 清理已取消的元素
     * 遍历队列，移除所有被标记为取消的元素
     */
    void clean_cancelled();
    
    /**
     * 重置队列
     * 清空队列中的所有元素
     */
    void reset();

private:
    // 内部使用的堆容器
    std::vector<BatchCommandsEntryPtr> heap_;
    
    // 保护队列的互斥锁
    mutable std::mutex mutex_;
    
    // 比较函数，用于维护最大堆（高优先级在顶部）
    struct EntryComparator {
        bool operator()(const BatchCommandsEntryPtr& a, const BatchCommandsEntryPtr& b) const {
            // 返回 true 如果 a 的优先级低于 b（用于最大堆）
            return a->priority() < b->priority();
        }
    };
    
    // 内部辅助方法
    void make_heap();
    void push_heap(BatchCommandsEntryPtr entry);
    BatchCommandsEntryPtr pop_heap();
    void remove_cancelled_entries();
};

} // namespace tikv