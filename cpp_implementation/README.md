# TiKV C++ Client - 批量请求聚合实现

## 项目简介

本项目是基于 TiKV Go Client 请求聚合机制的 C++ 重新实现，专注于核心的批量聚合功能。实现了高效的优先级队列、智能批量构建器和完整的测试框架。

## 核心特性

- 🚀 **高性能优先级队列**：基于堆实现，支持 O(log n) 插入和提取
- 📦 **智能批量聚合**：动态批量大小和超时控制
- ⚡ **异步/同步双模式**：支持阻塞和非阻塞处理方式
- 🛡️ **容错机制**：完整的错误处理和恢复能力
- 🧪 **全面测试覆盖**：单元测试、集成测试、性能测试、容错测试

## 项目结构

```
cpp_implementation/
├── include/              # 头文件
│   ├── common/
│   │   └── types.h      # 通用类型定义
│   └── tikv/
│       ├── batch_commands_entry.h     # 请求条目封装
│       ├── priority_queue.h           # 优先级队列
│       ├── batch_commands_builder.h   # 批量构建器
│       ├── batch_connection.h         # 连接管理
│       └── batch_commands_client.h    # gRPC 客户端
├── src/                  # 源代码实现
├── tests/                # 测试代码
│   ├── unit/            # 单元测试
│   ├── integration/     # 集成测试
│   ├── performance/     # 性能基准测试
│   └── fault_tolerance/ # 故障容错测试
├── examples/             # 示例程序
└── docs/                # 文档
```

## 构建依赖

- **C++17** 或更高版本
- **CMake** 3.16+
- **gRPC** 和 **Protobuf**
- **GoogleTest**（可选，用于测试）

## 构建指令

```bash
# 创建构建目录
mkdir build && cd build

# 配置 CMake
cmake ..

# 编译项目
make -j$(nproc)

# 运行测试
make test
```

## 快速开始

### 基本使用示例

```cpp
#include "tikv/priority_queue.h"
#include "tikv/batch_commands_builder.h"
#include "common/types.h"

// 创建配置
auto config = std::make_shared<Config>();
config->max_batch_size = 100;
config->batch_wait_size = 16;
config->batch_wait_timeout_ms = 10;

// 创建优先级队列
PriorityQueue queue(config);

// 创建批量构建器
BatchCommandsBuilder builder(config);

// 添加请求
auto entry = std::make_shared<BatchCommandsEntry>(
    std::make_shared<tikvrpc::Request>(),
    CommandPriority::Normal,
    false  // 同步模式
);
queue.push(entry);

// 收集和构建批量请求
std::vector<std::shared_ptr<BatchCommandsEntry>> entries;
int collected = builder.collect_requests(queue, entries, 16);
if (collected > 0) {
    auto batch = builder.build_batch_commands(entries);
    // 发送批量请求...
}
```

### 运行示例程序

```bash
# 编译后运行功能演示
./examples/batch_demo

# 运行简单客户端示例
./examples/simple_client
```

## 测试执行

### 运行所有测试

```bash
# 基本功能测试
./tests/unit_tests

# 集成测试
./tests/integration_tests

# 性能基准测试
./tests/performance/benchmark_tests

# 故障容错测试
./tests/fault_tolerance/fault_tests
```

### 测试覆盖范围

- **单元测试**：优先级队列、批量构建器、请求条目等核心组件
- **集成测试**：端到端批量处理流程验证
- **性能测试**：吞吐量、延迟、并发性能验证
- **容错测试**：异常处理、内存泄漏、边界条件验证

## 性能指标

| 指标 | 目标值 | 说明 |
|------|--------|------|
| 优先级队列吞吐量 | >50万 ops/sec | 插入和提取操作 |
| 批量构建吞吐量 | >1000 batches/sec | 批量请求构建 |
| 并发处理能力 | >35万 ops/sec | 8线程并发场景 |
| P95 延迟 | <100 微秒 | 端到端处理延迟 |
| 内存使用 | <1KB/请求 | 单个请求内存占用 |

## 设计原则

1. **简洁性**：专注核心批量聚合功能，避免过度工程化
2. **性能**：高效的数据结构和算法实现
3. **安全性**：线程安全和内存安全保证
4. **可测试性**：完整的测试覆盖和验证框架
5. **可维护性**：清晰的代码结构和文档

## 许可证

本项目遵循 Apache 2.0 许可证。

## 贡献指南

欢迎提交 Issue 和 Pull Request 来改进项目。请确保：

1. 代码符合 C++17 标准
2. 添加适当的单元测试
3. 更新相关文档
4. 遵循现有的代码风格

## 联系方式

如有问题或建议，请通过 GitHub Issues 与我们联系。