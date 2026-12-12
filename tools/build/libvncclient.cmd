@echo off
chcp 65001 >nul
rem 编 Win 版内置 VNC 查看器用的 libvncclient 静态库（R-010、D-12，ADR 0001 定的 libvncclient，上游 upstream\libvncserver 固定 0.9.15、不打补丁）。
rem 产物 build\libvncclient\vncclient.lib，主界面 src\ui\meridiandesk.pri 在 Windows 上链接它。只有 Win 要：Mac 控制 Mac 用系统屏幕共享。
rem 依赖都用主界面已有的：OpenSSL 用 moonlight 的预编译库（ARD 认证要 DH 和 AES，运行时就是 Moonlight.exe 旁边那份 libcrypto-3-x64.dll）；
rem zlib 用 Qt6Core.dll 导出的那份（Qt 的 zconf.h 带 Z_PREFIX，函数名是 z_inflate 等，所以要 ZLIB_DLL 让声明变成 dllimport），
rem 有了 zlib 才能用 ZRLE 编码，Retina 屏用原始像素太慢。JPEG、PNG、GnuTLS、gcrypt、SASL、示例和测试都关掉。
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set ROOT=%~dp0..\..
set QT=C:\Qt\6.11.3\msvc2022_64
set MLIBS=%ROOT%\upstream\moonlight-qt\libs\windows
set PATH=C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%
cmake -S "%ROOT%\upstream\libvncserver" -B "%ROOT%\build\libvncclient" -G Ninja ^
  -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5 ^
  -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL ^
  -DCMAKE_C_FLAGS="/DWIN32 /D_WINDOWS /DZLIB_DLL /D_CRT_SECURE_NO_WARNINGS /guard:cf /guard:ehcont /I%QT%\include /I%QT%\include\QtCore" ^
  -DWITH_ZLIB=ON -DZLIB_INCLUDE_DIR="%QT%\include\QtZlib" -DZLIB_LIBRARY="%QT%\lib\Qt6Core.lib" ^
  -DWITH_OPENSSL=ON -DOPENSSL_ROOT_DIR="%MLIBS%" -DOPENSSL_INCLUDE_DIR="%MLIBS%\include\x64" ^
  -DOPENSSL_CRYPTO_LIBRARY="%MLIBS%\lib\x64\libcrypto.lib" -DOPENSSL_SSL_LIBRARY="%MLIBS%\lib\x64\libssl.lib" ^
  -DLIB_EAY_RELEASE="%MLIBS%\lib\x64\libcrypto.lib" -DSSL_EAY_RELEASE="%MLIBS%\lib\x64\libssl.lib" ^
  -DWITH_LZO=OFF -DWITH_JPEG=OFF -DWITH_PNG=OFF -DWITH_SDL=OFF -DWITH_GTK=OFF -DWITH_LIBSSHTUNNEL=OFF ^
  -DWITH_GNUTLS=OFF -DWITH_GCRYPT=OFF -DWITH_SYSTEMD=OFF -DWITH_FFMPEG=OFF -DWITH_SASL=OFF -DWITH_XCB=OFF ^
  -DWITH_WEBSOCKETS=OFF -DWITH_TIGHTVNC_FILETRANSFER=OFF -DWITH_EXAMPLES=OFF -DWITH_TESTS=OFF -DWITH_QT=OFF ^
  || exit /b 2
cmake --build "%ROOT%\build\libvncclient" --target vncclient || exit /b 3
echo LIBVNCCLIENT_OK
