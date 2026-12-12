"""验收测试的驱动层：用业务语言描述“一群电脑、几个人、一个假的组网”，用例只调用这里的动作。

第 2 步只定动作的名字和含义（用例层），每个动作都抛 Pending；第 5 步按切片把动作接到真实组件上（live.py：
组网服务的测试构建 + 假组网 fakenet.py，驱动扮演主界面、后台模式和推流进程，design.md「验收驱动层架构」）。
还没接的动作照旧抛 Pending。

给实现驱动层的约定（用例依赖这些，改了要先改用例）：
- 组网不连真实 Tailscale：由假的 LocalAPI 模拟账号、设备、分享和 WhoIs；时间由 Fleet.advance 推进的假时钟决定。
- 返回“秒数”的动作（登录、重新检测、断开、出第一帧）：由驱动用假时钟从动作发出起，测到界面或画面上可观察到变化为止；
  不转述程序自己报的数。
- 返回“文字”的动作：返回界面上实际显示的文字，不是内部状态码。
- 新造的电脑（Fleet.computer，默认 ready=True）：已安装、已登录组网、「允许被控」已打开、系统权限齐全、在线、一个显示器。
  ready=False 表示刚装好：没登录、没开「允许被控」、没授权。
- Attempt 是“活的”：同一次连接尝试的结果会随后续事件（对方允许、拒绝、超时）更新；session 只在真正连上后才有值。
- 验收用例里不写 try/except（会把 Pending 吞掉变成假通过），运行器会检查。

需要两台真机才能判断的部分（画面清晰度、真实延迟、真机重启）见 specs/001-一体化远控/spec.md「测试计划」的实测用例。
"""
from __future__ import annotations

import base64
import collections
import hashlib
import json
import secrets
import sys
import threading
import time
from dataclasses import dataclass, field
from datetime import datetime, timedelta, timezone
from pathlib import Path

# 干跑模式：运行器在 --expect-red 卡口里打开，让 pending() 返回占位值而不是抛错，
# 这样能把用例从头执行到尾，查出测试代码自己的错（拼错动作名、对 None 调方法）。
DRY_RUN = False
FILE_CHUNK = 1 << 20  # 发送浮窗一块的大小（ipc.proto FileChunk.data ≤ 1 MB）
PROXY_TUN_EVERY = 0.3  # 验收构建里组网服务检测虚拟网卡的间隔（秒，src/svc/cmd/meridiandesk-svc/testnet_on.go LocalEvery；真机 3 秒）


class Pending(NotImplementedError):
    """驱动层还没接上。验收运行器把这种失败算作“红在还没实现”。"""


def pending(what: str):
    if DRY_RUN:
        return _placeholder(sys._getframe(1))
    raise Pending(f"还没实现：{what}（第 3 步定接口后接驱动层）")


@dataclass
class Row:
    """设备列表里的一行（R-004、R-008、R-017）。"""
    name: str
    group: str                 # “我的电脑” / “分享给我的”
    os: str                    # “Windows” / “macOS”
    online: bool
    open_for_control: bool     # 「允许被控」是否打开
    is_self: bool = False      # 标“本机”
    connection: str = ""       # “直连” / “中继”，离线时为空
    label: str = ""            # 状态文字：“未开放控制”“正在被 某人 控制”“版本过旧，需升级到 ≥ x.y”“推流服务异常”“等待本机登录”“离线”；正常在线为空
    can_connect: bool = True


@dataclass
class Permission:
    """「允许被控」的一项系统权限检查（R-003）。"""
    name: str                  # “屏幕录制”“辅助功能”“防火墙”
    granted: bool
    action: str = ""           # 界面上这一项的文字：已授权为“已授权”，未授权为按钮“去授权”


class Session:
    """一个远程控制会话，从控制端看（R-007、R-012、R-018）。
    串流窗口（主界面）和被控端推流进程由驱动扮演：画质是串流窗口开流时要的，显示器是推流进程按组网服务的回复采集的；
    显示器名字、切换、重开流放不放行、剪贴板都走真实组网服务。"""

    def __init__(self, attempt: "Attempt | None" = None):
        self._attempt = attempt

    def _ends(self):
        a = self._attempt
        if a is None or a._mine is None:
            return None
        return a._mine, a._host

    def frame(self) -> dict:
        """最近一帧：{"width", "height", "fps", "bitrate_kbps", "display"}；没有画面时返回空字典。"""
        ends = self._ends()
        if ends is None:
            return pending("读会话画面")
        mine, host = ends
        with host.lock:
            q = host.stream_info.get(mine.cert_fp)
            capture = host.capture
        if not q:
            return {}
        names = {d["index"]: d["name"] for d in self._device().get("displays") or []}
        return {"width": q["width"], "height": q["height"], "fps": q["fps"], "bitrate_kbps": q["bitrate_kbps"],
                "display": names.get(capture, "")}

    def has_audio(self) -> bool:
        """声音推给了控制端（串流窗口开流时没选“在被控端放声音”）。真机上听不听得到见 T-R007-7。"""
        ends = self._ends()
        if ends is None:
            return pending("读会话声音")
        mine, host = ends
        with host.lock:
            q = host.stream_info.get(mine.cert_fp)
        return bool(q and q.get("audio_to_client"))

    def _device(self) -> dict:
        """控制端设备列表里的被控端那一行（显示器名字由被控端组网服务统一取）。"""
        a = self._attempt
        return next(d for d in a._mine.settled_devices() if d.get("id") == a._device_id)

    def state(self) -> str:
        """“已连接” / “正在重连” / “已断开：原因”（原因非空）。"""
        if self._attempt is None:
            return pending("读会话状态")
        return self._attempt._state

    def set_quality(self, width: int, height: int, fps: int, bitrate_kbps: int):
        """串流工具条的“画质”：moonlight 按新画质断开再开流（不带放行码，靠会话绑定放行，design.md 第 5 条）。"""
        ends = self._ends()
        if ends is None:
            return pending("调整会话画质")
        mine, host = ends
        host.stream_ended(mine.cert_fp)
        q = dict(live.moonlight_defaults(), width=width, height=height, fps=fps, bitrate_kbps=bitrate_kbps)
        assert self._attempt._launch(q, None), "调画质后重开流被拒"

    def displays(self) -> list[str]:
        """被控端的显示器名称，顺序不代表主次。"""
        if self._ends() is None:
            return pending("列出被控端显示器")
        return [d["name"] for d in self._device().get("displays") or []]

    def main_display(self) -> str:
        """被控端系统设定的主显示器名称。"""
        if self._ends() is None:
            return pending("读被控端主显示器")
        return next(d["name"] for d in self._device().get("displays") or [] if d.get("primary"))

    def switch_display(self, name: str):
        """串流工具条的“显示器”菜单：ipc.SwitchDisplay，等被控端推流进程换好采集的显示器。"""
        ends = self._ends()
        if ends is None:
            return pending("切换被控端显示器")
        mine, host = ends
        index = next(d["index"] for d in self._device().get("displays") or [] if d["name"] == name)
        r = mine.proxy.call(mine.ipc, live.IPC + "SwitchDisplay",
                            {"request_id": self._attempt._rid, "display_index": index})
        assert not r.get("code"), f"切换显示器失败：{r}"
        assert host.wait(lambda: host.capture == index), "被控端推流进程没换显示器"

    def disconnect(self):
        """串流工具条的“断开”：ipc.Disconnect，串流窗口关掉，等控制端看到会话结束。"""
        ends = self._ends()
        if ends is None:
            return pending("控制端断开会话")
        a = self._attempt
        a._by_me = True
        a._decided.clear()
        r = a._mine.proxy.call(a._mine.ipc, live.IPC + "Disconnect", {"request_id": a._rid})
        assert not r.get("code"), f"断开失败：{r}"
        assert a._decided.wait(10), "断开后没收到会话结束"
        # 控制端先收到结束；被控端还要等推流进程回报“已踢掉”才收提示条、回到空闲（第 4 步 F1）。等它收完，
        # 用例接着在被控端上看列表、设置才是会话结束后的样子。推流进程回报被扣着时（并发测试）不等。
        host = a._host
        host.wait(lambda: host.banner is None or host.held_kicks is not None, 5)

    def reconnect(self) -> bool:
        """串流窗口断线后不带放行码重新开流（同一证书、同一组网地址），返回被控端推流进程放没放行。"""
        if self._attempt is None or self._attempt._relaunch is None:
            return pending("重新开流")
        return self._attempt._relaunch()


@dataclass
class Attempt:
    """一次连接尝试，活对象：字段会随对方允许、拒绝、超时更新（见模块说明）。"""
    connected: bool
    message: str = ""          # 没连上时控制端看到的文字：“对方拒绝”“无人响应”“正在被 某人 控制”“等待对方允许”……
    seconds_to_first_frame: float | None = None
    session: Session | None = None
    asked_for: list[str] = field(default_factory=list)  # 控制端被要求做的事：“输入 PIN”“打开浏览器”；同账号应为空
    _state: str = ""
    _relaunch: object = None   # 驱动用：不带放行码再开一次流
    _decided: object = None    # 驱动用：threading.Event，有了结果（放行并开流、被拒、结束）时置位
    _rid: str = ""             # 驱动用：这次请求的编号（ConnectUpdate.request_id）
    _device_id: str = ""       # 驱动用：被控端在控制端列表里的编号
    _mine: object = None       # 驱动用：控制端、被控端的 live.Live
    _host: object = None
    _launch: object = None     # 驱动用：按给定画质开一次流（放行码可为空），返回放没放行
    _by_me: bool = False       # 驱动用：是控制端自己点了断开
    _give_up_at: float = 0.0   # 驱动用：正在重连时组网服务说的放弃时刻（假时钟秒数）
    _stream_down: bool = False  # 驱动用：串流窗口的画面断了（断网时），等组网服务说对方又连得上就重开流


