# 示例程序 CMakeLists.txt

# 简单批量客户端示例
add_executable(simple_client simple_client.cpp)
target_link_libraries(simple_client tikv_batch_client)

# 批量聚合功能演示
add_executable(batch_demo batch_demo.cpp)
target_link_libraries(batch_demo tikv_batch_client)

# 安装示例程序
install(TARGETS simple_client batch_demo
    RUNTIME DESTINATION bin/examples
)