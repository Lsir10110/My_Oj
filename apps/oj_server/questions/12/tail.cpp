#ifndef COMPILER_ONLINE
#include "header.cpp"
#endif

// 用例失败计数：只要有一个用例没过，main 就以退出码 1 结束（判题侧据此判 WA）
static int __oj_failed = 0;

void Test1() {
    LRUCache* cache = new LRUCache(2);
    
    cache->put(1, 1); // 缓存是 {1=1}
    cache->put(2, 2); // 缓存是 {1=1, 2=2}
    
    int ret1 = cache->get(1); // 返回 1
    if (ret1 != 1) {
        ++__oj_failed;
        cout << "未通过用例1-1：期望 1，实际 " << ret1 << endl;
        delete cache;
        return;
    }
    
    cache->put(3, 3); // 该操作会使得关键字 2 作废，缓存是 {1=1, 3=3}
    
    int ret2 = cache->get(2); // 返回 -1 (未找到)
    if (ret2 != -1) {
        ++__oj_failed;
        cout << "未通过用例1-2：期望 -1，实际 " << ret2 << endl;
        delete cache;
        return;
    }
    
    cache->put(4, 4); // 该操作会使得关键字 1 作废，缓存是 {4=4, 3=3}
    
    int ret3 = cache->get(1); // 返回 -1 (未找到)
    int ret4 = cache->get(3); // 返回 3
    int ret5 = cache->get(4); // 返回 4
    
    if (ret3 == -1 && ret4 == 3 && ret5 == 4) {
        cout << "通过用例1" << endl;
    } else {
        ++__oj_failed;
        cout << "未通过用例1：get(1)=" << ret3 << ", get(3)=" << ret4 << ", get(4)=" << ret5 << endl;
    }
    
    delete cache;
}

int main() {
    Test1();
    return __oj_failed == 0 ? 0 : 1;
}