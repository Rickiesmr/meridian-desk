@echo off
rem 用 MSVC + Qt 6.11.3 编主界面 moonlight-qt（实验 E6）。产物在 build\mlq\app\release\Moonlight.exe。
rem 第一次编之前先在 upstream\moonlight-qt 里运行 setup-deps.ps1，取官方预编译依赖。
rem 内置 VNC 查看器用的 libvncclient 先编好（meridiandesk.pri 链接它；只编一次，删掉 build\libvncclient 可重编）
if not exist "%~dp0..\..\build\libvncclient\vncclient.lib" call "%~dp0libvncclient.cmd" || exit /b 5
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set PATH=C:\Qt\6.11.3\msvc2022_64\bin;%PATH%
if not exist "%~dp0..\..\build\mlq" mkdir "%~dp0..\..\build\mlq"
cd /d "%~dp0..\..\build\mlq"
rem MERIDIANDESK_UI_PRI：挂上一体远控的界面（src\ui\meridiandesk.pri），qmake 时用 protoc 生成本机接口代码，protoc 要在 PATH 里
rem -r：子项目的 Makefile 也按这次的参数重新生成（不加的话已有构建目录里的 app\Makefile 记着旧参数，界面挂不上）
qmake.exe -r "%~dp0..\..\upstream\moonlight-qt\moonlight-qt.pro" CONFIG+=release "MERIDIANDESK_UI_PRI=%~dp0..\..\src\ui\meridiandesk.pri" || exit /b 2
nmake /nologo release || exit /b 3
rem Moonlight.exe 依赖 AntiHooking.dll，nmake 不会把它放到 exe 旁边；少了它启动时报 0xC0000135（实验 E5 踩过）
copy /y AntiHooking\release\AntiHooking.dll app\release\ >nul || exit /b 4
rem 本机接口客户端（src\app\ipc，QtGrpc）要的两个 Qt 库也放到 exe 旁边：别的 Qt 库 exe 旁边已有，只缺这两个，
rem 直接双击 Moonlight.exe 会弹“找不到 Qt6Grpc.dll”（2026-12-09 用户遇到；开发脚本都把 Qt 加进 PATH，所以一直没暴露）
for %%d in (Qt6Grpc.dll Qt6Protobuf.dll) do copy /y "C:\Qt\6.11.3\msvc2022_64\bin\%%d" app\release\ >nul || exit /b 6
rem 侧栏收起记在本机（Shell.qml 的 QtCore Settings）：开发目录里 moonlight 自带的 QML 模块没有 QtCore，补上；
rem 安装包由 windeployqt --qmldir src\ui 按 import 自动带上，不用这里管
copy /y "C:\Qt\6.11.3\msvc2022_64\bin\Qt6QmlCore.dll" app\release\ >nul || exit /b 7
if not exist app\release\QtCore mkdir app\release\QtCore
for %%f in (qmldir plugins.qmltypes qtqmlcoreplugin.dll) do copy /y "C:\Qt\6.11.3\msvc2022_64\qml\QtCore\%%f" app\release\QtCore\ >nul || exit /b 7
echo BUILD_OK
