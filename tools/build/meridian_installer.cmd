@echo off
rem R-020--R-026: build the native Windows Installer UI and custom actions in one DLL.
setlocal
set "root=%~dp0..\.."
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist "%root%\build\meridian-msi" mkdir "%root%\build\meridian-msi"
pushd "%root%\build\meridian-msi" || exit /b 1
rc /nologo /i "%root%\packaging\win" /fo meridian.res "%root%\packaging\win\meridian.rc" || exit /b 2
cl /nologo /std:c++17 /utf-8 /EHsc /W4 /O2 /MT /DUNICODE /D_UNICODE /DNOMINMAX /LD "%root%\packaging\win\installer_ui.cpp" "%root%\packaging\win\install_paths.cpp" "%root%\packaging\win\virtual_display.cpp" meridian.res /link /OUT:meridian-installer.dll msi.lib advapi32.lib user32.lib gdi32.lib comctl32.lib shell32.lib ole32.lib dwmapi.lib gdiplus.lib || exit /b 3
popd