@dataclass
class DirectCard:
    """分享管理页“公网直连”一节（R-036）：连接码、PIN，没开起来时的原因（界面文字，正常为空）。"""
    code: str
    pin: str
    problem: str = ""


@dataclass
class Notice:
    """软件弹出的提醒或通知（R-013、R-014）。"""
    text: str
    link: str = ""


class Computer:
    """一台装了（或没装）本软件的电脑。所有动作都以“在这台电脑上的人”视角发生。"""

    def __init__(self, fleet: "Fleet", name: str, owner: str, os: str, **traits):
        self.fleet, self.name, self.owner, self.os, self.traits = fleet, name, owner, os, traits
        self.live = None  # live.Live：接上真实组件后才有

    # 安装与组网（R-001、R-002、R-013）
    def installed_components(self) -> set[str]:
        """这台电脑的安装包会装上的组件（R-001）：读打好的安装包本身，不在开发机上真装（会注册系统服务）。
        Win：MSI 的文件表里有三个程序，组网服务登记成自动启动的系统服务且带着 wintun.dll、主界面登记成登录后以 --agent 起后台模式，才算装上。"""
        msi = _installer(self.os)
        return _msi_components(msi)

    def login(self) -> float:
        """在首次向导点“登录”并在（假的）浏览器完成授权，返回到界面显示本机组网地址用了几秒。"""
        if self.live is None:
            return pending("首次向导登录组网")
        lv, t0 = self.live, time.monotonic()
        url = lv.proxy.call(lv.ipc, live.IPC + "Login").get("auth_url", "")
        assert url, "Login 没给登录地址"
        lv.net.update(lambda: setattr(lv.node, "logged_in", True))  # 假浏览器里完成授权
        lv.wait(lambda: lv.account.get("address"), 30)
        return time.monotonic() - t0 + self.fleet._elapsed(t0)

    def tailnet_address(self) -> str:
        if self.live is None:
            return pending("读本机组网地址")
        return self.live.account.get("address", "")

    def notices(self) -> list[Notice]:
        """本机后台模式弹过的通知（HostEvent.notice）：标题和正文连成一段，链接是通知上的按钮去的地方。
        先等所有电脑应用了最新组网状态和时钟，再等后台模式那条流安静一会儿（通知是推过来的，没有回执）。"""
        if self.live is None:
            return pending("读本机的提醒和通知")
        lv = self.live
        lv.net.wait_acked([n.token for n in lv.net.nodes.values() if n.listen])
        live.poll(lambda: time.monotonic() - lv.host_at >= 0.3, 3)
        with lv.lock:
            got = list(lv.notices)
        return [Notice(f"{n.get('title', '')}：{n.get('text', '')}", n.get("target", "") if n.get("kind") == "key_expiry" else "")
                for n in got]

    # 被控（R-003、R-011、R-016）
    def allow_control(self, on: bool = True) -> list[Permission]:
        """在设置页拨「允许被控」，返回设置页随即显示的权限清单（ipc.UpdateSettings 后 GetSettings）。"""
        if self.live is None:
            return pending("切换「允许被控」并返回权限检查结果")
        lv = self.live
        s = lv.proxy.call(lv.ipc, live.IPC + "GetSettings")
        s["allow_control"] = on
        r = lv.proxy.call(lv.ipc, live.IPC + "UpdateSettings", s)
        assert not r.get("code"), f"UpdateSettings 回了 {r}"
        ps = lv.proxy.call(lv.ipc, live.IPC + "GetSettings").get("permissions") or []
        return [Permission(name=x["name"], granted=bool(x.get("granted")),
                           action="已授权" if x.get("granted") else "去授权") for x in ps]

    def grant(self, permission: str):
        """模拟用户在系统设置里授予一项权限：Mac 推流进程下一次自查时发现并回报（hostctl.ReportPermissions）。"""
        if self.live is None or self.os != "mac":
            return pending("授予系统权限")
        lv = self.live
        assert permission in lv.perms, f"Mac 上没有这项权限：{permission}"
        lv.perms[permission] = True
        lv.report_permissions()

    def control_status(self) -> str:
        """“可被控” / “未开放控制” / “缺少权限”。"""
        if self.live is None:
            return pending("读本机被控状态")
        me = next(d for d in self.live.settled_devices() if d.get("is_self"))
        label = me.get("label", "")
        return live.LABEL_TEXT.get(label, label) if label else "可被控"

    def reboot(self):
        """重启，停在登录界面（Mac 开了 FileVault 时停在解锁界面）。"""
        # Win 停在登录界面：组网服务按系统状态判定“登录界面例外”，不等提示条（K-05，design.md「提示条判定规则」）。
        # FileVault 的 Mac 停在解锁界面：整机离线，别人的列表按对端缓存显示离线行（K-02，live.reboot）。
        if self.live is None:
            return pending("重启电脑")
        if self.traits.get("filevault"):
            self._wait_peers_know_filevault()
        self.live.reboot()

    def _wait_peers_know_filevault(self, timeout: float = 10):
        """别的电脑要先从状态订阅里知道这台开了 FileVault（存进对端缓存），离线后检查器才写得出“需要本机解锁”。
        真实使用中电脑在线时间远长于这一下；测试里刚建好就重启，整套跑、机器忙时状态推送会晚于重启（偶发失败）。"""
        others = [c for c in self.fleet.computers if c is not self and c.live]
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if all(any(d.get("id") == self.live.install_id and d.get("filevault") for d in c.live.settled_devices(quiet=0.1))
                   for c in others):
                return
            time.sleep(0.1)

    def log_in(self):
        """电脑前的人在登录界面登录（Mac 开了 FileVault 时含解锁）。"""
        if self.live is None:
            return pending("本机登录")
        self.live.log_in()

    # 设备列表与连接（R-004、R-005、R-008、R-017）
    def device_list(self) -> list[Row]:
        if self.live is None:
            return pending("读设备列表")
        rows = []
        for d in self.live.settled_devices():
            online = bool(d.get("online"))
            link = (d.get("link") or {}).get("kind", "")
            label = d.get("label", "")
            fill = d.get("min_app_version", "") if label == "version_too_old" else d.get("controlled_by", "")
            text = live.LABEL_TEXT.get(label, label).replace("{}", fill) if label else ""
            rows.append(Row(name=d["name"], group={"mine": "我的电脑", "shared": "分享给我的"}[d["group"]],
                            os={"win": "Windows", "mac": "macOS"}.get(d.get("os", ""), d.get("os", "")),
                            online=online, open_for_control=bool(d.get("open_for_control")), is_self=bool(d.get("is_self")),
                            connection={"direct": "直连", "relay": "中继"}.get(link, "") if online and not d.get("is_self") else "",
                            label=text, can_connect=bool(d.get("can_connect"))))
        return rows

    def row_detail(self, target: "Computer") -> str:
        """点开列表里某台电脑后看到的说明文字（检查器的状态区，和主界面 DevicesModel 同一套规则）。"""
        if self.live is None or target.live is None:
            return pending("读设备详情")
        return "\n".join(_detail_lines(self._device(target), self.fleet._now()))

    def _device(self, target: "Computer") -> dict:
        d = next((d for d in self.live.settled_devices() if d.get("id") == target.live.install_id), None)
        assert d is not None, f"{self.name} 的列表里没有 {target.name}"
        return d

    def connect(self, target: "Computer") -> Attempt:
        if self.live is None or target.live is None:
            return pending("点击设备发起连接")
        return _connect(self, target)

    def recheck_connection(self, target: "Computer") -> float:
        """点“重新检测”，返回多少秒后列表上的连接方式更新。"""
        if self.live is None or target.live is None:
            return pending("重新检测连接方式")
        t0 = time.monotonic()
        r = self.live.proxy.call(self.live.ipc, live.IPC + "Recheck", {"id": target.live.install_id})
        assert not r.get("code"), f"重新检测失败：{r}"
        self.live.settled_devices()
        return time.monotonic() - t0 + self.fleet._elapsed(t0)

    def relay_help(self, target: "Computer") -> list[str]:
        """点开“中继”看到的原因和处理步骤；直连时为空。"""
        if self.live is None or target.live is None:
            return pending("读中继的原因和处理步骤")
        return _relay_lines(self._device(target))

    # 被控电脑前的人（R-006、R-012）
    def allow_prompts(self) -> list[str]:
        """屏幕上排队的“某人 想控制这台电脑”弹窗，按先后顺序。"""
        if self.live is None:
            return pending("读允许连接弹窗")
        with self.live.lock:
            return [f"{a['who']} 想控制这台电脑" for a in self.live.asks]

    def answer_prompt(self, requester: str, choice: str, always: bool = False):
        """choice：“允许” / “拒绝”。always：勾选“总是允许此人”。屏幕上没有这个人的弹窗时报错（测试写错）。
        后台模式的允许弹窗点了按钮就是 ipc.AnswerRequest（AllowPrompt.qml）。返回前等到：这个人的控制端有了结果
        （允许的已开流、拒绝的看到“对方拒绝”），排在后面、因此被结束的请求（T-R006-7）控制端也看到了原因。"""
        if self.live is None:
            return pending("回答允许连接弹窗")
        assert choice in ("允许", "拒绝"), f"弹窗上只有允许、拒绝：{choice}"
        lv = self.live
        with lv.lock:
            ask = next((x for x in lv.asks if x.get("who") == requester), None)
            assert ask, f"{self.name} 屏幕上没有 {requester} 的弹窗：{[x.get('who') for x in lv.asks]}"
            rid = ask["request_id"]
            theirs = next((a for a in lv.attempts if a._rid == rid), None)
        if theirs is not None:
            theirs._decided.clear()
        r = lv.proxy.call(lv.ipc, live.IPC + "AnswerRequest", {"request_id": rid, "allow": choice == "允许", "always": always})
        assert not r.get("code"), f"AnswerRequest 回了 {r}"
        if theirs is not None:
            assert theirs._decided.wait(15), f"{requester} 的控制端没等到结果"
        _wait_asks_told(lv)

    def banner(self) -> str | None:
        """被控提示条上的文字（格式见术语表「控制者显示名」）；没有提示条时为 None。"""
        if self.live is None:
            return pending("读被控提示条")
        with self.live.lock:
            b = self.live.banner
        if b is None:
            return None
        return f"{b['who']}（{b['from_device']}）正在控制这台电脑" + ("（正在重连）" if b.get("reconnecting") else "")

    def banner_in_streamed_picture(self) -> bool:
        """推给控制方的画面里是否带着提示条（R-012：不应带）。"""
        return pending("比较本地屏幕和推流画面里的提示条")

    def try_close_banner_remotely(self) -> bool:
        """控制方在会话里用远程鼠标点提示条右上角、再按 Esc 和 Alt+F4（Mac 为 ⌘W），返回提示条是否消失。"""
        return pending("控制方尝试关闭被控提示条")

    def banner_disconnect(self) -> float:
        """在提示条上点“断开”，返回控制端画面停止更新用了几秒。"""
        if self.live is None:
            return pending("从提示条断开")
        return self.live.banner_disconnect()  # 断开时不推进假时钟，实际耗时就是全部

    # 并发测试用（spec.md「第 5 步补的测试」T-C4-*；被控端的推流进程、后台模式由驱动扮演，这几个动作改变它们的时序）
    def press_banner_disconnect(self):
        """在提示条上点“断开”，不等结果（并发测试要在收尾途中插别的事）。"""
        if self.live is None:
            return pending("点提示条上的断开")
        self.live.press_disconnect()

    def hold_kicked(self, on: bool = True):
        """推流进程收到踢人指令后先不断开、不回报“已踢掉”，直到 hold_kicked(False)（模拟回报迟到，T-C4-1）。"""
        if self.live is None:
            return pending("让推流进程的回报迟到")
        self.live.hold_kicked(on)

    def streams(self) -> list[str]:
        """推流进程此刻在给哪些控制端推画面（控制端电脑名）。"""
        if self.live is None:
            return pending("读推流进程里的画面")
        return self.live.streams()

    def crash_service(self):
        """组网服务进程崩溃，系统随即把它重新拉起（T-C4-2）。"""
        if self.live is None:
            return pending("让组网服务崩溃")
        self.live.crash_service()

    def hold_banner_reports(self, on: bool = True, deliver: int | None = None):
        """后台模式画好提示条后先不回报（模拟回报迟到，T-C4-3）。hold_banner_reports(False) 按先后发出攒着的回报：
        deliver 为 None 时全部发出、不再攒；是数字时只发最早的这么多条，其余接着攒。"""
        if self.live is None:
            return pending("让提示条回报迟到")
        self.live.hold_reports(on, deliver)

    def restart_agent(self):
        """后台模式退出（提示条随之消失）后马上重新起来。"""
        if self.live is None:
            return pending("后台模式退出再起来")
        self.live.restart_agent()

    def clipboard(self) -> str:
        if self.live is None:
            return pending("读本机剪贴板")
        with self.live.lock:
            return self.live.clip

    def clipboard_image(self) -> bytes:
        """本机剪贴板里对方同步过来的图片（PNG / JPEG 字节）；没有是 b""。"""
        if self.live is None:
            return pending("读本机剪贴板里的图片")
        with self.live.lock:
            return self.live.clip_image

    def copy_image(self, data: bytes) -> str:
        """在本机复制一张图片（截图工具截的图）：主界面 / 后台模式已压成 PNG 或 JPEG，经本机组网服务推给会话另一端。
        返回组网服务回的结果码（空是成功）；对方收下后等它写进剪贴板。"""
        if self.live is None:
            return pending("在本机复制图片")
        lv = self.live
        with lv.lock:
            hosted = lv.banner["request_id"] if lv.banner else ""
        ends = [(a._rid, a._host) for c in self.fleet.computers if c.live for a in c.live.attempts
                if a._mine is lv and a._rid]
        if hosted:
            ends += [(hosted, next((a._mine for a in lv.attempts if a._rid == hosted), None))]
        code = "NOT_IN_SESSION"
        for rid, other in ends:
            lv.clip_seq += 1
            r = lv.proxy.call(lv.ipc, live.IPC + "PushClipboard",
                              {"request_id": rid, "image": base64.b64encode(data).decode(), "seq": lv.clip_seq})
            code = r.get("code", "")
            if code == "" and other is not None:
                other.wait(lambda: other.clip_image == data, timeout=2)
        return code

    def copy(self, text: str):
        """在本机复制文字。会话中两端的主界面（控制端）、后台模式（被控端）监听剪贴板，经本机组网服务推给另一端（D-13）。"""
        if self.live is None:
            return pending("在本机复制文字")
        lv = self.live
        with lv.lock:
            lv.clip = text
            hosted = lv.banner["request_id"] if lv.banner else ""
        # 本机发起过的请求都试一遍，会话结束了的由组网服务回 NOT_IN_SESSION（“只在会话中”由它把关，不靠驱动挑）
        ends = [(a._rid, a._host) for c in self.fleet.computers if c.live for a in c.live.attempts
                if a._mine is lv and a._rid]
        if hosted:
            ends += [(hosted, next((a._mine for a in lv.attempts if a._rid == hosted), None))]
        for rid, other in ends:
            lv.clip_seq += 1
            r = lv.proxy.call(lv.ipc, live.IPC + "PushClipboard", {"request_id": rid, "text": text, "seq": lv.clip_seq})
            assert r.get("code", "") in ("", "TOO_LARGE", "NOT_IN_SESSION"), f"同步剪贴板失败：{r}"
            if r.get("code", "") in ("", "TOO_LARGE") and other is not None:
                # 对方已经收下（推给了它的后台模式或主界面）；等它写进剪贴板，最多等 R-007 的 2 秒
                other.wait(lambda: other.clip and text.startswith(other.clip), timeout=2)

    # 守护和兜底（R-009、R-010）
    def kill_streaming_process(self):
        if self.live is None:
            return pending("让推流进程异常退出")
        self.live.kill_host()

    def streaming_running(self) -> bool:
        if self.live is None:
            return pending("推流进程是否在运行")
        return self.live.host_pid() != 0

    def remote_restart(self, target: "Computer") -> str:
        """在控制端点“远程重启服务”，返回界面文字：“已重启”或“无权操作”。"""
        if self.live is None or target.live is None:
            return pending("远程重启服务")
        r = self.live.proxy.call(self.live.ipc, live.IPC + "RemoteRestart", {"id": target.live.install_id})
        if r.get("code"):
            return live.code_text(r["code"])
        live.poll(lambda: target.live.host_pid() != 0, 5)
        self.live.settled_devices()  # 对方推来的新状态（标记消失）到了列表再返回
        return live.INSPECTOR_TEXT["remote_restarted"]

    def drag_send(self, name: str, data: bytes = b"", *, size: int | None = None) -> str:
        """被控端：往发送浮窗拖一个文件（R-031）。后台模式按 1 MB 一块经本机组网服务发给提示条上那次会话的控制端，
        上一块回成功才发下一块；返回浮窗上的结果文字：“已发送”或错误码对应的文字。
        会话已经断开时用最后一次提示条的会话编号（浮窗还没收起时拖进来的），组网服务据此回“没有进行中的会话”。
        size 是文件大小，不给就是 len(data)；测超大文件时只给大小、不真造数据。"""
        if self.live is None:
            return pending("往发送浮窗拖文件")
        lv = self.live
        with lv.lock:
            rid = lv.banner["request_id"] if lv.banner else lv.last_banner_rid
        total = len(data) if size is None else size
        tid, off = secrets.token_hex(8), 0
        while True:
            piece = data[off:off + FILE_CHUNK]
            last = off + len(piece) >= total
            r = lv.proxy.call(lv.ipc, live.IPC + "SendFileChunk", {
                "request_id": rid or secrets.token_hex(8), "transfer_id": tid, "name": name, "size": total,
                "offset": off, "data": base64.b64encode(piece).decode(), "last": last})
            if r.get("code"):
                return live.code_text(r["code"])
            off += len(piece)
            if last:
                return live.SEND_TEXT["sent"]

    def received_files(self) -> list[tuple[str, bytes]]:
        """控制端主界面会话中收下的文件，按收完的先后：（文件名，内容）（R-031）。存进「下载」时的重名处理在真机验（T-R031-3）。"""
        if self.live is None:
            return pending("读收到的文件")
        lv = self.live
        # 组网服务把最后一块交进 Connect 流就回成功，主界面（驱动）读流是另一个线程：等手上没有拼到一半的再读
        lv.wait(lambda: not lv.partial, 5)
        with lv.lock:
            return list(lv.downloads)

    # —— R-035 反方向：被控端上复制的文件，控制端在面板里下载 ——
    def copy_files(self, files: list[tuple[str, bytes]]) -> str:
        """被控端：在这台电脑上复制文件（资源管理器里 Ctrl+C，或控制者在远程画面里复制）。后台模式把它们放上
        （ipc.OfferFiles，会话编号是提示条上那次），返回“已放上”或错误码的文字；成功后等控制端的面板收到同样多的文件。"""
        if self.live is None:
            return pending("在被控端复制文件")
        lv = self.live
        with lv.lock:
            rid = lv.banner["request_id"] if lv.banner else lv.last_banner_rid
            for name, data in files:
                lv.host_shelf[secrets.token_hex(8)] = (name, data)
            offers = [{"offer_id": k, "name": n, "size": len(d)} for k, (n, d) in lv.host_shelf.items()]
            mines = [a._mine for a in lv.attempts if a.connected]
        r = lv.proxy.call(lv.ipc, live.IPC + "OfferFiles", {"request_id": rid or secrets.token_hex(8), "offers": offers})
        if r.get("code"):
            return live.code_text(r["code"], r.get("detail", ""))
        for mine in mines:
            mine.wait(lambda: len(mine.peer_offers) == len(offers), 5)
        return live.SHELF_TEXT["offered"]

    def peer_files(self) -> list[tuple[str, int]]:
        """控制端：面板“从对方拿文件”里列出的对方复制的文件：（文件名，字节数）。"""
        if self.live is None:
            return pending("读对方复制的文件")
        with self.live.lock:
            return [(o["name"], int(o.get("size", 0))) for o in self.live.peer_offers]

    def fetch(self, name: str) -> str:
        """控制端：在面板里点对方复制的某个文件的「下载」（ipc.FetchFile），等它存好；返回“已存进「下载」”或错误码的文字。
        清单里没有这个名字时拿一个随机编号去要（界面不会这样做，用来验对方只给自己放上的）。"""
        if self.live is None:
            return pending("下载对方复制的文件")
        a = self._controlling()
        if a is None:
            return live.code_text("NOT_IN_SESSION")
        lv = self.live
        with lv.lock:
            oid = next((o["offer_id"] for o in lv.peer_offers if o["name"] == name), secrets.token_hex(8))
            before = len(lv.downloads)
        r = lv.proxy.call(lv.ipc, live.IPC + "FetchFile", {"request_id": a._rid, "offer_id": oid, "transfer_id": secrets.token_hex(8)})
        if r.get("code"):
            return live.code_text(r["code"], r.get("detail", ""))
        lv.wait(lambda: len(lv.downloads) > before, 30)
        with lv.lock:
            ok = any(n == name for n, _ in lv.downloads[before:])
        return live.SHELF_TEXT["saved"] if ok else live.code_text("TRANSFER_BROKEN")

    # —— R-035 串流工具条上的文件传输 ——
    def _controlling(self) -> "Attempt | None":
        """本机正在控制别人的那次连接（控制端主界面发起、已连上）。"""
        for c in self.fleet.computers:
            if c.live:
                with c.live.lock:
                    a = next((x for x in c.live.attempts if x._mine is self.live and x.connected), None)
                if a:
                    return a
        return None

    def _sync_offers(self, a: "Attempt") -> str:
        """把面板里的清单整份交给组网服务（ipc.OfferFiles）；成功后等被控端后台模式收到同样多的文件再返回。"""
        lv = self.live
        offers = [{"offer_id": k, "name": n, "size": z} for k, (n, _, z) in lv.shelf.items()]
        r = lv.proxy.call(lv.ipc, live.IPC + "OfferFiles", {"request_id": a._rid, "offers": offers})
        if r.get("code"):
            return live.code_text(r["code"], r.get("detail", ""))
        a._host.wait(lambda: len(a._host.offers) == len(offers), 5)
        return live.SHELF_TEXT["offered"]

    def offer_files(self, files: list[tuple[str, bytes | None]], *, size: int | None = None) -> str:
        """控制端：把文件放进工具条的“文件传输”面板（拖进来或 Ctrl+V），会话中同步清单给被控端；返回面板上的结果文字：
        “已放上”或错误码对应的文字。size 只在测超大文件时给（这时内容是 None，不真造数据）。
        文件内容留在驱动（主界面）手里：被控端点了下载，Connect 流来 file_wanted 时才按块发。"""
        if self.live is None:
            return pending("往文件传输面板放文件")
        a = self._controlling()
        if a is None:
            return live.code_text("NOT_IN_SESSION")
        added = []
        for name, data in files:
            k = secrets.token_hex(8)
            self.live.shelf[k] = (name, data or b"", len(data) if size is None else size)
            added.append(k)
        text = self._sync_offers(a)
        if text != live.SHELF_TEXT["offered"]:
            for k in added:  # 面板没收下：和主界面一样不留在列表里
                self.live.shelf.pop(k, None)
        return text

    def remove_offer(self, name: str):
        """控制端：在文件传输面板里移除一个放上去的文件。"""
        if self.live is None:
            return pending("从文件传输面板移除文件")
        k = next(k for k, (n, _, _) in self.live.shelf.items() if n == name)
        del self.live.shelf[k]
        return self._sync_offers(self._controlling())

    def shared_files(self) -> list[tuple[str, int]]:
        """被控端：发送浮窗里“对方放上来的文件”，按放上去的顺序：（文件名，字节数）。
        会话已经结束时等组网服务推来的空清单（它和收起提示条一起发）。"""
        if self.live is None:
            return pending("读对方放上来的文件")
        lv = self.live
        if lv.banner is None:
            lv.wait(lambda: not lv.offers, 3)
        with lv.lock:
            return [(o["name"], int(o.get("size", 0))) for o in lv.offers]

    def download(self, name: str) -> str:
        """被控端：在发送浮窗里点某个文件的「下载」，等下完；返回浮窗上的文字：“已存进「下载」”或错误码对应的文字。
        后台模式开 ipc.DownloadFile 流，逐块拼起来（真程序写进「下载」，重名和来自网络标记在真机验，T-R035-3）。"""
        if self.live is None:
            return pending("下载对方放上来的文件")
        lv = self.live
        with lv.lock:
            rid = lv.banner["request_id"] if lv.banner else lv.last_banner_rid
            oid = lv.offer_ids.get(name) or secrets.token_hex(8)
        buf, out, done = bytearray(), {}, threading.Event()

        def on_msg(m):
            if m.get("chunk"):
                buf.extend(base64.b64decode(m["chunk"].get("data", "")))
                out["name"] = m["chunk"]["name"]
            elif "ended" in m:
                out["code"] = (m["ended"] or {}).get("code", "")
                done.set()

        lv.proxy.watch(lv.ipc, live.IPC + "DownloadFile", {
            "request_id": rid or secrets.token_hex(8), "offer_id": oid, "transfer_id": secrets.token_hex(8)},
            on_msg, lambda err: done.set())
        done.wait(60)
        if out.get("code"):
            return live.code_text(out["code"])
        if "code" not in out:
            return "下载没有结束"
        with lv.lock:
            lv.got.append((out.get("name", name), bytes(buf)))
        return live.SHELF_TEXT["saved"]

    def downloaded_files(self) -> list[tuple[str, bytes]]:
        """被控端：会话中下载下来的文件，按下完的先后：（文件名，内容）。"""
        if self.live is None:
            return pending("读下载下来的文件")
        with self.live.lock:
            return list(self.live.got)

    def push_unrequested(self, name: str, data: bytes) -> str:
        """控制端：不等被控端点下载，直接把一个文件按块往被控端发（主界面不会这么做，测组网服务挡不挡）；返回结果文字。"""
        if self.live is None:
            return pending("不经下载硬发文件")
        a = self._controlling()
        return self._send_chunks(a._rid if a else "", secrets.token_hex(8), name, data)

    def _send_chunks(self, rid: str, tid: str, name: str, data: bytes, total: int | None = None) -> str:
        """主界面按 1 MB 一块调 ipc.SendFileChunk，上一块回成功才发下一块；返回“已发送”或错误码的文字。"""
        lv = self.live
        total = len(data) if total is None else total
        off = 0
        while True:
            piece = data[off:off + FILE_CHUNK]
            last = off + len(piece) >= total
            r = lv.proxy.call(lv.ipc, live.IPC + "SendFileChunk", {
                "request_id": rid, "transfer_id": tid, "name": name, "size": total,
                "offset": off, "data": base64.b64encode(piece).decode(), "last": last})
            if r.get("code"):
                return live.code_text(r["code"])
            off += len(piece)
            if last:
                return live.SEND_TEXT["sent"]

    def set_adapters(self, names: list[str]):
        """这台电脑现在开着哪些网卡（R-030）。写进数据目录的 fake-adapters.txt，组网服务每轮检测时读它
        （真机读系统网卡列表）。"""
        if self.live is None:
            return pending("设本机网卡")
        (self.live.dir / "fake-adapters.txt").write_text("\n".join(names), encoding="utf-8")
        self.live.adapters_at = time.monotonic()

    def proxy_tun_notice(self) -> str:
        """设备页顶上“开着代理软件的虚拟网卡”提醒里的网卡名，没提醒时为空（R-030，账号状态的 proxy_tun）。
        等组网服务读过最近一次 set_adapters 再读：它每 PROXY_TUN_EVERY 秒检测一次，结果变了才推。"""
        if self.live is None:
            return pending("读虚拟网卡提醒")
        lv = self.live
        before = lv.account.get("proxy_tun", "")
        left = getattr(lv, "adapters_at", 0) + PROXY_TUN_EVERY + 1 - time.monotonic()
        if left > 0:
            lv.wait(lambda: lv.account.get("proxy_tun", "") != before, left)
        return lv.account.get("proxy_tun", "")

    def rename(self, target: "Computer", name: str) -> str:
        """在检查器里给 target 改名（R-027），返回界面文字：“已改名”或错误码对应的文字。"""
        if self.live is None or target.live is None:
            return pending("改电脑名")
        r = self.live.proxy.call(self.live.ipc, live.IPC + "RenameDevice", {"id": target.live.install_id, "name": name})
        if r.get("code"):
            return live.code_text(r["code"])
        self.live.settled_devices()  # 新名字经组网推到列表再返回
        return live.INSPECTOR_TEXT["renamed"]

    def enable_fallback(self, on: bool = True) -> str:
        """切换兜底远程桌面，返回开启前弹出的确认提示文字（关闭时为空）。"""
        if self.live is None:
            return pending("切换兜底远程桌面")
        lv = self.live
        s = lv.proxy.call(lv.ipc, live.IPC + "GetSettings")
        s["fallback_desktop"] = on
        r = lv.proxy.call(lv.ipc, live.IPC + "UpdateSettings", s)  # 返回前组网服务已按新设置落实了防火墙（/firewall）
        assert not r.get("code"), f"UpdateSettings 回了 {r}"
        if not on:
            return ""
        return live.INSPECTOR_TEXT["fallback_confirm_mac" if self.os == "mac" else "fallback_confirm_win"]

    def fallback_connect(self, target: "Computer") -> str:
        """点“用兜底远程桌面连接”，返回界面文字：“已连上” / “无权操作” / 不支持或未开启的原因（含下载链接时一并返回）。
        能连时主界面调起系统远程桌面、屏幕共享或内置查看器连对方组网地址；那些程序不是我们的，
        驱动按对方组网服务回报的防火墙规则判断这一连通不通（本机组网地址能到对方的 3389 / 5900），通了就是“已连上”。"""
        if self.live is None or target.live is None:
            return pending("兜底远程桌面连接")
        # 用户是在设备列表里点开对方再点按钮的：先等列表里有对方（握手是异步的，刚加进组网就点会碰上 UNAVAILABLE）。
        self.live.settled_devices()
        r = self.live.proxy.call(self.live.ipc, live.IPC + "FallbackPlan", {"id": target.live.install_id})
        kind = r.get("kind", "")
        if r.get("code"):
            return live.code_text(r["code"])
        if kind in ("off", "unsupported"):
            return live.code_text("FALLBACK_" + kind.upper())
        if kind == "need_windows_app":
            return live.INSPECTOR_TEXT["fallback_need_windows_app"].replace("{}", r.get("install_url", ""))
        assert kind in ("mac_screen_sharing", "builtin_vnc", "mstsc"), f"FallbackPlan 回了 {r}"
        port = 5900 if target.os == "mac" else 3389
        ok = r.get("address") == target.live.node.addr and self.fleet._net.reachable(target.live.node, port, self.live.node.addr)
        return "已连上" if ok else "连不上"

    # 分享（R-006）
    def share_to(self, person: str):
        """在 Tailscale 后台把本机分享给某人（D-S2-6：软件只打开分享页，分享本身在 Tailscale 里做）；对方接受前看不到。"""
        if self.live is None:
            return pending("把本机分享给某人")
        node = self.live.node
        self.fleet._net.update(lambda: node.offered.add(person))

    def revoke_share(self, person: str):
        """在 Tailscale 后台收回给某人的分享（D-S2-6：分享管理页只打开那一页）。对方的节点随即从本机组网状态里消失，
        本机也从对方的组网状态里消失；组网服务看到后隔 5 秒确认（design.md「收回分享」），用例自己推进时钟。"""
        if self.live is None:
            return pending("收回分享")
        node = self.live.node
        self.fleet._net.update(lambda: (node.offered.discard(person), node.shared_to.discard(person)))
        self.fleet._settle()

    def always_allowed(self) -> list[str]:
        """“总是允许”名单上的人（显示名）。读组网服务存的 trust.json：分享管理页只列看得到的被分享人，
        收回分享后那个人本来就不在页面上了，要验“记录一并清除”（R-006 第 5 条）、更新后还在（R-014）得看存下来的名单。"""
        if self.live is None:
            return pending("读“总是允许”名单")
        self.fleet._settle()
        f = self.live.dir / "trust.json"
        if not f.exists():
            return []
        return [p["display_name"] for p in json.loads(f.read_text(encoding="utf-8")).get("always_allow", [])]

    def shares(self) -> list[dict]:
        """分享管理页“已分享给”：每人 {"who": 显示名, "always": 总是允许开没开}（ipc.GetShares）。只有对方接受了的分享。"""
        if self.live is None:
            return pending("读分享管理页")
        self.fleet._settle()
        r = self.live.proxy.call(self.live.ipc, live.IPC + "GetShares")
        return [{"who": s["display_name"], "always": bool(s.get("always_allow"))} for s in r.get("shares", [])]

    def set_always_allow(self, person: str, on: bool) -> str:
        """分享管理页上某人的“总是允许”开关（ipc.SetAlwaysAllow），返回出错时的界面文字，成功为空。
        页面上没有这个人时按他的组网用户编号照样发（界面不会这样做，用来验组网服务自己也挡）。"""
        if self.live is None:
            return pending("改“总是允许”")
        lv = self.live
        r = lv.proxy.call(lv.ipc, live.IPC + "GetShares")
        pid = next((s["person_id"] for s in r.get("shares", []) if s["display_name"] == person), None)
        if pid is None:
            pid = next(n.user_id() for n in self.fleet._net.nodes.values() if n.owner == person)
        with lv.lock:
            asking = [x["request_id"] for x in lv.asks if x.get("who") == person]
        r = lv.proxy.call(lv.ipc, live.IPC + "SetAlwaysAllow", {"person_id": pid, "on": on})
        if on and asking and not r.get("code"):
            # 正弹着他的窗口时打开，等于点了允许：先等弹窗队列更新（另一条流推来），再等他的控制端开上流
            lv.wait(lambda: not any(x.get("request_id") in asking for x in lv.asks), 5)
        _wait_asks_told(lv)
        return live.code_text(r["code"]) if r.get("code") else ""

    def connection_history(self) -> list[dict]:
        """分享管理页“最近谁连过”，新的在前：{"who", "from", "seconds", "how"}，how 是界面上的字（errors.md「分享管理」）。"""
        if self.live is None:
            return pending("读连接记录")
        self.fleet._settle()
        r = self.live.proxy.call(self.live.ipc, live.IPC + "GetShares")
        return [{"who": h.get("who", ""), "from": h.get("from_device", ""), "seconds": h.get("seconds", 0),
                 "how": live.SHARE_TEXT["how_" + h.get("how", "")]} for h in r.get("history", [])]

    # —— R-036 公网直连 ——
    def _direct(self, body: dict) -> DirectCard:
        lv = self.live
        r = lv.proxy.call(lv.ipc, live.IPC + "SetDirect", body)
        code = (r.get("result") or {}).get("code", "")
        problem = live.code_text(code) if code else (live.code_text(r["problem"]) if r.get("problem") else "")
        card = DirectCard(code=r.get("connect_code", ""), pin=r.get("pin", ""), problem=problem)
        if card.code:
            self.fleet._direct[_code_port(card.code)] = self  # 用连接码连时，驱动按端口认出是哪台（扮演它的推流进程）
        return card

    def direct_on(self) -> DirectCard:
        """分享管理页打开「公网直连」（已经开着就是看一眼），返回那一节上的连接码、PIN 和问题。"""
        if self.live is None:
            return pending("打开公网直连")
        return self._direct({"on": True})

    def direct_off(self):
        """关掉「公网直连」。"""
        if self.live is None:
            return pending("关公网直连")
        self._direct({"on": False})

    def direct_new_pin(self) -> str:
        """点 PIN 旁边的「换一个」，返回新 PIN。"""
        if self.live is None:
            return pending("换公网直连 PIN")
        return self._direct({"new_pin": True}).pin

    def direct_people(self) -> list[str]:
        """“公网直连”一节里勾过总是允许的人（显示名）。"""
        if self.live is None:
            return pending("读公网直连的人")
        r = self.live.proxy.call(self.live.ipc, live.IPC + "GetShares")
        return [p["display_name"] for p in (r.get("direct") or {}).get("people", [])]

    def direct_forget(self, name: str):
        """在“公网直连”一节里点某人的「取消」（关掉他的总是允许：ipc.SetAlwaysAllow on=false）。"""
        if self.live is None:
            return pending("取消公网直连的人")
        lv = self.live
        r = lv.proxy.call(lv.ipc, live.IPC + "GetShares")
        pid = next(p["person_id"] for p in (r.get("direct") or {}).get("people", []) if p["display_name"] == name)
        r = lv.proxy.call(lv.ipc, live.IPC + "SetAlwaysAllow", {"person_id": pid, "on": False})
        assert not r.get("code"), f"SetAlwaysAllow 回了 {r}"

    def connect_direct(self, code: str, pin: str) -> Attempt:
        """设备页「用连接码连接」：填连接码和 PIN，点连接。"""
        if self.live is None:
            return pending("用连接码连接")
        return _connect(self, self.fleet._direct.get(_code_port(code)), direct=(code, pin))

    def allow_prompt_note(self, requester: str) -> str:
        """允许弹窗上请求者名字下面那一行（组网里的是登录名；公网直连的是“公网直连（证书 xxxxxxxx）”）。"""
        if self.live is None:
            return pending("读允许弹窗")
        with self.live.lock:
            return next(a.get("who_login", "") for a in self.live.asks if a.get("who") == requester)

    def try_enable_fallback(self) -> str:
        """在本机设置打开兜底远程桌面，返回出错时的界面文字（被控期间不行，U-7），成功为空。"""
        if self.live is None:
            return pending("打开兜底远程桌面")
        lv = self.live
        s = lv.proxy.call(lv.ipc, live.IPC + "GetSettings")
        s["fallback_desktop"] = True
        r = lv.proxy.call(lv.ipc, live.IPC + "UpdateSettings", s)
        return live.code_text(r["code"]) if r.get("code") else ""

    # 设置、更新、关于（R-014、R-015、R-019）
    def settings(self) -> dict:
        """本机设置页上用户改过、更新后要原样留着的东西：三个开关和已配对的 iPhone（ipc.GetSettings），不含版本号和权限检查结果。
        画质默认值是控制端主界面自己的设置（ui.json，在用户目录），不经组网服务，更新不碰它，这里不读。"""
        if self.live is None:
            return pending("读本机设置")
        r = self.live.proxy.call(self.live.ipc, live.IPC + "GetSettings")
        return {"allow_control": r.get("allow_control", False), "fallback_desktop": r.get("fallback_desktop", False),
                "no_sleep_on_power": r.get("no_sleep_on_power", False),
                "paired": sorted(p["name"] for p in r.get("paired", []))}

    def about(self) -> dict:
        """“关于”页：{"license", "source_url", "third_party": ["组件（许可证）", ...], "version", "commit"}（ipc.GetAbout）。"""
        if self.live is None:
            return pending("读关于页")
        r = self.live.proxy.call(self.live.ipc, live.IPC + "GetAbout")
        return {"license": r.get("license", ""), "source_url": r.get("source_url", ""), "version": r.get("version", ""),
                "commit": r.get("commit", ""), "third_party": [f"{c['name']}（{c.get('license', '')}）" for c in r.get("third_party", [])]}

    def update_available(self) -> str:
        """设置页上“可以更新”卡片写的版本号（ipc.CheckUpdate）；没有新版本时为空。"""
        if self.live is None:
            return pending("读设置页的更新卡片")
        r = self.live.proxy.call(self.live.ipc, live.IPC + "CheckUpdate")
        return r.get("version", "") if r.get("available") else ""

    def service_restarts(self) -> list[str]:
        """这台电脑的组网服务被要求重启了几次，每次带 reopen_ui（"true" / "false"）。"""
        if self.live is None:
            return pending("组网服务重启记录")
        return self.live.restarts_requested()

    def tray_restart(self) -> str:
        """被控端后台模式在托盘菜单点「重启」（ipc.RestartService，假构建不校验调用方）。返回结果码，空是成功。"""
        if self.live is None:
            return pending("托盘菜单重启")
        return self.live.proxy.call(self.live.ipc, live.IPC + "RestartService", {"reopen_ui": True}).get("code", "")

    def main_window_opened(self) -> int:
        """组网服务替屏幕前的人打开过几次主界面（R-028：更新装完重新打开）。"""
        if self.live is None:
            return pending("更新后重新打开主界面")
        return self.live.ui_opened()

    def update_to(self, version: str) -> str:
        """在设置页点“更新”（发布页上现在是 version）：成功时等安装程序换上新版本、组网服务重新起来，返回“已更新”；
        失败时返回错误码对应的界面文字（伪造的、被换过包的、不比本机新的都装不上）。"""
        if self.live is None:
            return pending("一键更新到新版本")
        code = self.live.apply_update()
        if code:
            return live.code_text(code)
        self.fleet._settle()
        return "已更新"

    def enter_pairing_pin(self, pin: str) -> str:
        """在本机设置“输入配对 PIN”里输入，返回界面文字：“配对成功” / “PIN 不正确”。
        和设置页一样：先读“在等你输入 PIN”的那次配对（Settings.pin_asks），带着它的编号提交。"""
        if self.live is None:
            return pending("输入配对 PIN")
        asks = self.live.proxy.call(self.live.ipc, live.IPC + "GetSettings").get("pin_asks") or []
        body = {"pin": pin, "pairing_id": asks[-1]["pairing_id"] if asks else ""}
        r = self.live.proxy.call(self.live.ipc, live.IPC + "SubmitPairingPin", body, timeout=20)
        return live.code_text(r["code"]) if r.get("code") else "配对成功"

    def paired_phones(self) -> list[str]:
        """本机设置「iPhone 配对」里列出的已配对 iPhone 名字。"""
        if self.live is None:
            return pending("读已配对 iPhone")
        return [p["name"] for p in self.live.proxy.call(self.live.ipc, live.IPC + "GetSettings").get("paired") or []]

    def unpair_phone(self, name: str):
        """在本机设置里点那部 iPhone 的“取消配对”并确认。"""
        if self.live is None:
            return pending("取消 iPhone 配对")
        paired = self.live.proxy.call(self.live.ipc, live.IPC + "GetSettings").get("paired") or []
        pid = next(p["id"] for p in paired if p["name"] == name)
        r = self.live.proxy.call(self.live.ipc, live.IPC + "Unpair", {"id": pid})
        assert not r.get("code"), f"取消配对失败：{r}"
        self.live.settled_devices()


