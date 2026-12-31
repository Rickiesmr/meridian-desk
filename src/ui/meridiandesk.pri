# 一体远控主界面挂进 moonlight-qt：src/app（C++ 视图模型）和 src/ui（QML）（design.md 3b，docs/standards/frontend.md）。
# moonlight 的 app.pro 在 MERIDIANDESK_UI_PRI 有值时 include 本文件（补丁 ui-home），由 tools/build/moonlight.cmd 传入；
# 不传时 moonlight 照原样编译，私有分叉仓库单独也能编。
# 本机接口的 QtGrpc 代码在 qmake 时用 protoc + Qt 的 qtprotobufgen / qtgrpcgen 生成到构建目录，不提交生成物
# （QtGrpc 的 qt_add_grpc 只有 CMake 版；生成的类型注册文件直接编进 exe，不会像静态库那样被链接器丢掉）。

MERIDIANDESK_ROOT = $$clean_path($$PWD/../..)
MERIDIANDESK_PROTO = $$MERIDIANDESK_ROOT/src/protocol
MERIDIANDESK_GEN = $$OUT_PWD/meridiandesk_gen

QT += protobuf grpc
DEFINES += MERIDIANDESK_UI

win32: MERIDIANDESK_EXE = .exe
isEmpty(PROTOC): PROTOC = protoc
MERIDIANDESK_QPB = $$[QT_HOST_LIBEXECS]/qtprotobufgen$$MERIDIANDESK_EXE
!exists($$MERIDIANDESK_QPB): MERIDIANDESK_QPB = $$[QT_HOST_BINS]/qtprotobufgen$$MERIDIANDESK_EXE
MERIDIANDESK_QGRPC = $$[QT_HOST_LIBEXECS]/qtgrpcgen$$MERIDIANDESK_EXE
!exists($$MERIDIANDESK_QGRPC): MERIDIANDESK_QGRPC = $$[QT_HOST_BINS]/qtgrpcgen$$MERIDIANDESK_EXE

!exists($$MERIDIANDESK_GEN): mkpath($$MERIDIANDESK_GEN)
MERIDIANDESK_PROTOC_CMD = $$shell_quote($$PROTOC) \
    -I$$shell_quote($$shell_path($$MERIDIANDESK_PROTO)) \
    --plugin=protoc-gen-qtprotobuf=$$shell_quote($$shell_path($$MERIDIANDESK_QPB)) \
    --qtprotobuf_out=$$shell_quote($$shell_path($$MERIDIANDESK_GEN)) \
    --plugin=protoc-gen-qtgrpc=$$shell_quote($$shell_path($$MERIDIANDESK_QGRPC)) \
    --qtgrpc_out=$$shell_quote($$shell_path($$MERIDIANDESK_GEN)) \
    $$shell_quote($$shell_path($$MERIDIANDESK_PROTO/ipc.proto))
!system($$MERIDIANDESK_PROTOC_CMD): error("meridiandesk: 生成本机接口代码失败（要 protoc 在 PATH 里，或 qmake PROTOC=路径）")

INCLUDEPATH += $$MERIDIANDESK_GEN $$MERIDIANDESK_ROOT/src/app $$_PRO_FILE_PWD_

