"""验收测试运行器（devflow 第 2 步；docs/standards/testing.md）。

每条验收测试的结果分三种：通过；待实现（驱动层抛 driver.Pending，红在“还没实现”）；失败（其他任何错误或断言不成立，
也包括 skip、expectedFailure 和意外通过：验收用例不允许被跳过或标成预期失败）。
三种模式：
- 默认：有“失败”就退出码 1；“待实现”只报数量。tools/test.py 和 CI 用它，驱动层没接完之前也不会让 CI 变红。
- --expect-red：第 2 步自动卡口，要求每条都是“待实现”。只看“抛了 Pending”是不够的（第一个动作就抛，后面写错了也看不出），
  所以再做一遍干跑：打开 driver.DRY_RUN，让动作返回占位值，把每条用例从头跑到尾；
  干跑里只允许断言不成立（占位值本来就不对），出现其他异常（拼错动作名、对 None 调方法、类型错）就是测试代码自己的错。
- --strict：第 5 步起的完成标准，“待实现”也算失败。
任何模式都先做静态检查：test_*.py 里不许有 try/except（会把 Pending 吞掉变成假通过）。
"""
from __future__ import annotations

import argparse
import ast
import sys
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import driver  # noqa: E402
from driver import Pending  # noqa: E402


class Result(unittest.TestResult):
    """按“模块.类.方法”记每条用例的结果；有子测试时只要一个真失败就记失败。"""

    def __init__(self):
        super().__init__()
        self.outcome: dict[str, str] = {}
        self.detail: dict[str, str] = {}

    @staticmethod
    def _name(test) -> str:
        # 保留模块名，不同文件里同名的类和方法不会互相覆盖
        return test.id()

    def _set(self, test, outcome: str, detail: str = ""):
        name = self._name(test)
        if self.outcome.get(name) == "失败":
            return
        if outcome == "失败" or name not in self.outcome or self.outcome[name] == "通过":
            self.outcome[name] = outcome
            self.detail[name] = detail

    def addSuccess(self, test):
        if self._name(test) not in self.outcome:
            self._set(test, "通过")

    def _bad(self, test, err):
        if issubclass(err[0], Pending):
            self._set(test, "待实现", str(err[1]))
        else:
            self._set(test, "失败", f"{err[0].__name__}: {err[1]}")

    def addError(self, test, err):
        self._bad(test, err)

    def addFailure(self, test, err):
        self._bad(test, err)

    def addSubTest(self, test, subtest, err):
        if err is not None:
            self._bad(test, err)

    def addSkip(self, test, reason):
        self._set(test, "失败", f"验收用例不允许跳过：{reason}")

    def addExpectedFailure(self, test, err):
        self._set(test, "失败", "验收用例不允许标 expectedFailure")

    def addUnexpectedSuccess(self, test):
        self._set(test, "失败", "验收用例不允许标 expectedFailure")


class DryRunResult(Result):
    """干跑：值不对算正常（占位值本来就不对），其他异常是测试代码自己的错。

    “值不对”包括断言不成立，以及在占位的空列表、空字典里找不到东西（StopIteration、KeyError、IndexError）；
    拼错动作名（AttributeError）、参数个数不对（TypeError）、未定义的名字（NameError）都算测试代码错误。
    """

    VALUE_ERRORS = (AssertionError, StopIteration, KeyError, IndexError)

    def _bad(self, test, err):
        if issubclass(err[0], self.VALUE_ERRORS):
            self._set(test, "通过")
        else:
            self._set(test, "失败", f"测试代码错误 {err[0].__name__}: {err[1]}")


def forbidden_try(paths) -> list[str]:
    """列出 test_*.py 里所有 try 语句的位置。"""
    hits = []
    for p in paths:
        tree = ast.parse(p.read_text(encoding="utf-8"), filename=str(p))
        for node in ast.walk(tree):
            if isinstance(node, (ast.Try, getattr(ast, "TryStar", ast.Try))):
                hits.append(f"{p.name}:{node.lineno}")
    return hits


