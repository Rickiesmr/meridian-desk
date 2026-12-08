# 一体远控主界面挂进 moonlight-qt：src/app（C++ 视图模型）和 src/ui（QML）（design.md 3b，docs/standards/frontend.md）。
# moonlight 的 app.pro 在 ONEDESK_UI_PRI 有值时 include 本文件（补丁 ui-home），由 tools/build/moonlight.cmd 传入；
# 不传时 moonlight 照原样编译，私有分叉仓库单独也能编。
# 本机接口的 QtGrpc 代码在 qmake 时用 protoc + Qt 的 qtprotobufgen / qtgrpcgen 生成到构建目录，不提交生成物
# （QtGrpc 的 qt_add_grpc 只有 CMake 版；生成的类型注册文件直接编进 exe，不会像静态库那样被链接器丢掉）。

ONEDESK_ROOT = $$clean_path($$PWD/../..)
ONEDESK_PROTO = $$ONEDESK_ROOT/src/protocol
ONEDESK_GEN = $$OUT_PWD/onedesk_gen

QT += protobuf grpc
DEFINES += ONEDESK_UI

win32: ONEDESK_EXE = .exe
isEmpty(PROTOC): PROTOC = protoc
ONEDESK_QPB = $$[QT_HOST_LIBEXECS]/qtprotobufgen$$ONEDESK_EXE
!exists($$ONEDESK_QPB): ONEDESK_QPB = $$[QT_HOST_BINS]/qtprotobufgen$$ONEDESK_EXE
ONEDESK_QGRPC = $$[QT_HOST_LIBEXECS]/qtgrpcgen$$ONEDESK_EXE
!exists($$ONEDESK_QGRPC): ONEDESK_QGRPC = $$[QT_HOST_BINS]/qtgrpcgen$$ONEDESK_EXE

!exists($$ONEDESK_GEN): mkpath($$ONEDESK_GEN)
ONEDESK_PROTOC_CMD = $$shell_quote($$PROTOC) \
    -I$$shell_quote($$shell_path($$ONEDESK_PROTO)) \
    --plugin=protoc-gen-qtprotobuf=$$shell_quote($$shell_path($$ONEDESK_QPB)) \
    --qtprotobuf_out=$$shell_quote($$shell_path($$ONEDESK_GEN)) \
    --plugin=protoc-gen-qtgrpc=$$shell_quote($$shell_path($$ONEDESK_QGRPC)) \
    --qtgrpc_out=$$shell_quote($$shell_path($$ONEDESK_GEN)) \
    $$shell_quote($$shell_path($$ONEDESK_PROTO/ipc.proto))
!system($$ONEDESK_PROTOC_CMD): error("onedesk: 生成本机接口代码失败（要 protoc 在 PATH 里，或 qmake PROTOC=路径）")

INCLUDEPATH += $$ONEDESK_GEN $$ONEDESK_ROOT/src/app $$_PRO_FILE_PWD_

HEADERS += \
    $$ONEDESK_GEN/ipc.qpb.h \
    $$ONEDESK_GEN/ipc_client.grpc.qpb.h \
    $$ONEDESK_ROOT/src/app/ipc/ipcclient.h \
    $$ONEDESK_ROOT/src/app/devices/devicesmodel.h \
    $$ONEDESK_ROOT/src/app/session/sessionmodel.h \
    $$ONEDESK_ROOT/src/app/agent/agentmodel.h \
    $$ONEDESK_ROOT/src/app/host/hostmodel.h \
    $$ONEDESK_ROOT/src/app/host/captureguard.h \
    $$ONEDESK_ROOT/src/app/wizard/wizardmodel.h \
    $$ONEDESK_ROOT/src/app/onedeskui.h

SOURCES += \
    $$ONEDESK_GEN/ipc.qpb.cpp \
    $$ONEDESK_GEN/ipc_client.grpc.qpb.cpp \
    $$ONEDESK_GEN/ipc_qtprotoreg.cpp \
    $$ONEDESK_ROOT/src/app/ipc/ipcclient.cpp \
    $$ONEDESK_ROOT/src/app/devices/devicesmodel.cpp \
    $$ONEDESK_ROOT/src/app/session/sessionmodel.cpp \
    $$ONEDESK_ROOT/src/app/agent/agentmodel.cpp \
    $$ONEDESK_ROOT/src/app/host/hostmodel.cpp \
    $$ONEDESK_ROOT/src/app/host/captureguard.cpp \
    $$ONEDESK_ROOT/src/app/wizard/wizardmodel.cpp \
    $$ONEDESK_ROOT/src/app/onedeskui.cpp

# 提示条不进推流画面（src/app/host/captureguard.h）
macx: OBJECTIVE_SOURCES += $$ONEDESK_ROOT/src/app/host/captureguard_mac.mm
macx: LIBS += -framework AppKit
win32: LIBS += -luser32

RESOURCES += $$PWD/onedesk.qrc