@dataclass
class PhoneAttempt:
    """iPhone 上 Moonlight 点一台电脑的结果。"""
    connected: bool
    code: str = ""  # 没连上时推流进程收到的错误码（src/protocol/errors.md）


class Phone:
    """装了官方 Tailscale 和官方 Moonlight 的 iPhone（R-019）。
    假组网里 iPhone 只是一个节点；Moonlight 和被控端推流进程之间的 PIN 配对、开流由驱动扮演
    （推流进程一侧照 hostctl 契约调组网服务，真推流进程的挂钩在 Sunshine 补丁 host-pin-hook）。"""

    def __init__(self, fleet: "Fleet", name: str, owner: str, node=None):
        self.fleet, self.name, self.owner, self.node = fleet, name, owner, node
        # Moonlight 第一次运行生成的客户端证书，这里只要指纹
        self.cert_fp = hashlib.sha256(secrets.token_bytes(32)).hexdigest()

    def add_host(self, computer: Computer) -> str:
        """在 Moonlight 里添加电脑，返回 Moonlight 显示的 PIN。
        Moonlight 先显示 PIN 再发配对请求；那台电脑的推流进程收到后调 hostctl.PinRequested。"""
        if self.node is None or computer.live is None:
            return pending("iPhone 添加电脑")
        pin = f"{secrets.randbelow(10000):04d}"
        computer.live.pin_requested(secrets.token_hex(8), self.name, self.node.addr, pin, self.cert_fp)
        return pin

    def connect(self, computer: Computer) -> PhoneAttempt:
        """在 Moonlight 里点这台电脑：推流进程先做 TLS 校验、再开流（/launch），都问组网服务（hostctl.AuthorizeStream，没有放行码）。"""
        if self.node is None or computer.live is None:
            return pending("iPhone 连接电脑")
        code = computer.live.phone_launch(self.cert_fp, self.node.addr, self.name)
        return PhoneAttempt(connected=not code, code=code)


