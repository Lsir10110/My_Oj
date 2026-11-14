#ifndef COMPILER_ONLINE
#include "header.cpp"
#endif

// 辅助函数：打印链表
void PrintList(ListNode* head) {
    cout << "[";
    while (head) {
        cout << head->val;
        if (head->next) cout << ",";
        head = head->next;
    }
    cout << "]" << endl;
}

// 辅助函数：释放链表内存
void FreeList(ListNode* head) {
    while (head) {
        ListNode* temp = head;
        head = head->next;
        delete temp;
    }
}

// 用例失败计数：只要有一个用例没过，main 就以退出码 1 结束（判题侧据此判 WA）
static int __oj_failed = 0;

void Test1() {
    // 构造 l1: 1->2->4
    ListNode* l1 = new ListNode(1, new ListNode(2, new ListNode(4)));
    // 构造 l2: 1->3->4
    ListNode* l2 = new ListNode(1, new ListNode(3, new ListNode(4)));
    
    ListNode* ret = Solution().mergeTwoLists(l1, l2);
    
    // 简单校验前几个节点的值
    if (ret && ret->val == 1 && ret->next->val == 1 && ret->next->next->val == 2) {
        cout << "通过用例1" << endl;
    } else {
        ++__oj_failed;
        cout << "未通过用例1，实际输出：";
        PrintList(ret);
    }
    FreeList(ret); // 释放合并后的链表，l1和l2的节点已被复用，无需再次释放
}

void Test2() {
    ListNode* l1 = nullptr;
    ListNode* l2 = new ListNode(0);
    
    ListNode* ret = Solution().mergeTwoLists(l1, l2);
    
    if (ret && ret->val == 0 && ret->next == nullptr) {
        cout << "通过用例2" << endl;
    } else {
        ++__oj_failed;
        cout << "未通过用例2" << endl;
    }
    FreeList(ret);
}

int main() {
    Test1();
    Test2();
    return __oj_failed == 0 ? 0 : 1;
}