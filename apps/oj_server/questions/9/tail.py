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
    root = TreeNode(3, TreeNode(9), TreeNode(20, TreeNode(15), TreeNode(7)))
    _eq(Solution().maxDepth(root), 3, "maxDepth([3,9,20,null,null,15,7])")


def _test2():
    root = TreeNode(1, None, TreeNode(2))
    _eq(Solution().maxDepth(root), 2, "maxDepth([1,null,2])")


TESTS = [("用例1", _test1), ("用例2", _test2)]


if __name__ == "__main__":
    sys.exit(_run(TESTS))
