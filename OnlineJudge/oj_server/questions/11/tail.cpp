#ifndef COMPILER_ONLINE
#include "header.cpp"
#endif

void Test1() {
    vector<int> nums = {1,2,3};
    vector<vector<int>> ret = Solution().permute(nums);
    // 全排列应该有 3! = 6 种
    if (ret.size() == 6) {
        cout << "通过用例1" << endl;
    } else {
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
        cout << "未通过用例2：期望 2 种排列，实际 " << ret.size() << endl;
    }
}

int main() {
    Test1();
    Test2();
    return 0;
}