"""给打包的三个程序写 Windows 版本信息（R-023 品牌；2026-12-11 用户报任务管理器里显示的还是 meridiandesk.exe）。

任务管理器“进程”页、文件属性“详细信息”显示的是程序版本信息里的“文件说明”。三个程序原来都不对：
- 主界面 meridiandesk.exe：qmake 本来按 QMAKE_TARGET_* 生成版本信息，但 meridiandesk.pri 换成了自己的 meridian.rc（只放图标，
  让资源管理器在 Qt 起来前就拿到新图标），生成的那份就不用了，版本信息整个是空的；
- 组网服务 meridiandesk-svc.exe：Go 编的程序不带资源；
- 推流进程 meridiandesk-host.exe：带的是 Sunshine 自己的（“Sunshine”“Third Party Publisher”）。

做法：用 Windows SDK 的 rc.exe 把下面的版本信息编成 .res，取出其中的 VERSIONINFO，用 UpdateResourceW 写进
暂存目录里的程序（先删掉原有的各语言版本信息），在签名之前做（改资源会让签名失效）。
没有改程序文件名：服务登记、开机自启、组网服务认后台模式都按文件名和路径，改名会让升级后的旧登记全部对不上。
"""
from __future__ import annotations

import ctypes
import struct
import subprocess
import tempfile
from ctypes import wintypes
from pathlib import Path

RT_VERSION = 16
LANG_ZH_CN = 0x0804

# 程序 -> 文件说明（任务管理器里看到的名字；术语表：主界面、组网服务、推流进程）
DESCRIPTIONS = {
    "meridiandesk.exe": "Meridian Desk",
    "meridiandesk-svc.exe": "Meridian Desk 组网服务",
    "meridiandesk-host.exe": "Meridian Desk 推流服务",
}


def rc_text(exe: str, description: str, version: str) -> str:
    nums = (version.split(".") + ["0", "0", "0", "0"])[:4]
    comma = ",".join(str(int(n)) for n in nums)

    def q(s: str) -> str:
        return '"' + s.replace('"', '""') + '"'

    return f"""#pragma code_page(65001)
1 VERSIONINFO
FILEVERSION {comma}
PRODUCTVERSION {comma}
FILEFLAGSMASK 0x3fL
FILEFLAGS 0x0L
FILEOS 0x40004L
FILETYPE 0x1L
FILESUBTYPE 0x0L
BEGIN
  BLOCK "StringFileInfo"
  BEGIN
    BLOCK "080404b0"
    BEGIN
      VALUE "CompanyName", {q("Meridian Desk")}
      VALUE "FileDescription", {q(description)}
      VALUE "FileVersion", {q(version)}
      VALUE "InternalName", {q(exe.removesuffix(".exe"))}
      VALUE "OriginalFilename", {q(exe)}
      VALUE "ProductName", {q("Meridian Desk")}
      VALUE "ProductVersion", {q(version)}
    END
  END
  BLOCK "VarFileInfo"
  BEGIN
    VALUE "Translation", 0x0804, 1200
  END
END
"""


def version_resource(res: bytes) -> bytes:
    """从 rc.exe 编出的 .res 里取 RT_VERSION 那一项的数据（.res 格式：每项是 DataSize、HeaderSize、类型、名字……再跟数据，四字节对齐）。"""
    off = 0
    while off + 8 <= len(res):
        size, header = struct.unpack_from("<II", res, off)
        kind = struct.unpack_from("<HH", res, off + 8)
        if kind[0] == 0xFFFF and kind[1] == RT_VERSION:
            return res[off + header: off + header + size]
        off = (off + header + size + 3) & ~3
    raise SystemExit("rc.exe 编出的资源里没有版本信息")


def existing_languages(exe: Path) -> list[int]:
    k32 = ctypes.WinDLL("kernel32", use_last_error=True)
    k32.LoadLibraryExW.restype = wintypes.HMODULE
    k32.LoadLibraryExW.argtypes = [wintypes.LPCWSTR, wintypes.HANDLE, wintypes.DWORD]
    k32.FreeLibrary.argtypes = [wintypes.HMODULE]
    module = k32.LoadLibraryExW(str(exe), None, 0x2 | 0x20)  # LOAD_LIBRARY_AS_DATAFILE | AS_IMAGE_RESOURCE
    if not module:
        raise SystemExit(f"读不了 {exe} 的资源：{ctypes.get_last_error()}")
    langs: list[int] = []
    callback = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HMODULE, ctypes.c_void_p, ctypes.c_void_p, wintypes.WORD, ctypes.c_void_p)

    def on_lang(_m, _t, _n, lang, _p):
        langs.append(lang)
        return True

    k32.EnumResourceLanguagesW.argtypes = [wintypes.HMODULE, ctypes.c_void_p, ctypes.c_void_p, callback, ctypes.c_void_p]
    k32.EnumResourceLanguagesW(module, ctypes.c_void_p(RT_VERSION), ctypes.c_void_p(1), callback(on_lang), None)
    k32.FreeLibrary(module)
    return langs


def stamp(exe: Path, rc: Path, version: str, description: str | None = None):
    """把 Meridian Desk 的版本信息写进 exe（替换原有的）。rc 是 Windows SDK 的 rc.exe。"""
    description = description or DESCRIPTIONS[exe.name]
    with tempfile.TemporaryDirectory() as tmp:
        src, out = Path(tmp) / "v.rc", Path(tmp) / "v.res"
        src.write_text(rc_text(exe.name, description, version), encoding="utf-8", newline="\n")
        subprocess.run([str(rc), "/nologo", "/fo", str(out), str(src)], check=True)
        data = version_resource(out.read_bytes())
    old = existing_languages(exe)
    k32 = ctypes.WinDLL("kernel32", use_last_error=True)
    k32.BeginUpdateResourceW.restype = wintypes.HANDLE
    k32.BeginUpdateResourceW.argtypes = [wintypes.LPCWSTR, wintypes.BOOL]
    k32.UpdateResourceW.argtypes = [wintypes.HANDLE, ctypes.c_void_p, ctypes.c_void_p, wintypes.WORD, ctypes.c_void_p, wintypes.DWORD]
    k32.EndUpdateResourceW.argtypes = [wintypes.HANDLE, wintypes.BOOL]
    h = k32.BeginUpdateResourceW(str(exe), False)
    if not h:
        raise SystemExit(f"改不了 {exe} 的资源：{ctypes.get_last_error()}")
    ok = True
    for lang in old:  # 先删原有的（Sunshine 的是英文），不然同时留着两份，系统挑哪份看语言
        ok &= bool(k32.UpdateResourceW(h, ctypes.c_void_p(RT_VERSION), ctypes.c_void_p(1), lang, None, 0))
    buf = ctypes.create_string_buffer(data, len(data))
    ok &= bool(k32.UpdateResourceW(h, ctypes.c_void_p(RT_VERSION), ctypes.c_void_p(1), LANG_ZH_CN, buf, len(data)))
    if not k32.EndUpdateResourceW(h, not ok) or not ok:
        raise SystemExit(f"写 {exe} 的版本信息失败：{ctypes.get_last_error()}")
