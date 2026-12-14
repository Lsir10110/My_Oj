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
    ret = Solution().permute([1, 2, 3])
    _eq(len(ret), 6, "permute([1,2,3]) 的排列数量")


def _test2():
    ret = Solution().permute([0, 1])
    _eq(len(ret), 2, "permute([0,1]) 的排列数量")


TESTS = [("用例1", _test1), ("用例2", _test2)]


if __name__ == "__main__":
    sys.exit(_run(TESTS))