HEADERS += \
    $$MERIDIANDESK_GEN/ipc.qpb.h \
    $$MERIDIANDESK_GEN/ipc_client.grpc.qpb.h \
    $$MERIDIANDESK_ROOT/src/app/ipc/ipcclient.h \
    $$MERIDIANDESK_ROOT/src/app/devices/devicesmodel.h \
    $$MERIDIANDESK_ROOT/src/app/session/sessionmodel.h \
    $$MERIDIANDESK_ROOT/src/app/session/sessionhub.h \
    $$MERIDIANDESK_ROOT/src/app/session/sessionlink.h \
    $$MERIDIANDESK_ROOT/src/app/session/tabchannel.h \
    $$MERIDIANDESK_ROOT/src/app/session/windowframe.h \
    $$MERIDIANDESK_ROOT/src/app/session/clipboardowner.h \
    $$MERIDIANDESK_ROOT/src/app/session/clipboardsync.h \
    $$MERIDIANDESK_ROOT/src/app/session/filereceiver.h \
    $$MERIDIANDESK_ROOT/src/app/session/streamwindow.h \
    $$MERIDIANDESK_ROOT/src/app/files/filestore.h \
    $$MERIDIANDESK_ROOT/src/app/files/filebackend.h \
    $$MERIDIANDESK_ROOT/src/app/files/filepane.h \
    $$MERIDIANDESK_ROOT/src/app/files/transferqueue.h \
    $$MERIDIANDESK_ROOT/src/app/files/filetransfer.h \
    $$MERIDIANDESK_ROOT/src/app/session/ratecontrol.h \
    $$MERIDIANDESK_ROOT/src/app/session/ratelink.h \
    $$MERIDIANDESK_ROOT/src/app/agent/agentmodel.h \
    $$MERIDIANDESK_ROOT/src/app/agent/fileserver.h \
    $$MERIDIANDESK_ROOT/src/app/agent/trayicon.h \
    $$MERIDIANDESK_ROOT/src/app/host/hostmodel.h \
    $$MERIDIANDESK_ROOT/src/app/host/aboutmodel.h \
    $$MERIDIANDESK_ROOT/src/app/host/captureguard.h     $$MERIDIANDESK_ROOT/src/app/share/sharemodel.h $$MERIDIANDESK_ROOT/src/app/share/clipboardwatch.h \
    $$MERIDIANDESK_ROOT/src/app/wizard/wizardmodel.h \
    $$MERIDIANDESK_ROOT/src/app/meridiandeskui.h

SOURCES += \
    $$MERIDIANDESK_GEN/ipc.qpb.cpp \
    $$MERIDIANDESK_GEN/ipc_client.grpc.qpb.cpp \
    $$MERIDIANDESK_GEN/ipc_qtprotoreg.cpp \
    $$MERIDIANDESK_ROOT/src/app/ipc/ipcclient.cpp \
    $$MERIDIANDESK_ROOT/src/app/devices/devicesmodel.cpp \
    $$MERIDIANDESK_ROOT/src/app/session/sessionmodel.cpp \
    $$MERIDIANDESK_ROOT/src/app/session/sessionhub.cpp \
    $$MERIDIANDESK_ROOT/src/app/session/sessionlink.cpp \
    $$MERIDIANDESK_ROOT/src/app/session/tabchannel.cpp \
    $$MERIDIANDESK_ROOT/src/app/session/windowframe.cpp \
    $$MERIDIANDESK_ROOT/src/app/session/hostinfo.cpp \
    $$MERIDIANDESK_ROOT/src/app/session/clipboardowner.cpp \
    $$MERIDIANDESK_ROOT/src/app/session/clipboardsync.cpp \
    $$MERIDIANDESK_ROOT/src/app/session/filereceiver.cpp \
    $$MERIDIANDESK_ROOT/src/app/session/streamwindow.cpp \
    $$MERIDIANDESK_ROOT/src/app/files/filestore.cpp \
    $$MERIDIANDESK_ROOT/src/app/files/filebackend.cpp \
    $$MERIDIANDESK_ROOT/src/app/files/filepane.cpp \
    $$MERIDIANDESK_ROOT/src/app/files/transferqueue.cpp \
    $$MERIDIANDESK_ROOT/src/app/files/filetransfer.cpp \
    $$MERIDIANDESK_ROOT/src/app/session/ratecontrol.cpp \
    $$MERIDIANDESK_ROOT/src/app/session/ratelink.cpp \
    $$MERIDIANDESK_ROOT/src/app/agent/agentmodel.cpp \
    $$MERIDIANDESK_ROOT/src/app/agent/fileserver.cpp \
    $$MERIDIANDESK_ROOT/src/app/agent/trayicon.cpp \
    $$MERIDIANDESK_ROOT/src/app/host/hostmodel.cpp \
    $$MERIDIANDESK_ROOT/src/app/host/aboutmodel.cpp \
    $$MERIDIANDESK_ROOT/src/app/host/captureguard.cpp     $$MERIDIANDESK_ROOT/src/app/share/sharemodel.cpp $$MERIDIANDESK_ROOT/src/app/share/clipboardwatch.cpp \
    $$MERIDIANDESK_ROOT/src/app/wizard/wizardmodel.cpp \
    $$MERIDIANDESK_ROOT/src/app/meridiandeskui.cpp \
    $$MERIDIANDESK_ROOT/src/app/singlewindow.cpp

