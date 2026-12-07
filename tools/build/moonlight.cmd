@echo off
rem 用 MSVC + Qt 6.11.3 编主界面 moonlight-qt（实验 E6）。产物在 build\mlq\app\release\Moonlight.exe。
rem 第一次编之前先在 upstream\moonlight-qt 里运行 setup-deps.ps1，取官方预编译依赖。
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set PATH=C:\Qt\6.11.3\msvc2022_64\bin;%PATH%
if not exist "%~dp0..\..\build\mlq" mkdir "%~dp0..\..\build\mlq"
cd /d "%~dp0..\..\build\mlq"
qmake.exe "%~dp0..\..\upstream\moonlight-qt\moonlight-qt.pro" CONFIG+=release || exit /b 2
nmake /nologo release || exit /b 3
echo BUILD_OK
