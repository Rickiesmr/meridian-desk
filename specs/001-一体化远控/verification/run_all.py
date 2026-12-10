"""一条命令重跑第 4 步的全部检查（specs/001-一体化远控/design.md「状态机验证」）。

做三件事，全部符合预期才退出 0：
  1. 按当前设计（修复 F1、F2、F4、F5 全开），九种故障（含消息重复送达、锁屏、注销到登录界面、主人改总是允许）各跑一遍穷举：规则全部守住、每个状态都能回到空闲；
  2. 每个修复单独关掉（F3“收起过期提示条”检查过不需要，没有采用，见 design.md），确认模型能抓到它防的那个问题（证明修复不是摆设、检查不是空转）；
  3. 故意改坏一处（允许后不等提示条就放行），确认检查报错。
用法：python specs/001-一体化远控/verification/run_all.py
"""
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).parent
MODEL = str(HERE / "admission_model.py")
KINDS = ("drop", "agent_die", "revoke", "off", "crash", "dup", "lock", "logout", "toggle")
ALL = "F1,F2,F4,F5"

# (说明, 参数, 期望退出码, 期望输出里出现的字)
JOBS = [(f"当前设计 · 故障={k}", [f"--fault={k}", f"--fix={ALL}"], 0, "规则全部守住") for k in KINDS]
JOBS += [
    ("关掉 F1：前一个画面还没踢掉就放下一个人", ["--fault=revoke", "--fix=F2,F4,F5"], 1, "违反规则"),
    ("关掉 F2：组网服务崩溃后留下没人管的画面", ["--fault=crash", "--fix=F1,F4,F5"], 1, "违反规则"),
    ("关掉 F4：旧回报被当成新提示条已显示", ["--fault=agent_die", "--fix=F1,F2,F5"], 1, "违反规则"),
    ("关掉 F5：从登录界面登录后提示条没补出、画面照推", ["--fault=logout", "--fix=F1,F2,F4"], 1, "违反规则"),
    ("故意改坏：允许后不等提示条就放行", ["--mutate", "--fault=none"], 1, "违反规则"),
]


def run(job):
    name, args, code, word = job
    r = subprocess.run([sys.executable, MODEL, *args], capture_output=True, text=True, encoding="utf-8",
                       env={**__import__("os").environ, "PYTHONIOENCODING": "utf-8"})
    ok = r.returncode == code and word in r.stdout
    return name, ok, r.stdout


def main():
    with ThreadPoolExecutor(max_workers=len(JOBS)) as ex:
        results = list(ex.map(run, JOBS))
    for name, ok, out in results:
        print(("符合预期 " if ok else "不符合预期 ") + name)
        lines = [l for l in out.splitlines() if "已查" not in l]
        print("    " + "\n    ".join(lines[1:]))
    bad = [n for n, ok, _ in results if not ok]
    print("全部符合预期" if not bad else f"{len(bad)} 项不符合预期")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