@dataclass
class Fleet:
    """一个测试场景：假的组网（每人一个账号）、可推进的时钟、若干电脑。"""
    computers: list[Computer] = field(default_factory=list)
    _net: object = field(default=None, repr=False)
    _proxy: object = field(default=None, repr=False)
    _advanced: list = field(default_factory=list, repr=False)  # （推进时刻，秒数）
    _direct: dict = field(default_factory=dict, repr=False)  # 公网直连入口端口 → 那台电脑（R-036）

    def computer(self, name: str, owner: str, os: str = "win", *, ready: bool = True,
                 edition: str = "pro", filevault: bool = False, protocol: str = "1.0",
                 displays: int = 1, extra_node: bool = False, ipv6: bool = True) -> Computer:
        """加一台电脑。owner 是组网账号；edition 只对 Windows 有意义（pro / home）；
        extra_node：这台电脑同时装了官方 Tailscale 客户端，在组网里多出一个节点（R-004 补充说明）。
        ipv6：这台电脑有没有公网 IPv6 地址（R-036 公网直连；假组网里用回环 ::1 扮演）。"""
        # 还没接的特性（家庭版、多显示器）照旧待实现，不悄悄当成默认值
        if DRY_RUN:
            return pending("在假组网里加一台电脑")
        self._ensure_net()
        c = Computer(self, name, owner, os, ready=ready, filevault=filevault)
        c.live = live.Live(self._net, self._proxy, name, owner, os, ready, protocol=protocol, filevault=filevault,
                           edition=edition, displays=displays, ipv6=ipv6)
        if extra_node:  # 官方客户端的节点：同名、同账号、在线，但上面没有一体远控，设备间协议端口没人听
            self._net.add(name, owner, os, online=True)
        self.computers.append(c)
        return c

    def _ensure_net(self):
        if self._net is None:
            live.build()
            self._net, self._proxy = live.FakeNet(), live.Proxy()

    def _now(self) -> datetime:
        """假组网时钟此刻（组网服务看到的时间，src/svc/net/net.go Epoch 起算）。"""
        return EPOCH + timedelta(seconds=self._net.now)

    def _elapsed(self, since_monotonic: float) -> float:
        """假时钟在这段时间里被推进了多少秒（“秒数”类动作 = 实际耗时 + 假时钟推进量）。"""
        return sum(sec for at, sec in self._advanced if at >= since_monotonic)

    def _settle(self):
        """等所有在线的电脑都应用了最新的组网状态和时钟（含到点的计时器）。"""
        self._net.wait_acked([n.token for n in self._net.nodes.values() if n.listen])

    def phone(self, name: str, owner: str) -> Phone:
        if DRY_RUN:
            return pending("在假组网里加一部 iPhone")
        self._ensure_net()
        node = self._net.add(name, owner, "ios", online=True)  # 官方 Tailscale 一开就在线；不跑一体远控
        self._settle()
        return Phone(self, name, owner, node)

    def other_device(self, name: str, owner: str):
        """同账号下没装本软件的设备（如 NAS）。"""
        if DRY_RUN:
            return pending("在假组网里加一台没装本软件的设备")
        self._ensure_net()
        self._net.add(name, owner, "linux", online=True)
        self._settle()

    def accept_share(self, computer: Computer, person: str):
        """被分享人在 Tailscale 里接受分享。"""
        if DRY_RUN or computer.live is None:
            return pending("接受设备分享")
        node = computer.live.node
        assert person in node.offered, f"{computer.name} 没分享给 {person}"
        self._net.update(lambda: (node.offered.discard(person), node.shared_to.add(person)))
        self._settle()

    def tailnet_name(self, computer: "Computer") -> str:
        """组网（Tailscale 后台）里这台电脑的机器名（R-027）。"""
        if computer.live is None:
            return pending("读组网机器名")
        return computer.live.node.name

    def advance(self, seconds: float):
        if DRY_RUN or self._net is None:
            return pending("推进时钟")
        self._advanced.append((time.monotonic(), seconds))
        self._net.advance(seconds)
        self._settle()
        self._await_reconnects()

    def idle(self, computer: Computer, hours: float, on_power: bool = True):
        """让电脑空闲（无人操作）若干小时；驱动要核对系统的防睡眠声明（Win powercfg /requests、Mac pmset -g assertions）。
        假组网里核对的是组网服务回报的声明（guard.System.KeepAwake）；真机上的声明见实测 T-R016-2。"""
        if DRY_RUN or computer.live is None:
            return pending("模拟电脑空闲")
        self._advanced.append((time.monotonic(), hours * 3600))
        self._net.idle(computer.live.node, hours * 3600, on_power)
        self._settle()

    def block_direct(self, computer: Computer, blocked: bool = True):
        """让这台电脑的直连打不通（模拟 UDP 41641 被挡），只能走中继。别人看到的连接方式要等它“重新检测”才变（fakenet.py）。"""
        if DRY_RUN or computer.live is None:
            return pending("模拟直连受阻")
        node = computer.live.node
        self._net.update(lambda: setattr(node, "direct_blocked", blocked))
        self._settle()

    def change_network(self, computer: Computer, outage_seconds: float = 5):
        """模拟换网络（Wi-Fi 切手机热点或 IP 变化）：断网 outage_seconds 秒后以新 IP 恢复。
        组网地址（100.x）不随底下的网络变，所以恢复后还是原来的组网地址（design.md「断网重连」）。"""
        if DRY_RUN or computer.live is None:
            return pending("模拟切换网络")
        self._drop(computer)
        self._net.restore_after(computer.live.node, outage_seconds)

    def go_offline(self, computer: Computer):
        """电脑断网且不再回来（合上盖子、拔网线）。"""
        if DRY_RUN or computer.live is None:
            return pending("让电脑离线")
        self._drop(computer)

    def _sessions(self):
        """所有电脑上还活着的会话的连接尝试（控制端看到的那一份）。"""
        return [a for c in self.computers if c.live for a in c.live.attempts if a.session and a.connected]

    def _drop(self, computer: Computer):
        """断网的那一刻：经过它的连接全断；它参与的会话，两头的推流都发现断流——被控端推流进程回报 StreamEnded（不是主动断开），
        控制端串流窗口回报画面断了（ipc.ReportStream）。等控制端组网服务说“正在重连”再返回。"""
        hit = [a for a in self._sessions() if computer.live in (a._mine, a._host)]
        self._net.cut(computer.live.node)
        for a in hit:
            a._stream_down = True
            a._host.stream_ended(a._mine.cert_fp, graceful=False)
            a._mine.proxy.call(a._mine.ipc, live.IPC + "ReportStream", {"request_id": a._rid, "playing": False})
        assert live.poll(lambda: all(a._state == "正在重连" for a in hit), 10), "断网后控制端没进“正在重连”"
        self._settle()

    def _await_reconnects(self):
        """推进时钟后：正在重连的会话，过了放弃时刻的等它“已断开”，两头都回到网上的等它“已连接”（中间经过
        组网服务重拨、接回、串流窗口重开流好几跳，都是异步的）。其余的不等：用例接着读到的就是“正在重连”。"""
        for a in [a for a in self._sessions() if a._state == "正在重连"]:
            # 两头都回到网上：接回（“已连接”），或者接回时才知道被控端已经结束了会话（“已断开：原因”）
            if self._net.now >= a._give_up_at or (not a._mine.node.down and not a._host.node.down):
                assert live.poll(lambda: a._state != "正在重连", 10), "过了重连期限或网络恢复后还在“正在重连”"

    def set_key_expiry(self, computer: Computer, days: int):
        """让这台电脑的组网登录在 days 天后过期（Tailscale 后台的节点密钥过期时间）。"""
        if DRY_RUN or computer.live is None:
            return pending("设置组网登录剩余有效期")
        node = computer.live.node
        self._net.update(lambda: setattr(node, "key_expiry", self._net.now + days * 86400))
        self._settle()

    def release(self, version: str, **kw):
        """在发布页发一个新版本（live.ReleasePage.publish 的参数：notes、forged），再推进到下一次每日检查更新：
        组网服务启动后 1 分钟查第一次、之后每 24 小时一次（timing.UpdateCheck*），推进 24 小时一定会查到。"""
        if DRY_RUN or self._net is None:
            return pending("发布一个新版本")
        live.ReleasePage.of(self._net).publish(version, **kw)
        self.advance(24 * 3600)

    def swap_release_packages(self, version: str):
        """发布页上这个版本的安装包被人换了（清单和签名没变）。"""
        if DRY_RUN or self._net is None:
            return pending("换掉发布页上的安装包")
        live.ReleasePage.of(self._net).swap_packages(version)

    def reachable_from(self, computer: Computer, service: str, where: str) -> bool:
        """从非组网地址能否连上这台电脑的某个服务。service：“推流”“设备间协议”“兜底远程桌面”；where：“局域网”“公网”。
        按这台电脑的组网服务回报的防火墙规则判断（真机端口扫描是 T-R005-4）。推流看 Sunshine 的 HTTP 端口 47989。"""
        if computer.live is None:
            return pending("从非组网地址探测服务端口")
        src = {"局域网": "192.168.1.23", "公网": "203.0.113.7"}[where]
        port = {"推流": 47989, "设备间协议": 47910, "兜底远程桌面": 5900 if computer.os == "mac" else 3389}[service]
        return self._net.reachable(computer.live.node, port, src)

    def installer_size_mb(self, os: str) -> float:
        """打好的安装包体积（R-001：Win、Mac 各不超过 200 MB）。"""
        return _installer(os).stat().st_size / 1e6


