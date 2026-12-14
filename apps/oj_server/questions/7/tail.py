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
    l1 = ListNode(1, ListNode(2, ListNode(4)))
    l2 = ListNode(1, ListNode(3, ListNode(4)))
    ret = Solution().mergeTwoLists(l1, l2)
    if (ret is None or ret.val != 1 or ret.next is None or
            ret.next.val != 1 or ret.next.next is None or ret.next.next.val != 2):
        raise _WaFail("合并后前三个节点应为 [1,1,2]")


def _test2():
    ret = Solution().mergeTwoLists(None, ListNode(0))
    if ret is None or ret.val != 0 or ret.next is not None:
        raise _WaFail("空链表与 [0] 合并后应为 [0]")


TESTS = [("用例1", _test1), ("用例2", _test2)]


if __name__ == "__main__":
    sys.exit(_run(TESTS))
