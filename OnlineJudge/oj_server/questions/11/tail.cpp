#ifndef COMPILER_ONLINE
#include "header.cpp"
#endif

// 用例失败计数：只要有一个用例没过，main 就以退出码 1 结束（判题侧据此判 WA）
static int __oj_failed = 0;

void Test1() {
    vector<int> nums = {1,2,3};
    vector<vector<int>> ret = Solution().permute(nums);
    // 全排列应该有 3! = 6 种
    if (ret.size() == 6) {
        cout << "通过用例1" << endl;
    } else {
        ++__oj_failed;
        cout << "未通过用例1：期望 6 种排列，实际 " << ret.size() << endl;
    }
}

void Test2() {
    vector<int> nums = {0,1};
    vector<vector<int>> ret = Solution().permute(nums);
    // 全排列应该有 2! = 2 种
    if (ret.size() == 2) {
        cout << "通过用例2" << endl;
    } else {
        ++__oj_failed;
        cout << "未通过用例2：期望 2 种排列，实际 " << ret.size() << endl;
    }
}

int main() {
    Test1();
    Test2();
    return __oj_failed == 0 ? 0 : 1;
}