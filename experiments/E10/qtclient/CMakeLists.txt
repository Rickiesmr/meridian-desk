# 实验 E10：主界面那一侧（moonlight-qt 分叉，Qt 6.11 + MSVC）用 Qt 自带的 QtGrpc 连组网服务本机通道。
cmake_minimum_required(VERSION 3.21)
project(e10qt LANGUAGES CXX)
find_package(Qt6 REQUIRED COMPONENTS Core Protobuf Grpc ProtobufTools GrpcTools)
qt_standard_project_setup()
qt_add_executable(e10qt main.cpp)
qt_add_protobuf(e10qt PROTO_FILES ${PROTO_DIR}/ipc.proto PROTO_INCLUDES ${PROTO_DIR})
qt_add_grpc(e10qt CLIENT PROTO_FILES ${PROTO_DIR}/ipc.proto PROTO_INCLUDES ${PROTO_DIR})
target_link_libraries(e10qt PRIVATE Qt6::Core Qt6::Protobuf Qt6::Grpc)
