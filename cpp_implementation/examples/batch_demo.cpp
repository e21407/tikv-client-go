#include <iostream>
#include <vector>
#include <thread>
#include <chrono>
#include <future>
#include <random>

#include "tikv/batch_connection.h"
#include "tikv/batch_commands_entry.h"
#include "tikv/priority_queue.h"
#include "tikv/batch_commands_builder.h"
#include "common/types.h"
#include "common/utils.h"

using namespace tikv;

/**
 * 批量聚合功能演示程序
 * 展示请求如何被聚合和批量处理
 */
class BatchDemo {
public:
    BatchDemo() {
        std::cout << "TiKV C++ 批量聚合功能演示" << std::endl;
        std::cout << "=========================" << std::endl;
    }
    
    // 演示优先级队列功能
    void demo_priority_queue() {
        std::cout << "\n=== 优先级队列演示 ===" << std::endl;
        
        PriorityQueue queue;
        
        // 创建不同优先级的请求条目
        std::vector<BatchCommandsEntryPtr> entries;
        
        // 添加不同优先级的条目
        for (int i = 0; i < 10; ++i) {
            uint64_t priority = i % 3; // 0, 1, 2 三种优先级
            auto entry = std::make_shared<BatchCommandsEntry>(
                i + 1,                                    // request_id
                std::shared_ptr<tikvpb::BatchCommandsRequest_Request>{}, // request (空指针作为占位符)
                priority,                                 // priority
                ""                                       // forwarded_host
            );
            entries.push_back(entry);
            queue.push(entry);
            
            std::cout << "添加请求 ID=" << (i + 1) << ", 优先级=" << priority << std::endl;
        }
        
        std::cout << "队列长度: " << queue.size() << std::endl;
        std::cout << "最高优先级: " << queue.highest_priority() << std::endl;
        
        // 按优先级提取请求
        std::cout << "\n按优先级提取请求:" << std::endl;
        auto extracted = queue.take(5);
        for (const auto& entry : extracted) {
            std::cout << "提取请求 ID=" << entry->request_id() 
                      << ", 优先级=" << entry->priority() << std::endl;
        }
        
        std::cout << "提取后队列长度: " << queue.size() << std::endl;
    }
    
    // 演示批量构建器功能
    void demo_batch_builder() {
        std::cout << "\n=== 批量构建器演示 ===" << std::endl;
        
        BatchCommandsBuilder builder(10); // 最大批量大小为10
        
        // 添加多个请求
        for (int i = 0; i < 8; ++i) {
            uint64_t priority = (i >= 5) ? 15 : 5; // 后面几个是高优先级
            std::string forwarded_host = (i % 2 == 0) ? "" : "forward-host-1";
            
            auto entry = std::make_shared<BatchCommandsEntry>(
                i + 1,
                std::shared_ptr<tikvpb::BatchCommandsRequest_Request>{},
                priority,
                forwarded_host
            );
            
            builder.push(entry);
            
            std::cout << \"添加请求 ID=\" << (i + 1) 
                      << \", 优先级=\" << priority
                      << \", 转发主机='\" << forwarded_host << \"'\" << std::endl;
        }
        
        std::cout << \"\n构建器中的请求数量: \" << builder.size() << std::endl;
        std::cout << \"是否有高优先级任务: \" << (builder.has_high_priority_task() ? \"是\" : \"否\") << std::endl;
        
        // 使用并发限制构建批量请求
        std::cout << \"\n使用并发限制=3构建批量请求:\" << std::endl;
        auto batch_result = builder.build_with_limit(3, 
            [](RequestId id, BatchCommandsEntryPtr entry) {
                std::cout << \"  收集请求 ID=\" << id 
                          << \", 优先级=\" << entry->priority() 
                          << \", 转发=\" << entry->forwarded_host() << std::endl;
            }
        );
        
        std::cout << \"批量结果:\" << std::endl;
        std::cout << \"  总请求数: \" << batch_result.total_requests << std::endl;
        std::cout << \"  普通请求: \" << (batch_result.normal_request ? \"存在\" : \"不存在\") << std::endl;
        std::cout << \"  转发请求映射数量: \" << batch_result.forwarding_requests.size() << std::endl;
        
        for (const auto& [host, request] : batch_result.forwarding_requests) {
            std::cout << \"    转发主机: \" << host << std::endl;
        }
        
        std::cout << \"构建后队列剩余: \" << builder.size() << std::endl;
    }
    