# 提示条不进推流画面（src/app/host/captureguard.h）
macx: OBJECTIVE_SOURCES += $$MERIDIANDESK_ROOT/src/app/host/captureguard_mac.mm
# 「控制中心」贴在串流窗口标题栏上（src/app/session/streamwindow.h）
macx: OBJECTIVE_SOURCES += $$MERIDIANDESK_ROOT/src/app/session/streamwindow_mac.mm
# 换标签时窗口摆在同一个地方（src/app/session/windowframe.h）
macx: OBJECTIVE_SOURCES += $$MERIDIANDESK_ROOT/src/app/session/windowframe_mac.mm
# Mac 上自己看剪贴板变没变（src/app/session/clipboardsync.h）
macx: OBJECTIVE_SOURCES += $$MERIDIANDESK_ROOT/src/app/session/pasteboard_mac.mm
# Mac 上主界面进程坞里出现、后台模式不出现（src/app/agent/macapp.h）
macx: HEADERS += $$MERIDIANDESK_ROOT/src/app/agent/macapp.h
macx: OBJECTIVE_SOURCES += $$MERIDIANDESK_ROOT/src/app/agent/macapp.mm
macx: OBJECTIVE_SOURCES += $$MERIDIANDESK_ROOT/src/app/agent/trayicon_mac.mm
macx: LIBS += -framework AppKit
win32 {
    # ipc.proto 生成的一个 .cpp 里模板太多，超过目标文件默认的节数上限（C1128）
    QMAKE_CXXFLAGS += /bigobj
    LIBS += -luser32 -lcomctl32 -ldwmapi -ladvapi32 -lshell32
    RC_FILE = $$MERIDIANDESK_ROOT/packaging/win/meridian.rc
}

# 内置 VNC 查看器（R-010、D-12，K-08b）：只在 Win 版里有，Win 控制 Mac 的兜底远程桌面用；Mac 控制 Mac 用系统屏幕共享。
# libvncclient 静态库由 tools/build/libvncclient.cmd 先编好；它用 moonlight 带的 OpenSSL（libcrypto / libssl）和 Qt6Core 导出的 zlib。
win32 {
    DEFINES += MERIDIANDESK_VNC
    # rfbproto.h 要 zlib.h：用 Qt 自带的那份头（和编静态库时一致，函数由 Qt6Core 导出）
    INCLUDEPATH += $$MERIDIANDESK_ROOT/upstream/libvncserver/include $$MERIDIANDESK_ROOT/build/libvncclient/include $$[QT_INSTALL_HEADERS]/QtZlib
    HEADERS +=         $$MERIDIANDESK_ROOT/src/app/vnc/vncsession.h         $$MERIDIANDESK_ROOT/src/app/vnc/vncview.h         $$MERIDIANDESK_ROOT/src/app/vnc/vnckeys.h
    SOURCES +=         $$MERIDIANDESK_ROOT/src/app/vnc/vncsession.cpp         $$MERIDIANDESK_ROOT/src/app/vnc/vncview.cpp         $$MERIDIANDESK_ROOT/src/app/vnc/vnckeys.cpp
    LIBS += $$MERIDIANDESK_ROOT/build/libvncclient/vncclient.lib -lws2_32
    # libcrypto / libssl 由 moonlight 的 app.pro 按架构加进 LIBS（它本来就链 OpenSSL）
}

RESOURCES += $$PWD/meridiandesk.qrc
