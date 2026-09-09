#ifndef COMPILER_ONLINE
#include "header.cpp"
#endif

void Test1() {
    vector<int> nums = {1, 2, 3, 4, 5};
    int ret = Solution().sumArray(nums);
    if (ret == 15) {
        cout << "通过用例1" << endl;
    } else {
        cout << "未通过用例1：期望 15，实际 " << ret << endl;
    }
}

void Test2() {
    vector<int> nums = {-1, 0, 1};
    int ret = Solution().sumArray(nums);
    if (ret == 0) {
        cout << "通过用例2" << endl;
    } else {
        cout << "未通过用例2：期望 0，实际 " << ret << endl;
    }
}

int main() {
    Test1();
    Test2();
    return 0;
}