    // 演示多线程并发场景
    void demo_concurrent_requests() {
        std::cout << \"\n=== 并发请求演示 ===\" << std::endl;
        
        PriorityQueue shared_queue;
        std::mutex queue_mutex;
        
        const int num_threads = 4;
        const int requests_per_thread = 5;
        
        std::vector<std::thread> threads;
        
        // 启动多个线程并发添加请求
        for (int t = 0; t < num_threads; ++t) {
            threads.emplace_back([&shared_queue, &queue_mutex, t, requests_per_thread]() {
                std::random_device rd;
                std::mt19937 gen(rd());
                std::uniform_int_distribution<> priority_dist(0, 10);
                std::uniform_int_distribution<> delay_dist(1, 50);
                
                for (int i = 0; i < requests_per_thread; ++i) {
                    // 随机延迟模拟真实请求间隔
                    std::this_thread::sleep_for(std::chrono::milliseconds(delay_dist(gen)));
                    
                    uint64_t priority = priority_dist(gen);
                    RequestId request_id = t * requests_per_thread + i + 1;
                    
                    auto entry = std::make_shared<BatchCommandsEntry>(
                        request_id,
                        std::shared_ptr<tikvpb::BatchCommandsRequest_Request>{},
                        priority,
                        \"\"
                    );
                    
                    {
                        std::lock_guard<std::mutex> lock(queue_mutex);
                        shared_queue.push(entry);
                        std::cout << \"线程 \" << t << \" 添加请求 ID=\" << request_id 
                                  << \", 优先级=\" << priority << std::endl;
                    }
                }
            });
        }
        
        // 等待所有线程完成
        for (auto& thread : threads) {
            thread.join();
        }
        
        std::cout << \"\n所有线程完成，队列中总请求数: \" << shared_queue.size() << std::endl;
        
        // 批量提取并显示结果
        std::cout << \"\n按优先级批量提取前10个请求:\" << std::endl;
        auto extracted = shared_queue.take(10);
        for (const auto& entry : extracted) {
            auto duration = utils::TimeUtils::since(entry->start_time());
            std::cout << \"请求 ID=\" << entry->request_id() 
                      << \", 优先级=\" << entry->priority()
                      << \", 等待时间=\" << utils::TimeUtils::format_duration(duration) << std::endl;
        }
    }
    
    // 演示请求生命周期
    void demo_request_lifecycle() {
        std::cout << \"\n=== 请求生命周期演示 ===\" << std::endl;
        
        // 创建一个同步请求
        auto entry = std::make_shared<BatchCommandsEntry>(
            1001,
            std::shared_ptr<tikvpb::BatchCommandsRequest_Request>{},
            5,
            \"\"
        );
        
        std::cout << \"创建请求 ID=\" << entry->request_id() << std::endl;
        std::cout << \"开始时间: \" << std::chrono::duration_cast<std::chrono::milliseconds>(
            entry->start_time().time_since_epoch()).count() << \"ms\" << std::endl;
        
        // 模拟发送延迟
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        entry->record_send_time();
        std::cout << \"记录发送时间\" << std::endl;
        
        // 模拟网络延迟
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        entry->record_recv_time();
        std::cout << \"记录接收时间\" << std::endl;
        