# ---- 安装包（R-001，K-12）：打包脚本的产物 dist/Meridian-Desk-<版本>-<平台>.*，没打过就算“待实现” ----

def _installer(os_name: str) -> Path:
    if DRY_RUN:
        return pending("读安装包")
    version = live.stamp.version()
    f = live.ROOT / "dist" / {"win": f"Meridian-Desk-{version}-win-x64.msi", "mac": f"Meridian-Desk-{version}-mac-arm64.pkg"}[os_name]
    if not f.exists():
        how = "python tools/build/package_win.py" if os_name == "win" else "在 macOS 上打（CI 的 macOS 任务，随 Mac 安装包做）"
        return pending(f"读安装包 {f.name}（先打包：{how}）")
    return f


def _msi_components(msi: Path) -> set[str]:
    import warnings
    with warnings.catch_warnings():
        warnings.simplefilter("ignore", DeprecationWarning)  # msilib 3.13 起移除；只有这里用，到时换成 wix 的 msi 解包
        import msilib

    db = msilib.OpenDatabase(str(msi), msilib.MSIDBOPEN_READONLY)

    def rows(sql: str) -> list[tuple]:
        v = db.OpenView(sql)
        v.Execute(None)
        out = []
        while (r := v.Fetch()) is not None:
            out.append(tuple(r.GetString(i) for i in range(1, r.GetFieldCount() + 1)))
        v.Close()
        return out

    files = {name.split("|")[-1].lower(): comp for comp, name in rows("SELECT Component_, FileName FROM File")}
    services = {comp: start for comp, start in rows("SELECT Component_, StartType FROM ServiceInstall")}
    run = [val for key, val in rows("SELECT `Key`, `Value` FROM `Registry`")  # Key 是 MSI SQL 的保留字
           if key.lower().replace(chr(92), "/") == "software/microsoft/windows/currentversion/run"]
    got = set()
    # SERVICE_AUTO_START；没有 wintun.dll 组网起不来（虚拟网卡驱动，原样分发），不算装上
    if services.get(files.get("meridiandesk-svc.exe")) == "2" and "wintun.dll" in files:
        got.add("组网服务")
    if "meridiandesk-host.exe" in files:
        got.add("推流")
    if "meridiandesk.exe" in files and any("meridiandesk.exe" in v and "--agent" in v for v in run):
        got.add("主界面")
    return got


