import sys
import traceback


class _WaFail(Exception):
    pass


def _eq(actual, expected, label):
    if actual != expected:
        raise _WaFail("%s：期望 %r，实际 %r" % (label, expected, actual))


def _run(tests):
    failed = 0
    for name, fn in tests:
        try:
            fn()
            print("通过" + name + "...")
        except _WaFail as exc:
            failed += 1
            print("未通过" + name + "：" + str(exc))
        except MemoryError:
            raise
        except SystemExit as exc:
            print("测试代码调用了 exit()：%r" % exc, file=sys.stderr)
            return 2
        except Exception:
            traceback.print_exc()
            return 2
    return 1 if failed else 0




def _test1():
    _eq(Solution().Max([1, 2, 3, 4, 5, 6]), 6, "Max([1,2,3,4,5,6])")


def _test2():
    _eq(Solution().Max([-1, -2, -3, -4, -5, -6]), -1, "Max([-1,-2,-3,-4,-5,-6])")


TESTS = [("测试用例1", _test1), ("测试用例2", _test2)]


if __name__ == "__main__":
    sys.exit(_run(TESTS))