        // 显示延迟统计
        std::cout << \"发送延迟: \" << utils::TimeUtils::format_duration(entry->get_send_latency()) << std::endl;
        std::cout << \"接收延迟: \" << utils::TimeUtils::format_duration(entry->get_recv_latency()) << std::endl;
        std::cout << \"总延迟: \" << utils::TimeUtils::format_duration(entry->get_total_latency()) << std::endl;
        
        // 演示取消功能
        std::cout << \"\n演示请求取消:\" << std::endl;
        auto cancel_entry = std::make_shared<BatchCommandsEntry>(
            1002,
            std::shared_ptr<tikvpb::BatchCommandsRequest_Request>{},
            3,
            \"\"
        );
        
        std::cout << \"请求是否已取消: \" << (cancel_entry->is_cancelled() ? \"是\" : \"否\") << std::endl;
        cancel_entry->cancel();
        std::cout << \"执行取消操作\" << std::endl;
        std::cout << \"请求是否已取消: \" << (cancel_entry->is_cancelled() ? \"是\" : \"否\") << std::endl;
    }
    
    void run_all_demos() {
        demo_priority_queue();
        demo_batch_builder();
        demo_concurrent_requests();
        demo_request_lifecycle();
        
        std::cout << \"\n========================\" << std::endl;
        std::cout << \"所有演示完成!\" << std::endl;
    }
};

