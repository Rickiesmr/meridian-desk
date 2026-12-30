# 把推流进程一侧的 hostctl 客户端（src/host/）接进一个 CMake 目标：Sunshine 的补丁只调 meridiandesk_host_add，代码和规则都留在 src/。
# 依赖 Qt 6 的 Core、Network、Grpc、Protobuf（实验 E10）；代码生成器要能找到 Qt6ProtobufTools、Qt6GrpcTools
# （MSYS2 静态 Qt 里没有，用同版本 qt6-grpc 包的：-DQT_HOST_PATH=/ucrt64，见 tools/build/sunshine.sh）。
#
# 为什么先编成单独的静态库 meridiandesk_host 再链进去：Sunshine 对 sunshine 目标用的是不带 PRIVATE/PUBLIC 的老式
# target_link_libraries，而 qt_add_protobuf / qt_add_grpc 内部用带关键字的写法，CMake 不允许同一目标混用。
set(MERIDIANDESK_HOST_DIR "${CMAKE_CURRENT_LIST_DIR}")
set(MERIDIANDESK_PROTO_DIR "${CMAKE_CURRENT_LIST_DIR}/../protocol")

function(meridiandesk_host_add target)
    if(NOT TARGET meridiandesk_host)
        find_package(Qt6 REQUIRED COMPONENTS Core Network Protobuf Grpc ProtobufTools GrpcTools)
        add_library(meridiandesk_host STATIC "${MERIDIANDESK_HOST_DIR}/meridiandesk_host.cpp" "${MERIDIANDESK_HOST_DIR}/meridiandesk_host.h"
            "${MERIDIANDESK_HOST_DIR}/scale_session.cpp" "${MERIDIANDESK_HOST_DIR}/scale_session.h" "${MERIDIANDESK_HOST_DIR}/display_scale.h")
        target_compile_features(meridiandesk_host PUBLIC cxx_std_20)
        target_include_directories(meridiandesk_host PUBLIC "${MERIDIANDESK_HOST_DIR}")
        qt_add_protobuf(meridiandesk_host PROTO_FILES "${MERIDIANDESK_PROTO_DIR}/hostctl.proto" PROTO_INCLUDES "${MERIDIANDESK_PROTO_DIR}")
        qt_add_grpc(meridiandesk_host CLIENT PROTO_FILES "${MERIDIANDESK_PROTO_DIR}/hostctl.proto" PROTO_INCLUDES "${MERIDIANDESK_PROTO_DIR}")
        # PRIVATE：Qt 会给链它的目标加 UNICODE、_UNICODE 等编译定义，传到 Sunshine 会把它的 Windows 代码编坏；
        # 静态库的 PRIVATE 依赖仍会作为“只链接”传给最终的 exe。头文件 meridiandesk_host.h 里没有 Qt 类型，不需要 Qt 的头文件路径。
        target_link_libraries(meridiandesk_host PRIVATE Qt6::Core Qt6::Network Qt6::Protobuf Qt6::Grpc)
        target_compile_definitions(meridiandesk_host INTERFACE MERIDIANDESK_HOST=1)
        if(WIN32)
            target_sources(meridiandesk_host PRIVATE "${MERIDIANDESK_HOST_DIR}/display_scale_win.cpp" "${MERIDIANDESK_HOST_DIR}/display_scale_win.h"
                "${MERIDIANDESK_HOST_DIR}/displays_win.cpp" "${MERIDIANDESK_HOST_DIR}/displays_win.h"
                "${MERIDIANDESK_HOST_DIR}/virtual_display.h" "${MERIDIANDESK_HOST_DIR}/virtual_display_win.cpp" "${MERIDIANDESK_HOST_DIR}/virtual_display_win.h")
            target_link_libraries(meridiandesk_host PRIVATE user32 dxgi wtsapi32 cfgmgr32)
        endif()
        if(APPLE)
            target_sources(meridiandesk_host PRIVATE "${MERIDIANDESK_HOST_DIR}/display_scale_mac.mm" "${MERIDIANDESK_HOST_DIR}/display_scale_mac.h")
            # 推流进程自己查、自己登记屏幕录制和辅助功能（需求 003）：只用 C 接口，所以是 .cpp
            target_sources(meridiandesk_host PRIVATE "${MERIDIANDESK_HOST_DIR}/meridiandesk_host_mac.cpp" "${MERIDIANDESK_HOST_DIR}/meridiandesk_host_mac.h")
            # ScreenCaptureKit：Sunshine 补丁 mac-sck-capture 用它截屏并跳过防窥画面（av_video.m 只在 MERIDIANDESK_HOST 时用）
            target_link_libraries(meridiandesk_host PRIVATE "-framework ApplicationServices" "-framework CoreGraphics" "-framework CoreFoundation" "-framework IOKit" "-framework ScreenCaptureKit")
        endif()
    endif()
    target_link_libraries(${target} meridiandesk_host)  # 老式写法，和 Sunshine 一致
    if(APPLE)
        # Mac 0.1.43 起用官方 Qt（tools/build/mac_deps.sh，最低 macOS 14.4）：官方 Qt 的库按 @rpath 引用，Sunshine 安装时的
        # fixup_bundle 只认已经放进 .app 里的 @rpath 库（cmake/packaging/macos.cmake 的 gp_resolve_item_override），
        # 找不到就报“otool -l failed”（Homebrew 的 Qt 是绝对路径，所以以前没事）。这里先把推流用到的四个 Qt 框架放进 .app：
        # 本文件由 targets/common.cmake 引入，早于 packaging/common.cmake，这段安装代码排在 fixup_bundle 前面执行。
        set_property(TARGET ${target} APPEND PROPERTY INSTALL_RPATH "@executable_path/../Frameworks")
        get_filename_component(_md_qt_lib "${Qt6Core_DIR}/../.." ABSOLUTE)
        install(CODE "
            set(_md_fw \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${CMAKE_PROJECT_NAME}.app/Contents/Frameworks\")
            file(MAKE_DIRECTORY \"\${_md_fw}\")
            foreach(_m QtCore QtNetwork QtProtobuf QtGrpc)
                execute_process(COMMAND /bin/cp -R \"${_md_qt_lib}/\${_m}.framework\" \"\${_md_fw}/\" COMMAND_ERROR_IS_FATAL ANY)
            endforeach()
        " COMPONENT Runtime)
    endif()
endfunction()