# ---- 检查器里的文字（主界面 src/app/devices/devicesmodel.cpp 同一套规则，文字来自 errors.md「检查器说明」） ----

EPOCH = datetime(2026, 12, 8, tzinfo=timezone.utc)


def _ago(last_seen: str, now: datetime) -> str:
    """“3 天”“2 小时”“几分钟”：上次在线距今多久。"""
    secs = (now - datetime.fromisoformat(last_seen.replace("Z", "+00:00"))).total_seconds()
    if secs >= 86400:
        return f"{int(secs // 86400)} 天"
    if secs >= 3600:
        return f"{int(secs // 3600)} 小时"
    return "几分钟"


def _detail_lines(d: dict, now: datetime) -> list[str]:
    """检查器状态区的几行：状态、离线多久、FileVault 说明、本机要升级、中继的原因和处理步骤。"""
    t = live.INSPECTOR_TEXT
    label = d.get("label", "")
    lines = []
    if label:
        fill = d.get("min_app_version", "") if label == "version_too_old" else d.get("controlled_by", "")
        lines.append(live.LABEL_TEXT.get(label, label).replace("{}", fill))
    if label == "offline" and d.get("last_seen"):
        lines.append(t["last_seen"].replace("{}", _ago(d["last_seen"], now)))
        if d.get("os") == "mac" and d.get("filevault"):
            lines.append(t["filevault_offline"])
    if label == "version_too_old":
        lines.append(t["upgrade_self"] if d.get("upgrade_self") else t["upgrade_peer"])
    if label == "host_abnormal":
        lines.append(t["host_abnormal_help"])
    lines += _relay_lines(d)
    return lines


