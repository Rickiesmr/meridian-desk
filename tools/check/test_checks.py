"""检查脚本的违规演示：在临时目录里故意造一处违规，确认每个检查都会报出来；再造合格的样子，确认不误报。

运行：python tools/check/test_checks.py（tools/test.py 会自动跑）。
"""
from __future__ import annotations

import json
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import comments, contrast, data_dict, deferrals, error_texts, listen_addr, log_secrets, qml_imports, tokens, upstream_patches  # noqa: E401,E402
from commit_msg import check_message  # noqa: E402
from _common import ROOT  # noqa: E402


class Tree:
    """临时仓库目录。"""

    def __init__(self):
        self.root = Path(tempfile.mkdtemp(prefix="meridiandesk-check-"))

    def write(self, rel: str, text: str):
        p = self.root / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text, encoding="utf-8")
        return self

    def close(self):
        shutil.rmtree(self.root, ignore_errors=True)


class CheckDemos(unittest.TestCase):
    def setUp(self):
        self.t = Tree()

    def tearDown(self):
        self.t.close()

    def assertCatches(self, mod, n=1):
        problems = mod.check(self.t.root)
        self.assertGreaterEqual(len(problems), n, f"{mod.__name__} 没报出违规")
        return problems

    def assertClean(self, mod):
        self.assertEqual(mod.check(self.t.root), [])

    def test_comments(self):
        self.t.write("src/svc/a/a.go", "package a\n")
        self.assertCatches(comments)
        self.t.write("src/svc/a/a.go", "// Package a 做某事（R-001）。\npackage a\n")
        self.assertClean(comments)
        self.t.write("src/host/x.h", "// 推流扩展（R-008）。\n\nclass Foo {\n};\nint bar(int x);\n")
        self.assertCatches(comments, 2)
        self.t.write("src/host/x.h", "// 推流扩展（R-008）。\n/// Foo 做某事。\nclass Foo {\n};\n/// bar 返回 x。\nint bar(int x);\n")
        self.assertClean(comments)
        self.t.write("src/ui/base/OdButton.qml", "// 按钮。\nItem {\n    property int size\n}\n")
        self.assertCatches(comments)

    def test_error_texts(self):
        md = "## 错误码\n\n| 码 | 文字 |\n|---|---|\n| `BUSY` | 正在被 %1 控制 |\n| `NO_IPV6` | 没有公网 IPv6 |\n\n## 状态标签\n| `X` | y |\n"
        self.t.write("src/protocol/errors.md", md)
        self.t.write("src/app/ipc/ipcclient.cpp", '{"BUSY", QT_TRANSLATE_NOOP("codes", "正在被 %1 控制")},\n')
        self.assertCatches(error_texts)  # 缺 NO_IPV6
        self.t.write("src/app/ipc/ipcclient.cpp", '{"BUSY", QT_TRANSLATE_NOOP("codes", "正在被控制")},\n'
                     '{"NO_IPV6", QT_TRANSLATE_NOOP("codes", "没有公网 IPv6")},\n')
        self.assertCatches(error_texts)  # BUSY 文字不一样
        self.t.write("src/app/ipc/ipcclient.cpp", '{"BUSY", QT_TRANSLATE_NOOP("codes", "正在被 %1 控制")},\n'
                     '{"NO_IPV6", QT_TRANSLATE_NOOP("codes", "没有公网 IPv6")},\n')
        self.assertClean(error_texts)

    def test_listen_addr(self):
        self.t.write("src/svc/peer/p.go", '// 协议。\npackage peer\nfunc f() { net.Listen("tcp", ":47990") }\n')
        self.assertCatches(listen_addr)
        self.t.write("src/svc/peer/p.go", '// 协议。\npackage peer\nfunc f() { net.Listen("tcp", net.JoinHostPort(tsIP, "47990")) }\n')
        self.assertClean(listen_addr)
        self.t.write("src/host/h.cpp", "// x\nsa.sin_addr.s_addr = INADDR_ANY;\n")
        self.assertCatches(listen_addr)

    def test_log_secrets(self):
        self.t.write("src/svc/net/n.go", '// 组网。\npackage net\nfunc f() { log.Info("登录", "auth_key", k) }\n')
        self.assertCatches(log_secrets)
        self.t.write("src/svc/net/n.go", '// 组网。\npackage net\nfunc f() { log.Info("登录成功", "node", name) }\n')
        self.assertClean(log_secrets)

    def test_tokens(self):
        self.t.write("src/ui/device/DeviceRow.qml", '// 行。\nRectangle {\n    color: "#FF0000"\n    width: 120\n    Behavior on x { NumberAnimation { duration: 300 } }\n}\n')
        self.assertCatches(tokens, 3)
        self.t.write("src/ui/device/DeviceRow.qml", "// 行。\nRectangle {\n    color: Theme.card\n    width: Theme.size.rowHeight\n    anchors.margins: 0\n}\n")
        self.assertClean(tokens)

    def test_contrast(self):
        ok = {"color": {"light": {"card": "#FFFFFF", "text1": "#1D1D1F", "text2": "rgba(60,60,67,0.82)", "text3": "rgba(60,60,67,0.72)",
                                  "green": "#1A7F37", "orange": "#9F5300", "red": "#D12C22", "accent": "#0066D6", "onAccent": "#FFFFFF",
                                  "streamTitle": "#FFFFFF", "streamTitleText": "#1D1D1F", "streamTitleGreen": "#1A7F37",
                                  "streamTitleOrange": "#9F5300", "accentTop": "#1A70E0", "accentBottom": "#0A66DA", "surfaceTop": "#FFFFFF", "stopTop": "#D93A30",
                                  "glassTop": "#383D4B", "glassBottom": "#191C25", "streamText": "#FFFFFF", "streamRed": "#FF8A80", "streamGrooveBottom": "#F0F3F8"}}}
        self.t.write(contrast.TOKENS, json.dumps(ok))
        self.assertClean(contrast)
        ok["color"]["light"]["green"] = "#34C759"  # 苹果原色绿做小字只有约 2.2:1
        self.t.write(contrast.TOKENS, json.dumps(ok))
        self.assertCatches(contrast)

    def test_qml_imports(self):
        self.t.write("src/ui/base/Button.qml", "// 按钮。\nItem { property var m: DeviceListVm }\n")
        self.assertCatches(qml_imports, 2)  # 没有 Od 前缀 + 基础组件引用视图模型
        self.t.write("src/ui/base/Button.qml", "// 按钮。\nItem {}\n")
        self.t.write("src/ui/pages/Devices.qml", "// 页。\nItem { Component.onCompleted: { var x = new XMLHttpRequest() } }\n")
        problems = self.assertCatches(qml_imports, 3)
        self.assertTrue(any("XMLHttpRequest" in p or "请求" in p for p in problems))
        shutil.rmtree(self.t.root / "src")
        self.t.write("src/ui/base/OdButton.qml", "// 按钮。\nItem {}\n").write("src/ui/pages/DevicesPage.qml", "// 页。\nItem {}\n")
        self.assertClean(qml_imports)
        self.t.write("src/ui/device/Big.qml", "// 大。\n" + "Item {}\n" * 201)
        self.assertCatches(qml_imports)
        shutil.rmtree(self.t.root / "src")
        split = "// 盖。\nWindow {\n    flags: Qt.Tool\n    property bool mac: true\n        | Qt.WindowTransparentForInput\n}\n"
        self.t.write("src/ui/host/Cover.qml", split)
        self.assertCatches(qml_imports, 1)  # 续行接到了属性上（0.1.28 防窥画面挡鼠标）
        self.t.write("src/ui/host/Cover.qml", split.replace("    property bool mac: true\n        | Qt.WindowTransparentForInput\n",
                                                             "        | Qt.WindowTransparentForInput\n    property bool mac: true\n"))
        self.assertClean(qml_imports)

    def test_data_dict(self):
        go = '// 配置。\npackage config\nconst CurrentVersion = 2\ntype S struct {\n\tA bool `json:"allow_control"`\n\tB bool `json:"newField"`\n}\n'
        self.t.write("src/svc/config/s.go", go).write(data_dict.DICT, "| `allow_control` |\n")
        problems = self.assertCatches(data_dict, 3)  # 驼峰 + 未登记 + 缺 v1 迁移
        self.assertEqual(len(problems), 3, problems)
        go_ok = go.replace("newField", "new_field").replace("const CurrentVersion = 2", "const CurrentVersion = 2\nvar m = map[int]int{\n\t1: 0,\n}")
        self.t.write("src/svc/config/s.go", go_ok).write(data_dict.DICT, "| `allow_control` |\n| `new_field` |\n")
        self.assertClean(data_dict)

    def test_deferrals(self):
        design = "| K-06 | 分享与允许：分享页、允许弹窗 | x |\n| K-09 | 断网自动重连 | 串流窗口 |\n"
        self.t.write("specs/001-x/design.md", design)
        self.t.write("src/ui/a/A.qml", "// 检查器的渲染图、延迟曲线随 K-09 补。\nItem {}\n")
        self.assertCatches(deferrals)  # K-09 那一行没提渲染图、延迟曲线（2026-12-09 复盘的真实例子）
        self.t.write("src/ui/a/A.qml", "// 收不到（单向门 U-10）的允许弹窗随 K-12 接。\nItem {}\n")
        self.assertCatches(deferrals)  # 没有 K-12 这一片
        self.t.write("src/ui/a/A.qml", "// 允许弹窗（AllowPrompt，见 3b）随 K-06 接；侧栏（分享管理随 K-06 加）。\nItem {}\n")
        self.assertCatches(deferrals)  # “分享管理”不在 K-06 那一行
        self.t.write("specs/001-x/design.md", design.replace("分享页", "分享页（侧栏分享管理）"))
        self.assertClean(deferrals)

    def test_commit_msg(self):
        self.assertTrue(check_message("改了点东西"))
        self.assertTrue(check_message("feat: 加功能\n正文没空行"))
        self.assertEqual(check_message("feat(daemon): 推流进程 10 秒内重启（R-009）\n\n为什么……"), [])
        self.assertEqual(check_message("Merge branch 'x'"), [])

    def test_upstream_patches(self):
        if not shutil.which("git"):
            self.skipTest("没有 git")
        mod = self.t.root / "upstream/demo"
        mod.mkdir(parents=True)
        g = lambda *a: subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@example.invalid", "-c", "i18n.commitEncoding=utf-8", *a], cwd=mod, check=True, capture_output=True)
        g("init", "-q")
        (mod / "a.c").write_text("int a;\n", encoding="utf-8")
        g("add", ".")
        g("commit", "-qm", "base")
        g("tag", "v1")
        self.t.write("upstream/PATCHES.md", "| 名字 | 标签 |\n|---|---|\n| demo | `v1` |\n")
        self.assertClean(upstream_patches)
        (mod / "a.c").write_text("int a;\nint b;\n", encoding="utf-8")
        g("commit", "-qam", "随便改改")
        self.assertCatches(upstream_patches, 3)  # 标题、没登记、没注释
        g("reset", "-q", "--hard", "v1")
        (mod / "a.c").write_text("int a;\nint b; // meridiandesk: 只监听组网地址（R-004）\n", encoding="utf-8")
        g("commit", "-qam", "meridiandesk: 只监听组网地址")
        self.t.write("upstream/PATCHES.md", "| 名字 | 标签 |\n|---|---|\n| demo | `v1` |\n\n| demo | x | meridiandesk: 只监听组网地址 |\n")
        self.assertClean(upstream_patches)


class RealRepo(unittest.TestCase):
    """真实仓库当前应全部通过。"""

    def test_repo_clean(self):
        for mod in (comments, contrast, data_dict, listen_addr, log_secrets, qml_imports, tokens, upstream_patches):
            self.assertEqual(mod.check(ROOT), [], mod.__name__)


if __name__ == "__main__":
    unittest.main(verbosity=1)
