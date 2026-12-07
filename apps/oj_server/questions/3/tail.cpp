#ifndef COMPILER_ONLINE
#include "header.cpp"
#endif

// 用例失败计数：只要有一个用例没过，main 就以退出码 1 结束（判题侧据此判 WA）
static int __oj_failed = 0;

void Test1() {
    vector<int> nums = {1, 2, 3, 4, 5};
    int ret = Solution().sumArray(nums);
    if (ret == 15) {
        cout << "通过用例1" << endl;
    } else {
        ++__oj_failed;
        cout << "未通过用例1：期望 15，实际 " << ret << endl;
    }
}

void Test2() {
    vector<int> nums = {-1, 0, 1};
    int ret = Solution().sumArray(nums);
    if (ret == 0) {
        cout << "通过用例2" << endl;
    } else {
        ++__oj_failed;
        cout << "未通过用例2：期望 0，实际 " << ret << endl;
    }
}

int main() {
    Test1();
    Test2();
    return __oj_failed == 0 ? 0 : 1;
}