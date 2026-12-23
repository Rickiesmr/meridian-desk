# src/host 的测试程序：用和推流进程同一套工具链（MSYS2 + 静态 Qt）编。
# hostctl_smoke、scale_host 对着真实组网服务（测试构建）跑，见 smoke.py、scale_smoke.py；host_unit 是单元测试，smoke.py 顺带跑。
cmake_minimum_required(VERSION 3.21)
project(meridiandesk_host_smoke LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
include(${CMAKE_CURRENT_LIST_DIR}/../meridiandesk_host.cmake)
add_executable(hostctl_smoke hostctl_smoke.cpp)
meridiandesk_host_add(hostctl_smoke)
add_executable(scale_host scale_host.cpp)
meridiandesk_host_add(scale_host)
add_executable(host_unit test_scale_session.cpp test_display_scale_win.cpp ../scale_session.cpp ../display_scale_win.cpp ../displays_win.cpp)
target_link_libraries(host_unit gtest_main gtest user32 dxgi wtsapi32 shcore)
