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
    cache = LRUCache(2)
    cache.put(1, 1)
    cache.put(2, 2)
    _eq(cache.get(1), 1, "get(1)")
    cache.put(3, 3)
    _eq(cache.get(2), -1, "get(2)")
    cache.put(4, 4)
    _eq(cache.get(1), -1, "get(1)")
    _eq(cache.get(3), 3, "get(3)")
    _eq(cache.get(4), 4, "get(4)")


TESTS = [("用例1", _test1)]


if __name__ == "__main__":
    sys.exit(_run(TESTS))
