#ifndef COMPILER_ONLINE
#include "header.cpp"
#endif

void Test1() {
    // 构造 [3,9,20,null,null,15,7]
    TreeNode* root = new TreeNode(3);
    root->left = new TreeNode(9);
    root->right = new TreeNode(20);
    root->right->left = new TreeNode(15);
    root->right->right = new TreeNode(7);
    
    int ret = Solution().maxDepth(root);
    if (ret == 3) {
        cout << "通过用例1" << endl;
    } else {
        cout << "未通过用例1：期望 3，实际 " << ret << endl;
    }
    
    // 释放内存
    delete root->right->left;
    delete root->right->right;
    delete root->right;
    delete root->left;
    delete root;
}

void Test2() {
    // 构造 [1,null,2]
    TreeNode* root = new TreeNode(1);
    root->right = new TreeNode(2);
    
    int ret = Solution().maxDepth(root);
    if (ret == 2) {
        cout << "通过用例2" << endl;
    } else {
        cout << "未通过用例2：期望 2，实际 " << ret << endl;
    }
    
    delete root->right;
    delete root;
}

int main() {
    Test1();
    Test2();
    return 0;
}