int main() {
    try {
        BatchDemo demo;
        demo.run_all_demos();
    } catch (const std::exception& e) {
        std::cerr << \"演示程序异常: \" << e.what() << std::endl;
        return -1;
    }
    
    return 0;
}"}, {"new_text": "            builder.push(entry);
            
            std::cout << \"添加请求 ID=\" << (i + 1) 
                      << \", 优先级=\" << priority
                      << \", 转发主机='\" << forwarded_host << \"'\" << std::endl;
        }
        
        std::cout << \"\n构建器中的请求数量: \" << builder.size() << std::endl;
        std::cout << \"是否有高优先级任务: \" << (builder.has_high_priority_task() ? \"是\" : \"否\") << std::endl;
        
        // 使用并发限制构建批量请求
        std::cout << \"\n使用并发限制=3构建批量请求:\" << std::endl;
        auto batch_result = builder.build_with_limit(3, 
            [](RequestId id, BatchCommandsEntryPtr entry) {
                std::cout << \"  收集请求 ID=\" << id 
                          << \", 优先级=\" << entry->priority() 
                          << \", 转发=\" << entry->forwarded_host() << std::endl;
            }
        );
        
        std::cout << \"批量结果:\" << std::endl;
        std::cout << \"  总请求数: \" << batch_result.total_requests << std::endl;
        std::cout << \"  普通请求: \" << (batch_result.normal_request ? \"存在\" : \"不存在\") << std::endl;
        std::cout << \"  转发请求映射数量: \" << batch_result.forwarding_requests.size() << std::endl;
        
        for (const auto& [host, request] : batch_result.forwarding_requests) {
            std::cout << \"    转发主机: \" << host << std::endl;
        }
        
        std::cout << \"构建后队列剩余: \" << builder.size() << std::endl;
    }
    
    // 演示多线程并发场景
    void demo_concurrent_requests() {
        std::cout << \"\n=== 并发请求演示 ===\" << std::endl;
        
        PriorityQueue shared_queue;
        std::mutex queue_mutex;
        
        const int num_threads = 4;
        const int requests_per_thread = 5;
        
        std::vector<std::thread> threads;
        
        // 启动多个线程并发添加请求
        for (int t = 0; t < num_threads; ++t) {
            threads.emplace_back([&shared_queue, &queue_mutex, t, requests_per_thread]() {
                std::random_device rd;
                std::mt19937 gen(rd());
                std::uniform_int_distribution<> priority_dist(0, 10);
                std::uniform_int_distribution<> delay_dist(1, 50);
                
                for (int i = 0; i < requests_per_thread; ++i) {
                    // 随机延迟模拟真实请求间隔
                    std::this_thread::sleep_for(std::chrono::milliseconds(delay_dist(gen)));
                    
                    uint64_t priority = priority_dist(gen);
                    RequestId request_id = t * requests_per_thread + i + 1;
                    
                    auto entry = std::make_shared<BatchCommandsEntry>(
                        request_id,
                        std::shared_ptr<tikvpb::BatchCommandsRequest_Request>{},
                        priority,
                        \"\"
                    );
                    
                    {
                        std::lock_guard<std::mutex> lock(queue_mutex);
                        shared_queue.push(entry);
                        std::cout << \"线程 \" << t << \" 添加请求 ID=\" << request_id 
                                  << \", 优先级=\" << priority << std::endl;
                    }
                }
            });
        }
        
        // 等待所有线程完成
        for (auto& thread : threads) {
            thread.join();
        }
        
        std::cout << \"\n所有线程完成，队列中总请求数: \" << shared_queue.size() << std::endl;
        
        // 批量提取并显示结果
        std::cout << \"\n按优先级批量提取前10个请求:\" << std::endl;
        auto extracted = shared_queue.take(10);
        for (const auto& entry : extracted) {
            auto duration = utils::TimeUtils::since(entry->start_time());
            std::cout << \"请求 ID=\" << entry->request_id() 
                      << \", 优先级=\" << entry->priority()
                      << \", 等待时间=\" << utils::TimeUtils::format_duration(duration) << std::endl;
        }
    }
    
    // 演示请求生命周期
    void demo_request_lifecycle() {
        std::cout << \"\n=== 请求生命周期演示 ===\" << std::endl;
        
        // 创建一个同步请求
        auto entry = std::make_shared<BatchCommandsEntry>(
            1001,
            std::shared_ptr<tikvpb::BatchCommandsRequest_Request>{},
            5,
            \"\"
        );
        
        std::cout << \"创建请求 ID=\" << entry->request_id() << std::endl;
        std::cout << \"开始时间: \" << std::chrono::duration_cast<std::chrono::milliseconds>(
            entry->start_time().time_since_epoch()).count() << \"ms\" << std::endl;
        
        // 模拟发送延迟
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        entry->record_send_time();
        std::cout << \"记录发送时间\" << std::endl;
        
        // 模拟网络延迟
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        entry->record_recv_time();
        std::cout << \"记录接收时间\" << std::endl;
        
        // 显示延迟统计
        std::cout << \"发送延迟: \" << utils::TimeUtils::format_duration(entry->get_send_latency()) << std::endl;
        std::cout << \"接收延迟: \" << utils::TimeUtils::format_duration(entry->get_recv_latency()) << std::endl;
        std::cout << \"总延迟: \" << utils::TimeUtils::format_duration(entry->get_total_latency()) << std::endl;
        
        // 演示取消功能
        std::cout << \"\n演示请求取消:\" << std::endl;
        auto cancel_entry = std::make_shared<BatchCommandsEntry>(
            1002,
            std::shared_ptr<tikvpb::BatchCommandsRequest_Request>{},
            3,
            \"\"
        );
        
        std::cout << \"请求是否已取消: \" << (cancel_entry->is_cancelled() ? \"是\" : \"否\") << std::endl;
        cancel_entry->cancel();
        std::cout << \"执行取消操作\" << std::endl;
        std::cout << \"请求是否已取消: \" << (cancel_entry->is_cancelled() ? \"是\" : \"否\") << std::endl;
    }
    
    void run_all_demos() {
        demo_priority_queue();
        demo_batch_builder();
        demo_concurrent_requests();
        demo_request_lifecycle();
        
        std::cout << \"\n========================\" << std::endl;
        std::cout << \"所有演示完成!\" << std::endl;
    }
};

int main() {
    try {
        BatchDemo demo;
        demo.run_all_demos();
    } catch (const std::exception& e) {
        std::cerr << \"演示程序异常: \" << e.what() << std::endl;
        return -1;
    }
    
    return 0;
}", "original_text": ""}]