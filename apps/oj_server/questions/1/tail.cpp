#ifndef COMPILER_ONLINE
#include "header.cpp"
#endif

// 用例失败计数：只要有一个用例没过，main 就以退出码 1 结束（判题侧据此判 WA）
static int __oj_failed = 0;

void Test1()
{
    // 通过定义临时对象，来完成方法的调用
    bool ret = Solution().isPalindrome(121);
    if (ret)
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
    // 通过定义临时对象，来完成方法的调用
    bool ret = Solution().isPalindrome(-10);
    if (!ret)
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