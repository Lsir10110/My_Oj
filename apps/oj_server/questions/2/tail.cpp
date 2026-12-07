#ifndef COMPILER_ONLINE
#include "header.cpp"
#endif

// 用例失败计数：只要有一个用例没过，main 就以退出码 1 结束（判题侧据此判 WA）
static int __oj_failed = 0;

void Test1()
{
    vector<int> v = {1, 2, 3, 4, 5, 6};
    int max = Solution().Max(v);
    if (max == 6)
    {
        std::cout << "通过测试用例1..." << std::endl;
    }
    else
    {
        ++__oj_failed;
        std::cout << "未通过测试用例1..." << std::endl;
    }
}

void Test2()
{
    vector<int> v = {-1, -2, -3, -4, -5, -6};
    int max = Solution().Max(v);
    if (max == -1)
    {
        std::cout << "通过测试用例2..." << std::endl;
    }
    else
    {
        ++__oj_failed;
        std::cout << "未通过测试用例2..." << std::endl;
    }
}

int main()
{
    Test1();
    Test2();

    return __oj_failed == 0 ? 0 : 1;
}