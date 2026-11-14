#ifndef COMPILER_ONLINE
#include "header.cpp"
#endif

void PrintVector(const vector<int>& v) {
    cout << "[";
    for (int i = 0; i < v.size(); i++) {
        cout << v[i];
        if (i < v.size() - 1) cout << ",";
    }
    cout << "]" << endl;
}

// 用例失败计数：只要有一个用例没过，main 就以退出码 1 结束（判题侧据此判 WA）
static int __oj_failed = 0;

void Test1() {
    vector<int> nums = {2, 7, 11, 15};
    int target = 9;
    vector<int> ret = Solution().twoSum(nums, target);
    // 简单校验和是否正确（实际OJ可能需要严格校验下标）
    if (nums[ret[0]] + nums[ret[1]] == target) {
        cout << "通过用例1" << endl;
    } else {
        ++__oj_failed;
        cout << "未通过用例1" << endl;
    }
}

void Test2() {
    vector<int> nums = {3, 2, 4};
    int target = 6;
    vector<int> ret = Solution().twoSum(nums, target);
    if (nums[ret[0]] + nums[ret[1]] == target && ret[0] != ret[1]) {
        cout << "通过用例2" << endl;
    } else {
        ++__oj_failed;
        cout << "未通过用例2" << endl;
    }
}

int main() {
    Test1();
    Test2();
    return __oj_failed == 0 ? 0 : 1;
}