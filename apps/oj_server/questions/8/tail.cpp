#ifndef COMPILER_ONLINE
#include "header.cpp"
#endif

// 用例失败计数：只要有一个用例没过，main 就以退出码 1 结束（判题侧据此判 WA）
static int __oj_failed = 0;

void Test1() {
    vector<int> nums = {4,5,6,7,0,1,2};
    int target = 0;
    int ret = Solution().search(nums, target);
    if (ret == 4) {
        cout << "通过用例1" << endl;
    } else {
        ++__oj_failed;
        cout << "未通过用例1：期望 4，实际 " << ret << endl;
    }
}

void Test2() {
    vector<int> nums = {4,5,6,7,0,1,2};
    int target = 3;
    int ret = Solution().search(nums, target);
    if (ret == -1) {
        cout << "通过用例2" << endl;
    } else {
        ++__oj_failed;
        cout << "未通过用例2：期望 -1，实际 " << ret << endl;
    }
}

void Test3() {
    vector<int> nums = {1};
    int target = 0;
    int ret = Solution().search(nums, target);
    if (ret == -1) {
        cout << "通过用例3" << endl;
    } else {
        ++__oj_failed;
        cout << "未通过用例3：期望 -1，实际 " << ret << endl;
    }
}

int main() {
    Test1();
    Test2();
    Test3();
    return __oj_failed == 0 ? 0 : 1;
}