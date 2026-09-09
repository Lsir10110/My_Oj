#ifndef COMPILER_ONLINE
#include "header.cpp"
#endif

void Test1() {
    vector<int> nums = {10,9,2,5,3,7,101,18};
    int ret = Solution().lengthOfLIS(nums);
    if (ret == 4) {
        cout << "通过用例1" << endl;
    } else {
        cout << "未通过用例1：期望 4，实际 " << ret << endl;
    }
}

void Test2() {
    vector<int> nums = {0,1,0,3,2,3};
    int ret = Solution().lengthOfLIS(nums);
    if (ret == 4) {
        cout << "通过用例2" << endl;
    } else {
        cout << "未通过用例2：期望 4，实际 " << ret << endl;
    }
}

void Test3() {
    vector<int> nums = {7,7,7,7,7,7,7};
    int ret = Solution().lengthOfLIS(nums);
    if (ret == 1) {
        cout << "通过用例3" << endl;
    } else {
        cout << "未通过用例3：期望 1，实际 " << ret << endl;
    }
}

int main() {
    Test1();
    Test2();
    Test3();
    return 0;
}