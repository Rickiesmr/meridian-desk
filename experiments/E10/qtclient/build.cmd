@rem 编 E10 的 QtGrpc 客户端（和主界面同一套：VS 2026 MSVC + Qt 6.11.3）。用法：build.cmd <仓库根> <输出目录>
@echo off
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath`) do set VS=%%i
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set PATH=C:\Qt\6.11.3\msvc2022_64\bin;%PATH%
cmake -S "%~1\experiments\E10\qtclient" -B "%~2" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=C:\Qt\6.11.3\msvc2022_64 -DPROTO_DIR="%~1/src/protocol" || exit /b 1
cmake --build "%~2" || exit /b 1
echo BUILD-OK
