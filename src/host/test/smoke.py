"""src/host 冒烟测试：编 hostctl_smoke（MSYS2 + 静态 Qt，和推流进程同一套），起一个真实组网服务（测试构建，假组网），
让 hostctl_smoke 扮演推流进程走一遍 hostctl，中途杀掉组网服务看它是否收到 lost 并拒绝开流（第 4 步模型检查 F2）。
先跑一遍同一目录的单元测试（host_unit）。

用法（仓库根目录）：python -X utf8 src/host/test/smoke.py
只在 Windows 上跑（MSYS2 工具链）；Mac 一侧随 CI 构建验。
"""
from __future__ import annotations

import json
import os
import subprocess
import sys
import tempfile
import time
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tests" / "acceptance"))
from fakenet import FakeNet  # noqa: E402
import live  # noqa: E402

MSYS = Path(r"C:\msys64")
OUT = ROOT / "build" / "host-smoke"


def build_smoke():
    """在 MSYS2 UCRT64 里配置、编译。代码生成器取 qt6-grpc 包（静态 Qt 里没有）。"""
    root = ROOT.as_posix()
    cmd = (f'cmake -S "{root}/src/host/test" -B "{OUT.as_posix()}" -G Ninja -DCMAKE_BUILD_TYPE=Release '
           f'-DCMAKE_PREFIX_PATH=/ucrt64/qt6-static -DQT_HOST_PATH=/ucrt64 '
           f'-DQt6ProtobufTools_DIR=/ucrt64/lib/cmake/Qt6ProtobufTools -DQt6GrpcTools_DIR=/ucrt64/lib/cmake/Qt6GrpcTools '
           f'&& cmake --build "{OUT.as_posix()}"')
    env = dict(os.environ, MSYSTEM="UCRT64", CHERE_INVOKING="1")
    subprocess.run([str(MSYS / "usr" / "bin" / "bash.exe"), "-lc", cmd], env=env, check=True)


def main() -> int:
    build_smoke()
    # 不经组网服务也能验的规则（R-044 的缩放换算和改回）；读缩放那条在真屏幕上只读地核对
    unit = subprocess.run([str(OUT / "host_unit.exe"), "--gtest_brief=1"], text=True, encoding="utf-8", errors="replace", capture_output=True,
                          env=dict(os.environ, PATH=str(MSYS / "ucrt64" / "bin") + os.pathsep + os.environ["PATH"]))
    print(unit.stdout.rstrip())
    if unit.returncode != 0:
        return 1
    live.build()
    net = FakeNet()
    node = net.add("测试电脑", "我", "win", logged_in=True)
    d = Path(tempfile.mkdtemp(prefix="meridiandesk-host-smoke-"))
    (d / "settings.json").write_text(json.dumps({"schema_version": 1, "allow_control": True}))
    env = dict(os.environ, MERIDIANDESK_DATA_DIR=str(d), MERIDIANDESK_FAKENET=net.base, MERIDIANDESK_FAKENET_TOKEN=node.token,
               MERIDIANDESK_INSTALL_ID=str(uuid.uuid4()), MERIDIANDESK_FAKE_OS="win")
    svc = subprocess.Popen([str(live.BIN / ("meridiandesk-svc" + live.EXE))], env=env,
                           stdout=open(d / "svc.txt", "w", encoding="utf-8"), stderr=subprocess.STDOUT)
    f = d / "hostctl.addr"
    while not f.exists():
        if svc.poll() is not None:
            print((d / "svc.txt").read_text(errors="replace"))
            return 1
        time.sleep(0.05)
    addr = f.read_text().strip()

    # PATH 加 MSYS2 运行库（zlib、OpenSSL 等，打包时随推流进程一起带）
    env = dict(os.environ, MERIDIANDESK_HOSTCTL="http://" + addr, PATH=str(MSYS / "ucrt64" / "bin") + os.pathsep + os.environ["PATH"])
    smoke = subprocess.Popen([str(OUT / "hostctl_smoke.exe")], env=env,
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace")
    ok, killed_at, lost_in = False, None, None
    try:
        for line in smoke.stdout:
            print("  " + line.rstrip())
            if line.startswith("WAIT_LOST"):
                svc.kill()  # 模拟组网服务崩溃
                killed_at = time.monotonic()
            if line.startswith("LOST") and killed_at is not None:
                lost_in = time.monotonic() - killed_at
                print(f"  组网服务退出后 {lost_in:.3f} 秒推流进程断开全部客户端（T-C4-2 要求 1 秒内）")
            if line.startswith("DONE"):
                ok = lost_in is not None and lost_in <= 1.0
        smoke.wait(30)
    finally:
        if svc.poll() is None:
            svc.kill()
        net.close()
    print("冒烟测试：" + ("通过" if ok and smoke.returncode == 0 else "失败"))
    return 0 if ok and smoke.returncode == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