def _soften(method):
    """包一层：断言不成立时不中断，让断言后面的代码也执行到；断言方法自己的参数错误照样抛出。"""
    def soft(self, *args, **kwargs):
        try:
            return method(self, *args, **kwargs)
        except self.failureException:
            return None
    return soft


def dry_run():
    """打开 driver.DRY_RUN、让所有 assertXxx 不中断，把每条用例从头跑到尾。"""
    names = [n for n in dir(unittest.TestCase) if n.startswith("assert") and callable(getattr(unittest.TestCase, n))]
    saved = {n: unittest.TestCase.__dict__.get(n) for n in names}
    driver.DRY_RUN = True
    for n in names:
        setattr(unittest.TestCase, n, _soften(getattr(unittest.TestCase, n)))
    try:
        _, result, loader_errors = run_suite(DryRunResult)
    finally:
        driver.DRY_RUN = False
        for n, m in saved.items():
            if m is None:
                delattr(unittest.TestCase, n)
            else:
                setattr(unittest.TestCase, n, m)
    return result, loader_errors


def run_suite(result_cls):
    suite = unittest.defaultTestLoader.discover(str(HERE), pattern="test_*.py", top_level_dir=str(HERE))
    result = result_cls()
    suite.run(result)
    loader_errors = list(getattr(unittest.defaultTestLoader, "errors", []))
    unittest.defaultTestLoader.errors = []
    return suite.countTestCases(), result, loader_errors


def report(result, total_expected, loader_errors, show) -> dict[str, int]:
    counts = {"通过": 0, "待实现": 0, "失败": 0}
    for name, outcome in sorted(result.outcome.items()):
        counts[outcome] += 1
        if show(outcome):
            print(f"[{outcome}] {name}  {result.detail.get(name, '')}")
    for e in loader_errors:
        print(f"[失败] 加载出错：{e}")
        counts["失败"] += 1
    missing = total_expected - len(result.outcome)
    if missing > 0:
        print(f"[失败] 有 {missing} 条用例没有记录到结果")
        counts["失败"] += missing
    return counts


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    mode = ap.add_mutually_exclusive_group()
    mode.add_argument("--expect-red", action="store_true", help="第 2 步卡口：每条都红在“还没实现”，且干跑无测试代码错误")
    mode.add_argument("--strict", action="store_true", help="待实现也算失败")
    ap.add_argument("-v", "--verbose", action="store_true")
    args = ap.parse_args(argv)

    tries = forbidden_try(sorted(HERE.glob("test_*.py")))
    for t in tries:
        print(f"[失败] 验收用例里不许写 try/except：{t}")

    total, result, loader_errors = run_suite(Result)
    counts = report(result, total, loader_errors,
                    lambda o: args.verbose or o == "失败" or (args.expect_red and o == "通过"))
    n = len(result.outcome)
    print(f"验收测试 {n} 条：通过 {counts['通过']}，待实现 {counts['待实现']}，失败 {counts['失败']}")

    if n == 0:
        print("没有发现任何验收测试")
        return 1
    if tries:
        return 1
    if args.expect_red:
        ok = counts["待实现"] == n and counts["失败"] == 0
        print("全红且都红在“还没实现”" if ok else "不合格：第 2 步要求每条都红在“还没实现”")
        dry, dry_loader = dry_run()
        dry_counts = report(dry, total, dry_loader, lambda o: o == "失败")
        dry_ok = dry_counts["失败"] == 0
        print(f"干跑 {len(dry.outcome)} 条：" + ("测试代码从头到尾能执行" if dry_ok else f"测试代码错误 {dry_counts['失败']} 条"))
        return 0 if ok and dry_ok else 1
    if args.strict:
        return 0 if counts["通过"] == n else 1
    return 1 if counts["失败"] else 0


if __name__ == "__main__":
    sys.exit(main())
