#pragma once

#include <string>
#include <chrono>
#include <sstream>
#include <iomanip>
#include "types.h"

namespace tikv {
namespace utils {

// 时间工具函数
class TimeUtils {
public:
    static TimePoint now() {
        return std::chrono::steady_clock::now();
    }
    
    static Duration since(const TimePoint& start) {
        return std::chrono::duration_cast<Duration>(now() - start);
    }
    
    static std::string format_duration(const Duration& duration) {
        auto microseconds = std::chrono::duration_cast<std::chrono::microseconds>(duration).count();
        if (microseconds < 1000) {
            return std::to_string(microseconds) + "µs";
        }
        auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(duration).count();
        if (milliseconds < 1000) {
            return std::to_string(milliseconds) + "ms";
        }
        auto seconds = duration.count();
        return std::to_string(seconds) + "s";
    }
};

// 字符串工具函数
class StringUtils {
public:
    static std::string to_lower(const std::string& str) {
        std::string result = str;
        std::transform(result.begin(), result.end(), result.begin(), ::tolower);
        return result;
    }
    
    static std::string to_upper(const std::string& str) {
        std::string result = str;
        std::transform(result.begin(), result.end(), result.begin(), ::toupper);
        return result;
    }
    
    static std::vector<std::string> split(const std::string& str, char delimiter) {
        std::vector<std::string> tokens;
        std::stringstream ss(str);
        std::string token;
        
        while (std::getline(ss, token, delimiter)) {
            tokens.push_back(token);
        }
        
        return tokens;
    }
    
    static std::string join(const std::vector<std::string>& strings, const std::string& delimiter) {
        if (strings.empty()) {
            return "";
        }
        
        std::ostringstream oss;
        oss << strings[0];
        for (size_t i = 1; i < strings.size(); ++i) {
            oss << delimiter << strings[i];
        }
        
        return oss.str();
    }
};

// 数学工具函数
class MathUtils {
public:
    template<typename T>
    static T clamp(T value, T min_val, T max_val) {
        return std::max(min_val, std::min(value, max_val));
    }
    
    static double exponential_moving_average(double current_value, double new_value, double weight) {
        return weight * new_value + (1.0 - weight) * current_value;
    }
};

// 内存工具函数
class MemoryUtils {
public:
    static size_t get_memory_usage() {
        // 简化实现，实际可能需要平台特定的代码
        return 0;
    }
    
    template<typename T>
    static std::shared_ptr<T> make_shared_with_deleter(T* ptr, std::function<void(T*)> deleter) {
        return std::shared_ptr<T>(ptr, deleter);
    }
};

// 随机数工具函数
class RandomUtils {
public:
    static double random_double(double min = 0.0, double max = 1.0) {
        static thread_local std::random_device rd;
        static thread_local std::mt19937 gen(rd());
        std::uniform_real_distribution<double> dis(min, max);
        return dis(gen);
    }
    
    static int random_int(int min, int max) {
        static thread_local std::random_device rd;
        static thread_local std::mt19937 gen(rd());
        std::uniform_int_distribution<int> dis(min, max);
        return dis(gen);
    }
};

// 线程工具函数
class ThreadUtils {
public:
    static std::string get_thread_id() {
        std::ostringstream oss;
        oss << std::this_thread::get_id();
        return oss.str();
    }
    
    static void sleep_for(const Duration& duration) {
        std::this_thread::sleep_for(duration);
    }
    
    static void yield() {
        std::this_thread::yield();
    }
};

} // namespace utils
} // namespace tikv