# Performance benchmark tests
cmake_minimum_required(VERSION 3.16)

# Create performance benchmark executable
add_executable(benchmark_tests 
    benchmark_tests.cpp
    benchmark_main.cpp
)

# Link benchmark tests with required libraries
target_link_libraries(benchmark_tests
    ${GTEST_LIBRARIES}
    ${GRPC_LIBRARIES}
    ${Protobuf_LIBRARIES}
    tikv_client_cpp
    pthread
)

# Include necessary headers
target_include_directories(benchmark_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/src
    ${GTEST_INCLUDE_DIRS}
    ${GRPC_INCLUDE_DIRS}
    ${Protobuf_INCLUDE_DIRS}
)

# Set C++17 standard
set_target_properties(benchmark_tests PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
)

# Add benchmark test to CTest
add_test(NAME BenchmarkTests COMMAND benchmark_tests)