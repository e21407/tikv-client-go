#include <iostream>
#include <vector>
#include <string>
#include <functional>

// 简单的测试框架
struct TestCase {
    std::string name;
    std::function<bool()> test_func;
};

static std::vector<TestCase> g_tests;

// 注册测试用例
void register_test(const std::string& name, std::function<bool()> test_func) {
    g_tests.push_back({name, test_func});
}

// 运行所有测试
int main() {
    std::cout << "运行简单单元测试..." << std::endl;
    std::cout << "====================" << std::endl;
    
    // 声明外部测试函数
    extern void register_priority_queue_tests();
    extern void register_batch_commands_entry_tests();
    extern void register_batch_commands_builder_tests();
    
    // 注册所有测试
    register_priority_queue_tests();
    register_batch_commands_entry_tests();
    register_batch_commands_builder_tests();
    
    int passed = 0;
    int failed = 0;
    
    for (const auto& test : g_tests) {
        std::cout << "运行测试: " << test.name << " ... ";
        
        try {
            if (test.test_func()) {
                std::cout << "通过" << std::endl;
                passed++;
            } else {
                std::cout << "失败" << std::endl;
                failed++;
            }
        } catch (const std::exception& e) {
            std::cout << "异常: " << e.what() << std::endl;
            failed++;
        }
    }
    
    std::cout << "\n===================" << std::endl;
    std::cout << "测试总结:" << std::endl;
    std::cout << "  通过: " << passed << std::endl;
    std::cout << "  失败: " << failed << std::endl;
    std::cout << "  总计: " << (passed + failed) << std::endl;
    
    return failed == 0 ? 0 : -1;
}