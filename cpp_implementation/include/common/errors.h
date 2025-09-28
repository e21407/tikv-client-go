#pragma once

#include <stdexcept>
#include <string>
#include "types.h"

namespace tikv {

// 基础异常类
class TiKVException : public std::runtime_error {
public:
    explicit TiKVException(const std::string& message)
        : std::runtime_error(message), error_type_(ErrorType::INTERNAL_ERROR) {}
    
    TiKVException(ErrorType type, const std::string& message)
        : std::runtime_error(message), error_type_(type) {}
    
    ErrorType error_type() const { return error_type_; }

private:
    ErrorType error_type_;
};

// 网络错误
class NetworkError : public TiKVException {
public:
    explicit NetworkError(const std::string& message)
        : TiKVException(ErrorType::NETWORK_ERROR, "Network error: " + message) {}
};

// 超时错误
class TimeoutError : public TiKVException {
public:
    explicit TimeoutError(const std::string& message)
        : TiKVException(ErrorType::TIMEOUT_ERROR, "Timeout error: " + message) {}
};

// 取消错误
class CanceledError : public TiKVException {
public:
    explicit CanceledError(const std::string& message)
        : TiKVException(ErrorType::CANCELED_ERROR, "Canceled error: " + message) {}
};

// 协议错误
class ProtocolError : public TiKVException {
public:
    explicit ProtocolError(const std::string& message)
        : TiKVException(ErrorType::PROTOCOL_ERROR, "Protocol error: " + message) {}
};

// 连接关闭错误
class ConnectionClosedError : public TiKVException {
public:
    explicit ConnectionClosedError(const std::string& message)
        : TiKVException(ErrorType::CONNECTION_CLOSED, "Connection closed: " + message) {}
};

// 无效请求错误
class InvalidRequestError : public TiKVException {
public:
    explicit InvalidRequestError(const std::string& message)
        : TiKVException(ErrorType::INVALID_REQUEST, "Invalid request: " + message) {}
};

// 服务器错误
class ServerError : public TiKVException {
public:
    explicit ServerError(const std::string& message)
        : TiKVException(ErrorType::SERVER_ERROR, "Server error: " + message) {}
};

// 错误工厂函数
inline std::exception_ptr make_error(ErrorType type, const std::string& message) {
    switch (type) {
        case ErrorType::NETWORK_ERROR:
            return std::make_exception_ptr(NetworkError(message));
        case ErrorType::TIMEOUT_ERROR:
            return std::make_exception_ptr(TimeoutError(message));
        case ErrorType::CANCELED_ERROR:
            return std::make_exception_ptr(CanceledError(message));
        case ErrorType::PROTOCOL_ERROR:
            return std::make_exception_ptr(ProtocolError(message));
        case ErrorType::CONNECTION_CLOSED:
            return std::make_exception_ptr(ConnectionClosedError(message));
        case ErrorType::INVALID_REQUEST:
            return std::make_exception_ptr(InvalidRequestError(message));
        case ErrorType::SERVER_ERROR:
            return std::make_exception_ptr(ServerError(message));
        default:
            return std::make_exception_ptr(TiKVException(type, message));
    }
}

} // namespace tikv