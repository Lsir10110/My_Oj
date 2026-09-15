#ifndef COMPILER_ONLINE
#include "header.cpp"
#endif

void PrintVector(const vector<char>& s) {
    cout << "[";
    for (int i = 0; i < s.size(); i++) {
        cout << "\"" << s[i] << "\"";
        if (i < s.size() - 1) cout << ",";
    }
    cout << "]" << endl;
}

void Test1() {
    vector<char> s = {'h','e','l','l','o'};
    Solution().reverseString(s);
    vector<char> expected = {'o','l','l','e','h'};
    if (s == expected) {
        cout << "通过用例1" << endl;
    } else {
        cout << "未通过用例1，实际输出：";
        PrintVector(s);
    }
}

void Test2() {
    vector<char> s = {'H','a','n','n','a','h'};
    Solution().reverseString(s);
    vector<char> expected = {'h','a','n','n','a','H'};
    if (s == expected) {
        cout << "通过用例2" << endl;
    } else {
        cout << "未通过用例2，实际输出：";
        PrintVector(s);
    }
}

int main() {
    Test1();
    Test2();
    return 0;
}