def _relay_lines(d: dict) -> list[str]:
    link = d.get("link") or {}
    if not d.get("online") or link.get("kind") != "relay":
        return []
    lines = [t for t in (link.get("reason", ""),) if t]
    return lines + [v for k, v in live.INSPECTOR_TEXT.items() if k.startswith("relay_step_")]


# ---- 干跑占位值 ----

def _placeholder(frame):
    """按被调用动作的返回类型给一个“空但能用”的值，让用例能往下执行。"""
    self = frame.f_locals.get("self")
    fn = getattr(type(self), frame.f_code.co_name, None) if self is not None else None
    ann = str(getattr(fn, "__annotations__", {}).get("return", "None"))
    simple = {"str": "", "float": 0.0, "bool": False, "set[str]": set(), "str | None": ""}
    if ann in simple:
        return simple[ann]
    if ann.startswith("list"):
        return []
    if ann == "dict":
        return collections.defaultdict(str)
    if ann == "Computer":
        return Computer(self, "干跑", "dry", "win")
    if ann == "Phone":
        return Phone(self, "干跑", "dry")
    if ann == "Attempt":
        return Attempt(connected=False, seconds_to_first_frame=0.0, session=Session())
    return None


# ---- 接真实组件的动作 ----

import live  # noqa: E402  放在最后：只有接上真实组件的动作才用到它


