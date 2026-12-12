# src/host 的冒烟测试程序：用和推流进程同一套工具链（MSYS2 + 静态 Qt）编，对着真实组网服务（测试构建）跑，见 smoke.py。
cmake_minimum_required(VERSION 3.21)
project(meridiandesk_host_smoke LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
include(${CMAKE_CURRENT_LIST_DIR}/../meridiandesk_host.cmake)
add_executable(hostctl_smoke hostctl_smoke.cpp)
meridiandesk_host_add(hostctl_smoke)
