# Fault tolerance tests
cmake_minimum_required(VERSION 3.16)

# Create fault tolerance test executable
add_executable(fault_tests 
    fault_tests.cpp
    fault_main.cpp
)

# Link fault tests with required libraries  
target_link_libraries(fault_tests
    ${GTEST_LIBRARIES}
    ${GRPC_LIBRARIES}
    ${Protobuf_LIBRARIES}
    tikv_client_cpp
    pthread
)

# Include necessary headers
target_include_directories(fault_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/src
    ${GTEST_INCLUDE_DIRS}
    ${GRPC_INCLUDE_DIRS}
    ${Protobuf_INCLUDE_DIRS}
)

# Set C++17 standard
set_target_properties(fault_tests PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
)

# Add fault tolerance test to CTest
add_test(NAME FaultToleranceTests COMMAND fault_tests)