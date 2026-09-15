#ifndef COMPILER_ONLINE
#include "header.cpp"
#endif

void Test1() {
    vector<int> nums = {4,5,6,7,0,1,2};
    int target = 0;
    int ret = Solution().search(nums, target);
    if (ret == 4) {
        cout << "通过用例1" << endl;
    } else {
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
        cout << "未通过用例3：期望 -1，实际 " << ret << endl;
    }
}

int main() {
    Test1();
    Test2();
    Test3();
    return 0;
}