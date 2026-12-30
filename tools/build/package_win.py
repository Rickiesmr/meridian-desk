"""打 Win 安装包（R-001，K-12；docs/standards/deploy.md「打包、安装与更新」）：python tools/build/package_win.py

一个 MSI 装全部三个组件：组网服务 meridiandesk-svc.exe（注册成自动启动的系统服务，崩溃后 5 秒重启）、推流程序 meridiandesk-host.exe
（Sunshine 分叉，组网服务守护它）、主界面 meridiandesk.exe（moonlight-qt 分叉；任何用户登录后以 --agent 起后台模式），
加上 wintun.dll（原样分发，不改名）、虚拟显示器驱动 vdisplay 文件夹（R-048，原样分发，装的时候放进系统驱动库）和 licenses 文件夹（每个第三方组件的许可证原文）。产物：dist/Meridian-Desk-<版本>-win-x64.msi。

先编好三个组件：主界面 tools/build/moonlight.cmd、推流 tools/build/sunshine.sh；组网服务由本脚本按发布构建编
（版本号、提交哈希、发布证书公钥用 tools/build/stamp.py 写进去）。wintun 放在 build/wintun/（wintun.net 官方发布包里的
bin/amd64/wintun.dll 和 LICENSE.txt）。

为什么这样打：
- 用 WiX 4.0.4（MS-RL）：Sunshine 上游打包用的同一版，本机构建 Sunshine 时已经装过；更新的 WiX 6 起要接受额外的维护费条款。
- 服务注册写在 MSI 里（ServiceInstall），不调 meridiandesk-svc install：卸载、升级时 MSI 自己停服务、删服务，不留残余。
  崩溃后 5 秒重启由服务启动时自己设（service_windows.go setRecovery）：MSI 的失败操作表不可靠（WiX 警告 WIX1149）。
- 后台模式的登录自启写 HKLM Run（和 install 子命令同一个值名 meridiandesk-agent）：组网服务据此认主界面程序（node/local.go）。
- MajorUpgrade（允许降级）：装新版本先卸旧版、保留 ProgramData 里的设置和状态；手动装上一版的安装包也能回退
  （docs/standards/deploy.md 回滚规则）。防降级只管自动更新（update 包）：发布页上的旧版本不会被自动装上。
- 官方 Tailscale 客户端（D-11）：第一次安装时它的窗口程序 tailscale-ipn.exe 在运行，就弹提示请用户先退出（WiX 工具扩展的
  CloseApplication，只提示、不替用户关；提示框是 Windows Installer 的“取消 / 重试 / 忽略”，取消就回滚，忽略是用户明知照装）。两边都用 100.64.0.0/10、100.100.100.100 和 UDP 41641，
  同时连着路由和域名解析会互相覆盖，S2 没验证能并存前先不让同时开。只认窗口程序：官方的系统服务 tailscaled 装上就一直在，
  窗口程序退出后（非“无人值守”模式）它就断开，不要求用户卸载。升级（自动更新是 msiexec /qn 静默装）不检查：第一次装时已经确认过。
- 推流程序用 MSYS2 编，依赖的 MinGW DLL 从 MSYS2 的 ucrt64/bin 按导入表逐层找齐；和主界面的 DLL 同名不同内容就报错，不悄悄覆盖。

签名（D-09）：设了 MERIDIANDESK_SIGN_THUMBPRINT（发布证书在本机证书库里的指纹）时用 signtool 签 exe 和 MSI；没设时打出未签名的包并提示。
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import uuid
from pathlib import Path
from xml.sax.saxutils import quoteattr

sys.path.insert(0, str(Path(__file__).resolve().parent))
import stamp  # noqa: E402
import winres  # noqa: E402

ROOT = stamp.ROOT
BUILD = ROOT / "build"
STAGE = BUILD / "package" / "win" / "MeridianDesk"
DIST = ROOT / "dist"
QT = Path(os.environ.get("MERIDIANDESK_QT", r"C:\Qt\6.11.3\msvc2022_64"))
MSYS_BIN = Path(os.environ.get("MERIDIANDESK_MSYS_BIN", r"C:\msys64\ucrt64\bin"))
VS_REDIST = Path(r"C:\Program Files\Microsoft Visual Studio\18\Community\VC\Redist\MSVC")
# 本机编 Sunshine 时它的 CMake 已经装过同一版（build/sunshine/.wix），有就直接用；没有再装进 build/.wix
WIX = next((p for p in (BUILD / ".wix" / "wix.exe", BUILD / "sunshine" / ".wix" / "wix.exe") if p.exists()), BUILD / ".wix" / "wix.exe")
WIX_VERSION = "4.0.4"
UTIL_EXT = f"WixToolset.Util.wixext/{WIX_VERSION}"  # CloseApplication（D-11）在 WiX 的工具扩展里
PRODUCT_NAME = "Meridian Desk"
INSTALLER_UI = BUILD / "meridian-msi" / "meridian-installer.dll"
PRODUCT_ICON = ROOT / "packaging" / "win" / "meridian.ico"

# D-11：官方 Tailscale 的窗口程序（任务栏图标）。系统服务 tailscaled.exe 不算，理由见文件开头
OFFICIAL_GUI = "tailscale-ipn.exe"
OFFICIAL_PROMPT = ("检测到 Tailscale 官方客户端正在运行。它和 Meridian Desk 用同一段组网地址，同时开着两边都会断线。"
                   "请在任务栏右下角的 Tailscale 图标上右键，选“Exit”退出，再点“重试”。点“取消”这次不安装；点“忽略”照样装，但两边会抢着连线，不建议。")

# 升级码：同一个产品的所有版本共用，MajorUpgrade 靠它认出旧版本。发布后永远不能改（改了新旧版本会并排装两份）
UPGRADE_CODE = "5779d8e3-faf6-4281-bab3-b6099f85e788"
SERVICE = "MeridianDesk"         # 同 cmd/meridiandesk-svc/service_windows.go serviceName
AGENT_VALUE = "meridiandesk-agent"  # 同 service_windows.go agentValue
# 组件 → 安装包里的文件名（驱动层 installed_components 按这张表认，tests/acceptance/driver.py）
COMPONENTS = {"组网服务": "meridiandesk-svc.exe", "推流": "meridiandesk-host.exe", "主界面": "meridiandesk.exe"}
# 0.1.33 及以前的程序名，升级时也要结束（specs/004 R-402）
LEGACY_COMPONENTS = {"推流": "onedesk-host.exe", "主界面": "onedesk.exe"}


# 虚拟显示器驱动 26.12.3（R-048）的三个文件和 SHA-256
VDD_FILES = {"MttVDD.inf": "2cb2bbf71a3174bc37e5e12be245eb8b767b6b3aac0ab2b36da55ccc61f943b9",
             "MttVDD.cat": "ee3501e3120210e16cf198b57cac55b23f4ad41a58f597199d99c47d6a5f5ac8",
             "MttVDD.dll": "b0e39e6ea01171f1dca7b047d09100400f40883ce6a4fe1b37eb80ac095d7828"}


def run(cmd, **kw):
    # 发布仓库令牌经 -ldflags 传给 go build（stamp.py）：打印命令时遮掉，不进构建日志
    shown = " ".join(str(c) for c in cmd)
    token = os.environ.get("MERIDIANDESK_UPDATE_TOKEN", "").strip()
    print("  $", shown.replace(token, "***") if token else shown, flush=True)
    subprocess.run([str(c) for c in cmd], check=True, **kw)


def copy(src: Path, dst: Path, seen: dict[str, Path]):
    """拷一个文件进安装目录；同名的已经从别处拷过且内容不同就报错（两个组件要同名不同版本的 DLL）。"""
    target = dst / src.name
    key = target.relative_to(STAGE).as_posix().lower()
    if key in seen and seen[key] != src:
        if hashlib.sha256(src.read_bytes()).digest() != hashlib.sha256(seen[key].read_bytes()).digest():
            raise SystemExit(f"文件冲突：{key} 同时来自 {seen[key]} 和 {src}，内容不同")
        return
    seen[key] = src
    dst.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, target)


def build_svc():
    print("编组网服务（发布构建）", flush=True)
    run(["go", "build", "-trimpath", "-ldflags", stamp.go_ldflags() + " -s -w", "-o", STAGE / COMPONENTS["组网服务"],
         "./cmd/meridiandesk-svc"], cwd=ROOT / "src" / "svc")


def stage_ui(seen):
    print("主界面", flush=True)
    rel = BUILD / "mlq" / "app" / "release"
    exe = rel / "Moonlight.exe"
    if not exe.exists():
        raise SystemExit(f"没有 {exe}：先运行 tools/build/moonlight.cmd")
    shutil.copy2(exe, STAGE / COMPONENTS["主界面"])  # 改名：任务管理器、HKLM Run 里看到的是 Meridian Desk
    seen[COMPONENTS["主界面"]] = exe
    copy(rel / "AntiHooking.dll", STAGE, seen)
    for dll in sorted((ROOT / "upstream/moonlight-qt/libs/windows/lib/x64").glob("*.dll")):
        copy(dll, STAGE, seen)
    copy(ROOT / "upstream/moonlight-qt/app/SDL_GameControllerDB/gamecontrollerdb.txt", STAGE, seen)
    # Qt 库、插件、QML 模块：参数同 moonlight 上游 scripts/build-arch.bat（不带 FFmpeg、不带用不上的控件样式）
    run([QT / "bin" / "windeployqt.exe", "--dir", STAGE, "--release", "--qmldir", ROOT / "upstream/moonlight-qt/app/gui",
         "--qmldir", ROOT / "src/ui", "--no-opengl-sw", "--no-compiler-runtime", "--no-sql", "--no-system-d3d-compiler",
         "--no-system-dxc-compiler", "--skip-plugin-types", "qmltooling,generic", "--no-ffmpeg", "--no-translations",
         "--no-quickcontrols2fusion", "--no-quickcontrols2imagine", "--no-quickcontrols2universal",
         STAGE / COMPONENTS["主界面"]], env=dict(os.environ, PATH=str(QT / "bin") + os.pathsep + os.environ["PATH"]))
    for f in STAGE.rglob("*"):
        if f.is_file():
            seen.setdefault(f.relative_to(STAGE).as_posix().lower(), f)
    crt = sorted(VS_REDIST.glob("*/x64/Microsoft.VC*.CRT"))
    if not crt:
        raise SystemExit(f"没找到 VC 运行库（{VS_REDIST}）")
    for dll in sorted(crt[-1].glob("*.dll")):  # 不装 VC 运行库安装包：DLL 放在程序旁边（应用本地部署）
        copy(dll, STAGE, seen)


def imports(pe: Path) -> list[str]:
    out = subprocess.run([str(MSYS_BIN / "objdump.exe"), "-p", str(pe)], capture_output=True, text=True, check=True).stdout
    return [l.split("DLL Name:")[1].strip() for l in out.splitlines() if "DLL Name:" in l]


def stage_host(seen):
    print("推流程序", flush=True)
    sb = BUILD / "sunshine"
    exe = sb / "sunshine.exe"
    if not exe.exists():
        raise SystemExit(f"没有 {exe}：先运行 tools/build/sunshine.sh")
    shutil.copy2(exe, STAGE / COMPONENTS["推流"])
    # 去掉 MinGW 留在文件末尾的调试信息和符号表（约 20 MB）：写版本信息用的 UpdateResourceW 会把文件末尾这段丢掉、只剩一半
    # （节名还指着已经没了的字符串表），不如先按规矩剥干净。安装包里不需要调试符号，排查用 build/sunshine 里的原文件。
    run([MSYS_BIN / "strip.exe", "--strip-all", STAGE / COMPONENTS["推流"]])
    seen[COMPONENTS["推流"]] = exe
    todo, done = [exe], set()
    while todo:  # 按导入表找齐 MSYS2 的 DLL；系统自带的（System32 里有的）不带
        for name in imports(todo.pop()):
            dll = MSYS_BIN / name
            if name.lower() in done or not dll.exists():
                continue
            done.add(name.lower())
            copy(dll, STAGE, seen)
            todo.append(dll)
    for f in (sb / "assets").rglob("*"):
        if f.is_file():
            copy(f, STAGE / "assets" / f.parent.relative_to(sb / "assets"), seen)


def stage_wintun(seen, allow_missing: bool) -> bool:
    w = BUILD / "wintun"
    if not (w / "wintun.dll").exists():
        if allow_missing:
            print("  ！没有 build/wintun/wintun.dll：这个包装好后组网起不来，只能用来看安装流程和体积", flush=True)
            return False
        raise SystemExit("没有 build/wintun/wintun.dll：从 https://www.wintun.net 下载官方发布包，"
                         "把 bin/amd64/wintun.dll 和 LICENSE.txt 放进 build/wintun/（或加 --allow-missing-wintun）")
    copy(w / "wintun.dll", STAGE, seen)
    return True


def stage_vdisplay(seen):
    """虚拟显示器驱动（R-048）：官方发布包原样带上，签名不能动。校验和写死，换版本时连同 virtual_display.cpp 里的证书指纹一起改。"""
    v = BUILD / "vdd"
    for name, digest in VDD_FILES.items():
        f = v / name
        if not f.exists() or hashlib.sha256(f.read_bytes()).hexdigest() != digest:
            raise SystemExit(f"{f} 没有或不是 26.12.3 版：从 https://github.com/VirtualDrivers/Virtual-Display-Driver/releases/tag/26.12.3 "
                             "下载 VirtualDisplayDriver-x64.Driver.Only.zip，解压到 build/vdd/，再放上仓库里的 LICENSE（存成 LICENSE.txt）")
        copy(f, STAGE / "vdisplay", seen)
    copy(ROOT / "packaging" / "win" / "vdisplay" / "vdd_settings.xml", STAGE / "vdisplay", seen)


def stage_licenses(seen, with_wintun: bool):
    print("许可证原文", flush=True)
    lic = STAGE / "licenses"
    lic.mkdir(parents=True, exist_ok=True)
    shutil.copy2(ROOT / "LICENSE", lic / "meridiandesk-GPL-3.0-only.txt")
    table = json.loads((ROOT / "src/svc/about/third_party.json").read_text(encoding="utf-8"))
    for c in table:
        if c.get("os") not in (None, "win") or (c["name"] == "wintun" and not with_wintun):
            continue
        shutil.copy2(ROOT / c["license_file"], lic / f"{c['name']}-{c['license'].split(' ')[0].split('（')[0]}.txt")


def sign(files: list[Path]):
    thumb = os.environ.get("MERIDIANDESK_SIGN_THUMBPRINT")
    if not thumb:
        print("  ！没设 MERIDIANDESK_SIGN_THUMBPRINT：安装包没签名（D-09 的发布证书由开发者本人生成，见 docs/system/runbook.md）", flush=True)
        return
    tool = shutil.which("signtool") or next(iter(sorted(Path(r"C:\Program Files (x86)\Windows Kits\10\bin").glob("*/x64/signtool.exe"))), None)
    if not tool:
        raise SystemExit("设了签名指纹但找不到 signtool（Windows SDK）")
    run([tool, "sign", "/sha1", thumb, "/fd", "sha256", *files])


def stamp_versions(version: str):
    """三个程序写上 Meridian Desk 的版本信息（任务管理器显示的名字，tools/build/winres.py），要在签名前。"""
    rc = next(iter(sorted(Path(r"C:\Program Files (x86)\Windows Kits\10\bin").glob("*/x64/rc.exe"), reverse=True)), None)
    if not rc:
        raise SystemExit("找不到 rc.exe（Windows SDK）：写不了程序的版本信息")
    for name in COMPONENTS.values():
        winres.stamp(STAGE / name, rc, version)


def wix_id(prefix: str, rel: str) -> str:
    return prefix + hashlib.sha1(rel.lower().encode()).hexdigest()[:20]


def wxs(version: str) -> str:
    """按安装目录里的文件生成 WiX 源文件。每个文件一个组件（GUID 由 WiX 按路径算，升级时同一文件算出同一个）。"""
    dirs: dict[str, list[Path]] = {}
    for f in sorted(STAGE.rglob("*")):
        if f.is_file():
            dirs.setdefault(f.parent.relative_to(STAGE).as_posix(), []).append(f)

    def component(f: Path) -> str:
        rel = f.relative_to(STAGE).as_posix()
        body = f'<File Id="{wix_id("f", rel)}" Source={quoteattr(str(f))} KeyPath="yes" />'
        if f.name == COMPONENTS["组网服务"]:
            body += (
                f'<ServiceInstall Name="{SERVICE}" DisplayName="{PRODUCT_NAME}" Type="ownProcess" Start="auto" ErrorControl="normal" '
                f'Account="LocalSystem" Description="{PRODUCT_NAME} 的组网服务。">'
                '<PermissionEx Sddl="D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;LCRPRC;;;IU)" /></ServiceInstall>'
                f'<ServiceControl Id="svcCtl" Name="{SERVICE}" Stop="both" Remove="uninstall" Wait="yes" />')
        return f'<Component Id="{wix_id("c", rel)}" Bitness="always64">{body}</Component>'

    def tree(rel: str, indent: str) -> str:
        out = [indent + component(f) for f in dirs.get(rel, [])]
        prefix = "" if rel == "." else rel + "/"
        children = sorted({d[len(prefix):].split("/")[0] for d in dirs if d not in (".", rel) and d.startswith(prefix)})
        for name in children:
            sub = name if rel == "." else f"{rel}/{name}"
            out.append(f'{indent}<Directory Id="{wix_id("d", sub)}" Name={quoteattr(name)}>')
            out.append(tree(sub, indent + "  "))
            out.append(f"{indent}</Directory>")
        return "\n".join(out)

    return f'''<?xml version="1.0" encoding="utf-8"?>
<!-- 由 tools/build/package_win.py 生成，不要手改 -->
<Wix xmlns="http://wixtoolset.org/schemas/v4/wxs" xmlns:util="http://wixtoolset.org/schemas/v4/wxs/util">
  <Package Name="{PRODUCT_NAME}" Manufacturer="Meridian Desk" Version="{version}" UpgradeCode="{UPGRADE_CODE}"
           Language="2052" Codepage="936" Scope="perMachine" InstallerVersion="500">
    <MajorUpgrade AllowDowngrades="yes" Schedule="afterInstallInitialize" />
    {official_check()}
    {close_old_programs()}
    <MediaTemplate EmbedCab="yes" CompressionLevel="high" />
    <Property Id="ARPURLINFOABOUT" Value="{stamp_source_url()}" />
    <Icon Id="MeridianIcon" SourceFile={quoteattr(str(PRODUCT_ICON))} />
    <Property Id="ARPPRODUCTICON" Value="MeridianIcon" />
    <Property Id="INSTALLFOLDER" Secure="yes" />
    <Property Id="AUTOSTART" Secure="yes" />
    <UI><EmbeddedUI SourceFile={quoteattr(str(INSTALLER_UI))} /></UI>
    <Binary Id="MeridianActions" SourceFile={quoteattr(str(INSTALLER_UI))} />
    <CustomAction Id="ResolveOptions" BinaryRef="MeridianActions" DllEntry="ResolveOptions" Execute="immediate" Return="check" />
    <CustomAction Id="SecureInstallFolder" BinaryRef="MeridianActions" DllEntry="SecureInstallFolder" Execute="deferred" Impersonate="no" Return="check" />
    <CustomAction Id="ConfigureAutoStart" BinaryRef="MeridianActions" DllEntry="ConfigureAutoStart" Execute="deferred" Impersonate="no" Return="check" />
    <!-- 虚拟显示器驱动（R-048）：装不上不拦安装。升级时旧版的卸载不撤驱动（UPGRADINGPRODUCTCODE），不然每次更新都拆装一遍 -->
    <CustomAction Id="InstallVirtualDisplay" BinaryRef="MeridianActions" DllEntry="InstallVirtualDisplay" Execute="deferred" Impersonate="no" Return="ignore" />
    <CustomAction Id="RemoveVirtualDisplay" BinaryRef="MeridianActions" DllEntry="RemoveVirtualDisplay" Execute="deferred" Impersonate="no" Return="ignore" />
    <SetProperty Id="InstallVirtualDisplay" Value="[INSTALLFOLDER]vdisplay" Before="InstallVirtualDisplay" Sequence="execute" Condition="NOT (REMOVE~= &quot;ALL&quot;)" />
    <SetProperty Id="SecureInstallFolder" Value="[INSTALLFOLDER]" Before="SecureInstallFolder" Sequence="execute" Condition="NOT (REMOVE~= &quot;ALL&quot;)" />
    <SetProperty Id="ConfigureAutoStart" Value="[AUTOSTART]" Before="ConfigureAutoStart" Sequence="execute" Condition="NOT (REMOVE~= &quot;ALL&quot;)" />
    <InstallExecuteSequence>
      <Custom Action="ResolveOptions" Before="CostFinalize" Condition="NOT (REMOVE~= &quot;ALL&quot;)" />
      <Custom Action="SecureInstallFolder" Before="InstallFiles" Condition="NOT (REMOVE~= &quot;ALL&quot;)" />
      <Custom Action="InstallVirtualDisplay" After="InstallFiles" Condition="NOT (REMOVE~= &quot;ALL&quot;)" />
      <Custom Action="RemoveVirtualDisplay" After="StopServices" Condition="REMOVE~=&quot;ALL&quot; AND NOT UPGRADINGPRODUCTCODE" />
      <Custom Action="ConfigureAutoStart" After="InstallServices" Condition="NOT (REMOVE~= &quot;ALL&quot;)" />
    </InstallExecuteSequence>
    <StandardDirectory Id="ProgramFiles64Folder">
      <Directory Id="INSTALLFOLDER" Name="{PRODUCT_NAME}">
{tree(".", "        ")}
        <Component Id="agentRun" Bitness="always64" Condition="AUTOSTART = &quot;1&quot;">
          <RegistryValue Root="HKLM" Key="SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run" Name="{AGENT_VALUE}" Type="string"
                         Value="&quot;[INSTALLFOLDER]{COMPONENTS["主界面"]}&quot; --agent" KeyPath="yes" />
          <!-- 不等服务起来（Wait=no）：等的话服务一启动就退出时，Windows Installer 会反复重试几分钟，安装卡在 80%
               （2026-12-11 在装着官方 Tailscale 的电脑上遇到）。装完由主界面的“本机服务异常”提示接手。 -->
          <ServiceControl Id="StartAutoService" Name="{SERVICE}" Start="install" Wait="no" />
        </Component>
        <Component Id="installSettings" Bitness="always64">
          <!-- 安装文件夹不继承上级权限（R-020/R-022）：第二块硬盘根目录给已验证用户的“修改”是可继承的，继承下来
               普通用户就能替换 SYSTEM 服务的程序。只给 SYSTEM、管理员完全控制，Users 读和运行；子文件夹和文件照此继承。 -->
          <CreateFolder><PermissionEx Sddl="D:PAI(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;0x1200a9;;;BU)" /></CreateFolder>
          <RegistryValue Root="HKLM" Key="SOFTWARE\\MeridianDesk" Name="InstallPath" Type="string" Value="[INSTALLFOLDER]" KeyPath="yes" />
          <RegistryValue Root="HKLM" Key="SOFTWARE\\MeridianDesk" Name="AgentPath" Type="string" Value="[INSTALLFOLDER]{COMPONENTS["主界面"]}" />
          <RegistryValue Root="HKLM" Key="SOFTWARE\\MeridianDesk" Name="AutoStart" Type="string" Value="[AUTOSTART]" />
        </Component>
      </Directory>
    </StandardDirectory>
    <StandardDirectory Id="ProgramMenuFolder">
      <Component Id="startMenu" Guid="{uuid.uuid5(uuid.UUID(UPGRADE_CODE), "start-menu")}">
        <Shortcut Id="appShortcut" Name="{PRODUCT_NAME}" Target="[INSTALLFOLDER]{COMPONENTS["主界面"]}" WorkingDirectory="INSTALLFOLDER" Icon="MeridianIcon" />
        <RegistryValue Root="HKLM" Key="SOFTWARE\\MeridianDesk" Name="startMenu" Type="integer" Value="1" KeyPath="yes" />
      </Component>
    </StandardDirectory>
    <StandardDirectory Id="DesktopFolder">
      <Component Id="desktopLink" Guid="{uuid.uuid5(uuid.UUID(UPGRADE_CODE), "desktop")}">
        <Shortcut Id="desktopShortcut" Name="{PRODUCT_NAME}" Target="[INSTALLFOLDER]{COMPONENTS["主界面"]}" WorkingDirectory="INSTALLFOLDER" Icon="MeridianIcon" />
        <RegistryValue Root="HKLM" Key="SOFTWARE\\MeridianDesk" Name="desktopShortcut" Type="integer" Value="1" KeyPath="yes" />
      </Component>
    </StandardDirectory>
    <Feature Id="Main" Title="{PRODUCT_NAME}">
      <ComponentRef Id="agentRun" />
      <ComponentRef Id="installSettings" />
      <ComponentRef Id="desktopLink" />
      <ComponentRef Id="startMenu" />
{chr(10).join(f'      <ComponentRef Id="{wix_id("c", f.relative_to(STAGE).as_posix())}" />' for fs in dirs.values() for f in fs)}
    </Feature>
  </Package>
</Wix>
'''


def close_old_programs() -> str:
    """升级、卸载前结束正在运行的主界面、后台模式和推流进程（R-028）。一键更新是组网服务用 msiexec /qn 静默装的，没人点
    “文件正在使用”的提示，不结束的话旧程序被挪进 Config.Msi 接着跑：旧后台模式占着“只开一个”的位置、组网服务又不认它
    （提示条没能显示），旧推流进程占着一半端口（那台电脑没有认出这台电脑）——2026-12-11 用户从 0.1.5 升 0.1.6 后两样都遇到。
    直接结束进程（TerminateProcess，等 WiX 默认的几秒），不发 WM_CLOSE：主界面关窗口只是收到托盘，推流进程没有窗口。
    装好后新的组网服务拉起推流进程和后台模式，按“版本变了”重新打开主界面（src/svc/node/reopen.go）；组网服务启动时
    也会结束残留的推流进程（cmd/meridiandesk-svc/host_windows.go），这里是第一道。
    第一次装不检查：那时不会有我们的程序在跑，开发机上开着的开发版不该被安装包关掉。"""
    cond = quoteattr('WIX_UPGRADE_DETECTED OR REMOVE~="ALL"')
    return "\n    ".join(f'<util:CloseApplication Id="{i}" Target="{t}" TerminateProcess="0" RebootPrompt="no" Condition={cond} />'
                         for i, t in (("oldMeridian", COMPONENTS["主界面"]), ("oldMeridianHost", COMPONENTS["推流"]),
                                      # 0.1.33 及以前的程序名（specs/004）：0.1.34 漏了这两个，旧推流进程留着占端口，
                                      # 2026-12-12 用户升级后 Win 控制 Win 有画面、鼠标键盘不动
                                      ("legacyUi", LEGACY_COMPONENTS["主界面"]), ("legacyHost", LEGACY_COMPONENTS["推流"])))


def official_check(target: str = OFFICIAL_GUI) -> str:
    """D-11 的安装前检查。target 只给验证脚本换成一个假进程名（不碰电脑上真的官方客户端）。
    RebootPrompt="no"：用户点了重试但程序还在时不要改成“重启后再装”，直接再提示。"""
    return (f'<util:CloseApplication Id="officialTailscale" Target={quoteattr(target)} Description={quoteattr(OFFICIAL_PROMPT)}'
            f' PromptToContinue="yes" RebootPrompt="no" Condition="NOT Installed AND NOT WIX_UPGRADE_DETECTED" />')


def util_ext() -> Path:
    """WiX 工具扩展的 dll。本机编 Sunshine 时已装在 build/sunshine/.wix；都没有就装进 build/.wix（从 NuGet 下载）。"""
    for base in (BUILD / ".wix", BUILD / "sunshine" / ".wix"):
        hit = sorted(base.glob(f"extensions/{UTIL_EXT}/**/WixToolset.Util.wixext.dll"))
        if hit:
            return hit[0]
    run([WIX, "extension", "add", UTIL_EXT], cwd=BUILD)
    return util_ext()


def stamp_source_url() -> str:
    # 按正则取：gofmt 会随同组变量名的长短改对齐空格（加 updateURL 后从两个空格变成三个，0.1.7 打包时踩到）
    src = (ROOT / "src/svc/cmd/meridiandesk-svc/main.go").read_text(encoding="utf-8")
    m = re.search(r'\bsourceURL\s*=\s*"([^"]+)"', src)
    if not m:
        raise SystemExit("main.go 里找不到 sourceURL")
    return m.group(1)


def ensure_wix():
    if WIX.exists():
        return
    print(f"装 WiX {WIX_VERSION}（dotnet 工具，装进 build/.wix）", flush=True)
    run(["dotnet", "tool", "install", "--tool-path", WIX.parent, "wix", "--version", WIX_VERSION])


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--allow-missing-wintun", action="store_true", help="没有 wintun.dll 也打（只用来看体积和安装流程）")
    args = ap.parse_args()
    version = stamp.version()
    if not os.environ.get("MERIDIANDESK_UPDATE_TOKEN", "").strip():
        # 没有令牌编出来的组网服务读不了私有发布仓库，当开发构建：装好后永远查不到新版本（R-028）。不拦，测试包照样能打
        print("注意：没设 MERIDIANDESK_UPDATE_TOKEN，这个包装好后不会自动更新（docs/system/runbook.md「发布仓库令牌」）", flush=True)
    run(["cmd", "/d", "/c", ROOT / "tools" / "build" / "meridian_installer.cmd"])
    if STAGE.exists():
        shutil.rmtree(STAGE)
    STAGE.mkdir(parents=True)
    seen: dict[str, Path] = {}
    build_svc()
    seen[COMPONENTS["组网服务"]] = STAGE / COMPONENTS["组网服务"]
    stage_ui(seen)
    stage_host(seen)
    with_wintun = stage_wintun(seen, args.allow_missing_wintun)
    stage_vdisplay(seen)
    stage_licenses(seen, with_wintun)
    stamp_versions(version)
    sign([INSTALLER_UI, *(STAGE / n for n in COMPONENTS.values())])
    ensure_wix()
    src = BUILD / "package" / "win" / "meridiandesk.wxs"
    src.write_text(wxs(version), encoding="utf-8", newline="\n")
    DIST.mkdir(exist_ok=True)
    out = DIST / f"Meridian-Desk-{version}-win-x64.msi"
    print("打 MSI", flush=True)
    run([WIX, "build", src, "-arch", "x64", "-ext", util_ext(), "-o", out])
    sign([out])
    print(f"PACKAGE_OK {out} {out.stat().st_size / 1e6:.1f} MB{'' if with_wintun else '（缺 wintun）'}")


if __name__ == "__main__":
    main()
