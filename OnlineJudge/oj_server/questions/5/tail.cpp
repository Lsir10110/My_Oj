#ifndef COMPILER_ONLINE
#include "header.cpp"
#endif

// 用例失败计数：只要有一个用例没过，main 就以退出码 1 结束（判题侧据此判 WA）
static int __oj_failed = 0;

void Test1() {
    int ret = Solution().fib(2);
    if (ret == 1) {
        cout << "通过用例1" << endl;
    } else {
        ++__oj_failed;
        cout << "未通过用例1：期望 1，实际 " << ret << endl;
    }
}

void Test2() {
    int ret = Solution().fib(3);
    if (ret == 2) {
        cout << "通过用例2" << endl;
    } else {
        ++__oj_failed;
        cout << "未通过用例2：期望 2，实际 " << ret << endl;
    }
}

void Test3() {
    int ret = Solution().fib(10);
    if (ret == 55) {
        cout << "通过用例3" << endl;
    } else {
        ++__oj_failed;
        cout << "未通过用例3：期望 55，实际 " << ret << endl;
    }
}

int main() {
    Test1();
    Test2();
    Test3();
    return __oj_failed == 0 ? 0 : 1;
}