def _code_bytes(code: str) -> bytes | None:
    """解连接码（R-036，格式见 src/svc/direct/code.go）：MD1 加 34 字节的 base32；解不开为 None。"""
    s = code.upper().replace("-", "").replace(" ", "")
    if not s.startswith("MD1"):
        return None
    s = s[3:]
    try:
        b = base64.b32decode(s + "=" * (-len(s) % 8))
    except ValueError:
        return None
    return b if len(b) == 34 else None


def _code_port(code: str) -> int:
    b = _code_bytes(code)
    return int.from_bytes(b[16:18], "big") if b else 0


def forge_fingerprint(code: str) -> str:
    """同一个地址、端口，换掉证书指纹的连接码：扮演有人把码改成了指向冒充者（或抄错了一台电脑的指纹）。"""
    b = bytearray(_code_bytes(code))
    for i in range(18, 34):
        b[i] ^= 0x5A
    s = base64.b32encode(bytes(b)).decode().rstrip("=")
    return "MD1-" + "-".join(s[i:i + 5] for i in range(0, len(s), 5))


def _wait_asks_told(lv, timeout: float = 5):
    """等被控端 lv 上“等待对方允许”的控制端都知道了结果：还在弹窗队列里的不算。被允许的要等它开上流，
    因此被结束的（T-R006-7 回“正在被 X 控制”）要等那条消息到——它们走各自控制端的流，比被控端的弹窗队列晚到。"""
    def told() -> bool:
        with lv.lock:
            asked = {x.get("request_id") for x in lv.asks}
            return not [a for a in lv.attempts if a.message == "等待对方允许" and a._rid not in asked]
    deadline = time.monotonic() + timeout
    while not told() and time.monotonic() < deadline:
        time.sleep(0.05)


def _connect(me: Computer, target: Computer | None, direct: tuple[str, str] | None = None) -> Attempt:
    """控制端主界面点连接：ipc.Connect；拿到放行码后由“串流窗口”带放行码向被控端推流进程开流
    （被控端推流进程由驱动扮演，调被控端的 hostctl.AuthorizeStream，和推流补丁 host-authorize-hook 走同一个接口）。
    direct 是（连接码，PIN）：用连接码连（R-036），不看设备列表；target 是驱动按连接码认出的那台（码是乱写的时为 None）。"""
    a, mine = Attempt(connected=False), me.live
    lv = target.live if target else None
    a._mine, a._host = mine, lv
    if lv is not None:
        with lv.lock:
            lv.attempts.append(a)  # 被控端点“断开”时，驱动要等到控制端这边也看到会话结束
    if direct:
        body = {"direct_code": direct[0], "pin": direct[1], "stream_client_cert_sha256": mine.cert_fp}
    else:
        device = next((d["id"] for d in mine.settled_devices() if d["name"] == target.name and not d.get("is_self")), None)
        if device is None:
            a.message = "列表里没有这台电脑"
            return a
        a._device_id = device
        body = {"device_id": device, "stream_client_cert_sha256": mine.cert_fp}
    with mine.lock:
        mine.peer_offers = []  # 新的一次会话：面板“从对方拿文件”是空的（主界面换会话编号时清空，R-035）
    t0, decided = time.monotonic(), threading.Event()
    a._decided = decided

    def on_msg(m):
        if m.get("request_id"):
            a._rid = m["request_id"]
        if "waiting_seconds_left" in m:
            a.message = "等待对方允许"
            decided.set()
        elif m.get("grant"):
            # 不能在 testproxy 的读线程里同步等回复（回复也要这个线程读），换个线程开流
            threading.Thread(target=launch, args=(m["grant"]["grant_token"],), daemon=True).start()
        elif m.get("refused"):
            a.message = live.code_text(m["refused"]["code"], m["refused"].get("detail", ""))
            decided.set()
        elif m.get("ended"):
            why = live.STREAM_TEXT["ended_by_me"] if a._by_me else live.code_text(m["ended"].get("code") or "ENDED_BY_HOST")
            a.connected, a._state = False, "已断开：" + why
            decided.set()
        elif "reconnecting" in m:
            r = m["reconnecting"]
            a._state = "正在重连"
            a._give_up_at = me.fleet._net.now + r.get("seconds_left", 0)
            if r.get("peer_reachable") and a._stream_down:
                threading.Thread(target=relaunch, daemon=True).start()
        elif "resumed" in m:
            a._state = "已连接"
        elif m.get("clipboard"):  # 发起这次会话的主界面把对方复制的文字（或图片）写进本机剪贴板（D-13）
            with mine.lock:
                mine.clip = m["clipboard"].get("text", "")
                mine.clip_image = base64.b64decode(m["clipboard"].get("image", ""))
                mine.lock.notify_all()
        elif m.get("file_wanted"):  # 被控端点了下载（R-035）：主界面把面板里那个文件按块发过去（换个线程，读线程不能等回复）
            fw = m["file_wanted"]
            got = mine.shelf.get(fw["offer_id"])
            if got:
                threading.Thread(target=me._send_chunks, args=(fw["request_id"], fw["transfer_id"], got[0], got[1]),
                                 daemon=True).start()
        elif m.get("peer_offers") is not None:  # 被控端放上的文件清单（R-035 反方向），整份替换
            with mine.lock:
                mine.peer_offers = (m["peer_offers"] or {}).get("offers") or []
                mine.lock.notify_all()
        elif m.get("file_chunk"):  # 被控端拖来的文件（R-031）：主界面按块拼起来，最后一块到了算收下
            fc = m["file_chunk"]
            with mine.lock:
                part = mine.partial.setdefault(fc["transfer_id"], bytearray())
                part += base64.b64decode(fc.get("data", ""))
                if fc.get("last"):
                    mine.downloads.append((fc["name"], bytes(mine.partial.pop(fc["transfer_id"]))))
                mine.lock.notify_all()

    def open_stream(quality: dict, grant: str | None) -> bool:
        """串流窗口按画质开流；被控端推流进程问组网服务放不放行，放行就按回复里的显示器采集。"""
        # 推流补丁报的是对方的源地址：公网直连时是控制端的公网 IPv6（假组网里两台都在本机回环 ::1 上）
        body = {"client_cert_sha256": mine.cert_fp, "client_address": "::1" if direct else mine.node.addr, "is_launch": True}
        if grant:
            body["grant_token"] = grant
        r = lv.proxy.call(lv.hostctl, live.HOST + "AuthorizeStream", body)
        if r.get("allowed"):
            lv.stream_started(mine.cert_fp, me.name, quality, r.get("display_index", 0))
        else:
            a.message = live.code_text(r.get("code", ""))
        return bool(r.get("allowed"))

    def launch(grant):
        # 主界面串流的画质就是 moonlight 的默认值（本机设置没改过时）
        if open_stream(live.moonlight_defaults(), grant):
            a.connected, a.message, a._state = True, "", "已连接"
            a.seconds_to_first_frame = time.monotonic() - t0 + me.fleet._elapsed(t0)
            a.session = Session(a)
        decided.set()

    def relaunch():
        """串流窗口重开流（主界面 SessionModel 收到“对方又连得上”时做的事）：不带放行码，开成了就回报有画面。"""
        if open_stream(live.moonlight_defaults(), None):
            a._stream_down = False
            mine.proxy.call(mine.ipc, live.IPC + "ReportStream", {"request_id": a._rid, "playing": True})

    a._launch = open_stream
    a._relaunch = lambda: open_stream(live.moonlight_defaults(), None)
    mine.proxy.watch(mine.ipc, live.IPC + "Connect", body, on_msg)
    # 被控端的提示条回报被攒着（并发测试）时不会马上有结果：提示条一显示就把活的 Attempt 交给用例
    deadline = time.monotonic() + 15
    while not decided.wait(0.05) and time.monotonic() < deadline:
        if lv is None:
            continue
        with lv.lock:
            if lv.held_reports and lv.banner and lv.banner.get("from_device") == me.name:
                break
    # 控制端收到“等待对方允许”时，被控端的弹窗队列是另一条流推给驱动的，可能晚一点到：
    # 等它出现再返回，用例紧接着读 allow_prompts() 才不会偶尔读到空（满载跑全套时见过）
    if a.message == "等待对方允许" and lv is not None:
        with lv.lock:
            lv.lock.wait_for(lambda: any(x.get("who") == me.owner for x in lv.asks), timeout=5)
    return a
