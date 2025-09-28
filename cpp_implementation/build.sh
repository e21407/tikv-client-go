#!/bin/bash

# 构建脚本用于测试和编译 C++ TiKV 批量客户端

set -e

# 颜色定义
RED='\033[0;31m'
GREEN='\033[0;32m' 
YELLOW='\033[1;33m'
NC='\033[0m' # No Color

# 项目根目录
PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${PROJECT_ROOT}/build"

echo -e "${GREEN}TiKV C++ Batch Client Build Script${NC}"
echo "Project root: ${PROJECT_ROOT}"

# 检查依赖
check_dependencies() {
    echo -e "${YELLOW}Checking dependencies...${NC}"
    
    # 检查 CMake
    if ! command -v cmake &> /dev/null; then
        echo -e "${RED}Error: CMake is not installed${NC}"
        exit 1
    fi
    echo "CMake: $(cmake --version | head -n1)"
    
    # 检查 protoc
    if ! command -v protoc &> /dev/null; then
        echo -e "${RED}Error: protoc is not installed${NC}"
        exit 1
    fi
    echo "Protoc: $(protoc --version)"
    
    # 检查 grpc_cpp_plugin
    if ! command -v grpc_cpp_plugin &> /dev/null; then
        echo -e "${RED}Error: grpc_cpp_plugin is not installed${NC}"
        exit 1
    fi
    echo "gRPC C++ plugin: $(which grpc_cpp_plugin)"
    
    echo -e "${GREEN}All dependencies found${NC}"
}

# 清理构建目录
clean_build() {
    echo -e "${YELLOW}Cleaning build directory...${NC}"
    rm -rf "${BUILD_DIR}"
}

# 创建构建目录
create_build_dir() {
    echo -e "${YELLOW}Creating build directory...${NC}"
    mkdir -p "${BUILD_DIR}"
    cd "${BUILD_DIR}"
}

# 配置构建
configure_build() {
    echo -e "${YELLOW}Configuring build with CMake...${NC}"
    cmake "${PROJECT_ROOT}" \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
}

# 编译项目
build_project() {
    echo -e "${YELLOW}Building project...${NC}"
    make -j$(nproc)
}

# 运行测试
run_tests() {
    echo -e "${YELLOW}Running tests...${NC}"
    if [ -f "${BUILD_DIR}/tests/unit_tests" ]; then
        ./tests/unit_tests
    else
        echo -e "${YELLOW}No unit tests found, skipping...${NC}"
    fi
}

# 主函数
main() {
    case "${1:-build}" in
        "clean")
            clean_build
            ;;
        "deps")
            check_dependencies
            ;;
        "build")
            check_dependencies
            clean_build
            create_build_dir
            configure_build
            build_project
            echo -e "${GREEN}Build completed successfully!${NC}"
            ;;
        "test")
            check_dependencies
            create_build_dir
            configure_build
            build_project
            run_tests
            ;;
        "all")
            check_dependencies
            clean_build
            create_build_dir
            configure_build
            build_project
            run_tests
            echo -e "${GREEN}All tasks completed successfully!${NC}"
            ;;
        *)
            echo "Usage: $0 {clean|deps|build|test|all}"
            echo "  clean - Clean build directory"
            echo "  deps  - Check dependencies"
            echo "  build - Build the project (default)"
            echo "  test  - Build and run tests"
            echo "  all   - Clean, build and test"
            exit 1
            ;;
    esac
}

main "$@"