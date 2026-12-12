# 把推流进程一侧的 hostctl 客户端（src/host/）接进一个 CMake 目标：Sunshine 的补丁只调 onedesk_host_add，代码和规则都留在 src/。
# 依赖 Qt 6 的 Core、Network、Grpc、Protobuf（实验 E10）；代码生成器要能找到 Qt6ProtobufTools、Qt6GrpcTools
# （MSYS2 静态 Qt 里没有，用同版本 qt6-grpc 包的：-DQT_HOST_PATH=/ucrt64，见 tools/build/sunshine.sh）。
#
# 为什么先编成单独的静态库 onedesk_host 再链进去：Sunshine 对 sunshine 目标用的是不带 PRIVATE/PUBLIC 的老式
# target_link_libraries，而 qt_add_protobuf / qt_add_grpc 内部用带关键字的写法，CMake 不允许同一目标混用。
set(ONEDESK_HOST_DIR "${CMAKE_CURRENT_LIST_DIR}")
set(ONEDESK_PROTO_DIR "${CMAKE_CURRENT_LIST_DIR}/../protocol")

function(onedesk_host_add target)
    if(NOT TARGET onedesk_host)
        find_package(Qt6 REQUIRED COMPONENTS Core Network Protobuf Grpc ProtobufTools GrpcTools)
        add_library(onedesk_host STATIC "${ONEDESK_HOST_DIR}/onedesk_host.cpp" "${ONEDESK_HOST_DIR}/onedesk_host.h")
        target_compile_features(onedesk_host PUBLIC cxx_std_20)
        target_include_directories(onedesk_host PUBLIC "${ONEDESK_HOST_DIR}")
        qt_add_protobuf(onedesk_host PROTO_FILES "${ONEDESK_PROTO_DIR}/hostctl.proto" PROTO_INCLUDES "${ONEDESK_PROTO_DIR}")
        qt_add_grpc(onedesk_host CLIENT PROTO_FILES "${ONEDESK_PROTO_DIR}/hostctl.proto" PROTO_INCLUDES "${ONEDESK_PROTO_DIR}")
        # PRIVATE：Qt 会给链它的目标加 UNICODE、_UNICODE 等编译定义，传到 Sunshine 会把它的 Windows 代码编坏；
        # 静态库的 PRIVATE 依赖仍会作为“只链接”传给最终的 exe。头文件 onedesk_host.h 里没有 Qt 类型，不需要 Qt 的头文件路径。
        target_link_libraries(onedesk_host PRIVATE Qt6::Core Qt6::Network Qt6::Protobuf Qt6::Grpc)
        target_compile_definitions(onedesk_host INTERFACE ONEDESK_HOST=1)
        if(APPLE)
            # 推流进程自己查、自己登记屏幕录制和辅助功能（需求 003）：只用 C 接口，所以是 .cpp
            target_sources(onedesk_host PRIVATE "${ONEDESK_HOST_DIR}/onedesk_host_mac.cpp" "${ONEDESK_HOST_DIR}/onedesk_host_mac.h")
            target_link_libraries(onedesk_host PRIVATE "-framework ApplicationServices" "-framework CoreGraphics" "-framework CoreFoundation" "-framework IOKit")
        endif()
    endif()
    target_link_libraries(${target} onedesk_host)  # 老式写法，和 Sunshine 一致
endfunction()
