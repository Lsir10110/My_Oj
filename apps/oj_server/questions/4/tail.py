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




def _check(nums, target, label, distinct):
    ret = Solution().twoSum(nums, target)
    if not isinstance(ret, (list, tuple)) or len(ret) < 2:
        raise _WaFail(label + "：返回值至少要有两个下标")
    i, j = ret[0], ret[1]
    if not isinstance(i, int) or not isinstance(j, int):
        raise _WaFail(label + "：下标必须是整数")
    if i < 0 or j < 0 or i >= len(nums) or j >= len(nums):
        raise _WaFail(label + "：下标越界")
    if nums[i] + nums[j] != target:
        raise _WaFail(label + "：两数之和不是 target")
    if distinct and i == j:
        raise _WaFail(label + "：不能使用同一个下标两次")


def _test1():
    _check([2, 7, 11, 15], 9, "用例1", False)


def _test2():
    _check([3, 2, 4], 6, "用例2", True)


TESTS = [("用例1", _test1), ("用例2", _test2)]


if __name__ == "__main__":
    sys.exit(_run(TESTS))
