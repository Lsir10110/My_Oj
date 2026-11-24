PROBLEMS = [
    dict(
        title="删除相邻重复字符",
        star="简单",
        tags=["栈", "字符串"],
        time_limit=1,
        mem_limit=30000,
        desc=r"""给定一个只含小写字母的字符串 s。只要 s 中存在两个相邻且相同的字符，就把它们删除；删除后左右两侧可能再次相邻，继续删除，直到无法删除为止。求最后剩下的字符串。

## 输入格式

一行一个字符串 s，只含小写字母，1 <= |s| <= 1000。

## 输出格式

输出最后剩下的字符串，占一行。如果字符串被删空，输出一个空行。

## 示例

```input
abbaca
```

```output
ca
```

## 提示

- 本题是 ACM 模式：提交完整程序（含 main），从标准输入读、向标准输出写。
- 删除是反复进行的，例如 aab 删除 aa 后剩下 b。""",
        sample_in="abbaca\n",
        sample_out="ca\n",
        ref=r"""#include <bits/stdc++.h>
using namespace std;
int main() {
    ios::sync_with_stdio(false);
    cin.tie(0);
    string s;
    if (!(cin >> s)) return 0;
    string st;
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (!st.empty() && st.back() == c) st.pop_back();
        else st.push_back(c);
    }
    cout << st << "\n";
    return 0;
}""",
        cases=[
            "abbaca\n",
            "a\n",
            "aaaa\n",
            "aabccba\n",
            ("abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij"
             "abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij"
             "abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij"
             "abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij"
             "abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij"
             "abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij"
             "abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij"
             "abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij"
             "abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij"
             "abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij"
             "\n"),
        ],
    ),
    dict(
        title="统计字符出现次数",
        star="简单",
        tags=["哈希表", "字符串"],
        time_limit=1,
        mem_limit=30000,
        desc=r"""给定一个只含小写字母的字符串 s，统计每个出现过的字符出现了多少次。

## 输入格式

一行一个字符串 s，只含小写字母，1 <= |s| <= 1000。

## 输出格式

按字符从小到大的顺序，每行输出一个出现过的字符和它的出现次数，中间用一个空格隔开。

## 示例

```input
aabbbc
```

```output
a 2
b 3
c 1
```

## 提示

- 本题是 ACM 模式：提交完整程序（含 main），从标准输入读、向标准输出写。
- 没有出现过的字母不要输出。""",
        sample_in="aabbbc\n",
        sample_out="a 2\nb 3\nc 1\n",
        ref=r"""#include <bits/stdc++.h>
using namespace std;
int main() {
    ios::sync_with_stdio(false);
    cin.tie(0);
    string s;
    if (!(cin >> s)) return 0;
    int cnt[26] = {0};
    for (size_t i = 0; i < s.size(); ++i) cnt[s[i] - 'a']++;
    for (int i = 0; i < 26; ++i) {
        if (cnt[i] > 0) cout << char('a' + i) << " " << cnt[i] << "\n";
    }
    return 0;
}""",
        cases=[
            "aabbbc\n",
            "a\n",
            "zzzz\n",
            "abcdefghijklmnopqrstuvwxyz\n",
            ("abcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcde"
             "abcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcde"
             "abcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcde"
             "abcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcde"
             "abcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcde"
             "abcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcde"
             "abcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcde"
             "abcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcde"
             "abcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcde"
             "abcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcde"
             "\n"),
        ],
    ),
    dict(
        title="二进制中 1 的个数",
        star="简单",
        tags=["位运算"],
        time_limit=1,
        mem_limit=30000,
        desc=r"""给定一个非负整数 n，求它的二进制表示中数字 1 的个数。

## 输入格式

一行一个整数 n，0 <= n <= 10^18。

## 输出格式

输出一个整数，表示 n 的二进制表示中 1 的个数。

## 示例

```input
13
```

```output
3
```

## 提示

- 本题是 ACM 模式：提交完整程序（含 main），从标准输入读、向标准输出写。
- 13 的二进制是 1101，其中共有 3 个 1。""",
        sample_in="13\n",
        sample_out="3\n",
        ref=r"""#include <bits/stdc++.h>
using namespace std;
int main() {
    ios::sync_with_stdio(false);
    cin.tie(0);
    unsigned long long n;
    cin >> n;
    int cnt = 0;
    while (n > 0) {
        cnt += (int)(n & 1ULL);
        n >>= 1;
    }
    cout << cnt << "\n";
    return 0;
}""",
        cases=[
            "13\n",
            "0\n",
            "1\n",
            "1000000000000000000\n",
            "1152921504606846975\n",
        ],
    ),
    dict(
        title="判断 2 的幂",
        star="简单",
        tags=["位运算", "数学"],
        time_limit=1,
        mem_limit=30000,
        desc=r"""给定一个正整数 n，判断它是不是 2 的整数次幂，也就是是否存在非负整数 k 使得 n = 2^k。

## 输入格式

一行一个正整数 n，1 <= n <= 10^18。

## 输出格式

如果 n 是 2 的整数次幂，输出 YES，否则输出 NO。

## 示例

```input
16
```

```output
YES
```

## 提示

- 本题是 ACM 模式：提交完整程序（含 main），从标准输入读、向标准输出写。
- 1 = 2^0，所以 n = 1 时答案也是 YES。""",
        sample_in="16\n",
        sample_out="YES\n",
        ref=r"""#include <bits/stdc++.h>
using namespace std;
int main() {
    ios::sync_with_stdio(false);
    cin.tie(0);
    unsigned long long n;
    cin >> n;
    if (n > 0 && (n & (n - 1ULL)) == 0ULL) cout << "YES\n";
    else cout << "NO\n";
    return 0;
}""",
        cases=[
            "16\n",
            "1\n",
            "3\n",
            "1000000000000000000\n",
            "576460752303423488\n",
        ],
    ),
    dict(
        title="矩阵转置",
        star="简单",
        tags=["矩阵"],
        time_limit=1,
        mem_limit=30000,
        desc=r"""给定一个 n 行 m 列的整数矩阵，输出它的转置矩阵。转置矩阵有 m 行 n 列，其中第 j 行第 i 列的元素等于原矩阵第 i 行第 j 列的元素。

## 输入格式

第一行两个整数 n 和 m，1 <= n, m <= 20。
接下来 n 行，每行 m 个整数，表示矩阵元素，|元素| <= 1000。

## 输出格式

输出 m 行，每行 n 个整数，表示转置矩阵。同一行的整数之间用一个空格隔开。

## 示例

```input
2 3
1 2 3
4 5 6
```

```output
1 4
2 5
3 6
```

## 提示

- 本题是 ACM 模式：提交完整程序（含 main），从标准输入读、向标准输出写。""",
        sample_in="2 3\n1 2 3\n4 5 6\n",
        sample_out="1 4\n2 5\n3 6\n",
        ref=r"""#include <bits/stdc++.h>
using namespace std;
int main() {
    ios::sync_with_stdio(false);
    cin.tie(0);
    int n, m;
    cin >> n >> m;
    vector<vector<long long> > a(n, vector<long long>(m));
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < m; ++j) cin >> a[i][j];
    for (int j = 0; j < m; ++j) {
        for (int i = 0; i < n; ++i) {
            if (i) cout << " ";
            cout << a[i][j];
        }
        cout << "\n";
    }
    return 0;
}""",
        cases=[
            "2 3\n1 2 3\n4 5 6\n",
            "1 1\n-5\n",
            "3 1\n1\n2\n3\n",
            "1 4\n4 3 2 1\n",
            ("20 20\n"
             "0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19\n"
             "20 21 22 23 24 25 26 27 28 29 30 31 32 33 34 35 36 37 38 39\n"
             "40 41 42 43 44 45 46 47 48 49 50 51 52 53 54 55 56 57 58 59\n"
             "60 61 62 63 64 65 66 67 68 69 70 71 72 73 74 75 76 77 78 79\n"
             "80 81 82 83 84 85 86 87 88 89 90 91 92 93 94 95 96 97 98 99\n"
             "100 101 102 103 104 105 106 107 108 109 110 111 112 113 114 115 116 117 118 119\n"
             "120 121 122 123 124 125 126 127 128 129 130 131 132 133 134 135 136 137 138 139\n"
             "140 141 142 143 144 145 146 147 148 149 150 151 152 153 154 155 156 157 158 159\n"
             "160 161 162 163 164 165 166 167 168 169 170 171 172 173 174 175 176 177 178 179\n"
             "180 181 182 183 184 185 186 187 188 189 190 191 192 193 194 195 196 197 198 199\n"
             "200 201 202 203 204 205 206 207 208 209 210 211 212 213 214 215 216 217 218 219\n"
             "220 221 222 223 224 225 226 227 228 229 230 231 232 233 234 235 236 237 238 239\n"
             "240 241 242 243 244 245 246 247 248 249 250 251 252 253 254 255 256 257 258 259\n"
             "260 261 262 263 264 265 266 267 268 269 270 271 272 273 274 275 276 277 278 279\n"
             "280 281 282 283 284 285 286 287 288 289 290 291 292 293 294 295 296 297 298 299\n"
             "300 301 302 303 304 305 306 307 308 309 310 311 312 313 314 315 316 317 318 319\n"
             "320 321 322 323 324 325 326 327 328 329 330 331 332 333 334 335 336 337 338 339\n"
             "340 341 342 343 344 345 346 347 348 349 350 351 352 353 354 355 356 357 358 359\n"
             "360 361 362 363 364 365 366 367 368 369 370 371 372 373 374 375 376 377 378 379\n"
             "380 381 382 383 384 385 386 387 388 389 390 391 392 393 394 395 396 397 398 399\n"),
        ],
    ),
    dict(
        title="有效的字母异位词",
        star="简单",
        tags=["哈希表", "字符串"],
        time_limit=1,
        mem_limit=30000,
        desc=r"""给定两个只含小写字母的字符串 s 和 t。如果 t 是 s 的字母异位词，也就是两个字符串中每种字母出现的次数都相同，输出 YES，否则输出 NO。

## 输入格式

共两行，第一行一个字符串 s，第二行一个字符串 t。两个字符串都只含小写字母，1 <= |s|, |t| <= 1000。

## 输出格式

输出一行，YES 或 NO。

## 示例

```input
anagram
nagaram
```

```output
YES
```

## 提示

- 本题是 ACM 模式：提交完整程序（含 main），从标准输入读、向标准输出写。
- 两个字符串长度不同时一定不是字母异位词。""",
        sample_in="anagram\nnagaram\n",
        sample_out="YES\n",
        ref=r"""#include <bits/stdc++.h>
using namespace std;
int main() {
    ios::sync_with_stdio(false);
    cin.tie(0);
    string s, t;
    cin >> s >> t;
    if (s.size() != t.size()) {
        cout << "NO\n";
        return 0;
    }
    int cnt[26] = {0};
    for (size_t i = 0; i < s.size(); ++i) {
        cnt[s[i] - 'a']++;
        cnt[t[i] - 'a']--;
    }
    for (int i = 0; i < 26; ++i) {
        if (cnt[i] != 0) {
            cout << "NO\n";
            return 0;
        }
    }
    cout << "YES\n";
    return 0;
}""",
        cases=[
            "anagram\nnagaram\n",
            "a\na\n",
            "a\nb\n",
            "abc\nab\n",
            ("abcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcde"
             "abcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcde"
             "abcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcde"
             "abcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcde"
             "abcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcde"
             "\n"
             "abcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcde"
             "abcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcde"
             "abcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcde"
             "abcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcde"
             "abcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcdeabcde"
             "\n"),
        ],
    ),
    dict(
        title="十六进制转十进制",
        star="简单",
        tags=["数学", "字符串"],
        time_limit=1,
        mem_limit=30000,
        desc=r"""给定一个十六进制字符串，把它转换成十进制整数。十六进制中 0 到 9 仍表示 0 到 9，a 到 f 分别表示 10 到 15。

## 输入格式

一行一个十六进制字符串，只包含数字 0-9 和小写字母 a-f，长度不超过 16，可能含有前导零。

## 输出格式

输出一个十进制整数，不要输出前导零。

## 示例

```input
1a
```

```output
26
```

## 提示

- 本题是 ACM 模式：提交完整程序（含 main），从标准输入读、向标准输出写。
- 输入的长度和内容保证结果不超过 2^64 - 1。""",
        sample_in="1a\n",
        sample_out="26\n",
        ref=r"""#include <bits/stdc++.h>
using namespace std;
int main() {
    ios::sync_with_stdio(false);
    cin.tie(0);
    string s;
    cin >> s;
    unsigned long long v = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        int d;
        if (s[i] >= '0' && s[i] <= '9') d = s[i] - '0';
        else d = s[i] - 'a' + 10;
        v = v * 16ULL + (unsigned long long)d;
    }
    cout << v << "\n";
    return 0;
}""",
        cases=[
            "1a\n",
            "0\n",
            "000f\n",
            "ffffffffffffffff\n",
            "1000000000000000\n",
        ],
    ),
    dict(
        title="只出现一次的数字",
        star="简单",
        tags=["位运算", "数组"],
        time_limit=1,
        mem_limit=30000,
        desc=r"""给定 n 个整数，其中只有一个数出现了 1 次，其余每个数都恰好出现了 2 次。请找出那个只出现了一次的数。

## 输入格式

第一行一个奇数 n，1 <= n <= 500。
第二行 n 个整数，0 <= 每个整数 <= 10^9。

## 输出格式

输出一个整数，表示只出现了一次的数。

## 示例

```input
5
2 3 2 4 3
```

```output
4
```

## 提示

- 本题是 ACM 模式：提交完整程序（含 main），从标准输入读、向标准输出写。
- 相同数字异或的结果是 0，可以利用这一点。""",
        sample_in="5\n2 3 2 4 3\n",
        sample_out="4\n",
        ref=r"""#include <bits/stdc++.h>
using namespace std;
int main() {
    ios::sync_with_stdio(false);
    cin.tie(0);
    int n;
    cin >> n;
    long long x = 0, a;
    for (int i = 0; i < n; ++i) {
        cin >> a;
        x ^= a;
    }
    cout << x << "\n";
    return 0;
}""",
        cases=[
            "5\n2 3 2 4 3\n",
            "1\n7\n",
            "3\n5 5 9\n",
            "5\n1000000000 1000000000 123 456 456\n",
            ("201\n"
             "1 1 2 2 3 3 4 4 5 5 6 6 7 7 8 8 9 9 10 10\n"
             "11 11 12 12 13 13 14 14 15 15 16 16 17 17 18 18 19 19 20 20\n"
             "21 21 22 22 23 23 24 24 25 25 26 26 27 27 28 28 29 29 30 30\n"
             "31 31 32 32 33 33 34 34 35 35 36 36 37 37 38 38 39 39 40 40\n"
             "41 41 42 42 43 43 44 44 45 45 46 46 47 47 48 48 49 49 50 50\n"
             "51 51 52 52 53 53 54 54 55 55 56 56 57 57 58 58 59 59 60 60\n"
             "61 61 62 62 63 63 64 64 65 65 66 66 67 67 68 68 69 69 70 70\n"
             "71 71 72 72 73 73 74 74 75 75 76 76 77 77 78 78 79 79 80 80\n"
             "81 81 82 82 83 83 84 84 85 85 86 86 87 87 88 88 89 89 90 90\n"
             "91 91 92 92 93 93 94 94 95 95 96 96 97 97 98 98 99 99 100 100\n"
             "777\n"),
        ],
    ),
    dict(
        title="字符串压缩",
        star="简单",
        tags=["字符串", "模拟"],
        time_limit=1,
        mem_limit=30000,
        desc=r"""给定一个只含小写字母的字符串，把其中连续相同的字符压成一段。每一段输出该字符和这一段的长度，长度紧跟在字符后面。

## 输入格式

一行一个字符串 s，只含小写字母，1 <= |s| <= 1000。

## 输出格式

输出压缩后的字符串，占一行。每一段都要写出长度，即使长度是 1 也要写。

## 示例

```input
aaabbc
```

```output
a3b2c1
```

## 提示

- 本题是 ACM 模式：提交完整程序（含 main），从标准输入读、向标准输出写。
- 长度可能超过 9，要按十进制完整输出，例如 12 个 a 输出 a12。""",
        sample_in="aaabbc\n",
        sample_out="a3b2c1\n",
        ref=r"""#include <bits/stdc++.h>
using namespace std;
int main() {
    ios::sync_with_stdio(false);
    cin.tie(0);
    string s;
    cin >> s;
    for (size_t i = 0; i < s.size();) {
        size_t j = i;
        while (j < s.size() && s[j] == s[i]) ++j;
        cout << s[i] << (j - i);
        i = j;
    }
    cout << "\n";
    return 0;
}""",
        cases=[
            "aaabbc\n",
            "a\n",
            "aaaaaaaaaa\n",
            "ababab\n",
            ("aabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddee"
             "aabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddee"
             "aabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddee"
             "aabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddee"
             "aabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddee"
             "aabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddee"
             "aabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddee"
             "aabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddee"
             "aabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddee"
             "aabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddeeaabbccddee"
             "\n"),
        ],
    ),
    dict(
        title="最长无重复子串",
        star="中等",
        tags=["滑动窗口", "哈希表", "字符串"],
        time_limit=1,
        mem_limit=30000,
        desc=r"""给定一个只含小写字母的字符串 s，求其中不含重复字符的最长连续子串的长度。

## 输入格式

一行一个字符串 s，只含小写字母，1 <= |s| <= 1000。

## 输出格式

输出一个整数，表示最长无重复字符连续子串的长度。

## 示例

```input
abcabcbb
```

```output
3
```

## 提示

- 本题是 ACM 模式：提交完整程序（含 main），从标准输入读、向标准输出写。
- 子串必须连续，长度为 1 的子串一定不含重复字符。""",
        sample_in="abcabcbb\n",
        sample_out="3\n",
        ref=r"""#include <bits/stdc++.h>
using namespace std;
int main() {
    ios::sync_with_stdio(false);
    cin.tie(0);
    string s;
    cin >> s;
    int last[26];
    for (int i = 0; i < 26; ++i) last[i] = -1;
    int best = 0, left = 0;
    for (int right = 0; right < (int)s.size(); ++right) {
        int c = s[right] - 'a';
        if (last[c] >= left) left = last[c] + 1;
        last[c] = right;
        best = max(best, right - left + 1);
    }
    cout << best << "\n";
    return 0;
}""",
        cases=[
            "abcabcbb\n",
            "a\n",
            "bbbbb\n",
            "pwwkew\n",
            ("abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij"
             "abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij"
             "abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij"
             "abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij"
             "abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij"
             "abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij"
             "abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij"
             "abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij"
             "abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij"
             "abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij"
             "\n"),
        ],
    ),
    dict(
        title="单调栈求下一个更大元素",
        star="中等",
        tags=["单调栈", "数组"],
        time_limit=1,
        mem_limit=30000,
        desc=r"""给定一个长度为 n 的整数序列 a。对每个位置 i，求它右边第一个严格大于 a[i] 的元素；如果不存在，结果为 -1。

## 输入格式

第一行一个整数 n，1 <= n <= 500。
第二行 n 个整数，1 <= a[i] <= 10^9。

## 输出格式

输出 n 个整数，依次表示每个位置的下一个更大元素，相邻整数之间用一个空格隔开。

## 示例

```input
5
1 3 2 4 5
```

```output
3 4 4 5 -1
```

## 提示

- 本题是 ACM 模式：提交完整程序（含 main），从标准输入读、向标准输出写。
- 要求严格大于，相等不算更大。""",
        sample_in="5\n1 3 2 4 5\n",
        sample_out="3 4 4 5 -1\n",
        ref=r"""#include <bits/stdc++.h>
using namespace std;
int main() {
    ios::sync_with_stdio(false);
    cin.tie(0);
    int n;
    cin >> n;
    vector<long long> a(n);
    for (int i = 0; i < n; ++i) cin >> a[i];
    vector<long long> res(n, -1);
    stack<int> st;
    for (int i = n - 1; i >= 0; --i) {
        while (!st.empty() && a[st.top()] <= a[i]) st.pop();
        if (!st.empty()) res[i] = a[st.top()];
        st.push(i);
    }
    for (int i = 0; i < n; ++i) {
        if (i) cout << " ";
        cout << res[i];
    }
    cout << "\n";
    return 0;
}""",
        cases=[
            "5\n1 3 2 4 5\n",
            "1\n10\n",
            "4\n5 5 5 5\n",
            "8\n9 8 7 6 5 4 3 2\n",
            ("500\n"
             "1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20\n"
             "21 22 23 24 25 26 27 28 29 30 31 32 33 34 35 36 37 38 39 40\n"
             "41 42 43 44 45 46 47 48 49 50 51 52 53 54 55 56 57 58 59 60\n"
             "61 62 63 64 65 66 67 68 69 70 71 72 73 74 75 76 77 78 79 80\n"
             "81 82 83 84 85 86 87 88 89 90 91 92 93 94 95 96 97 98 99 100\n"
             "101 102 103 104 105 106 107 108 109 110 111 112 113 114 115 116 117 118 119 120\n"
             "121 122 123 124 125 126 127 128 129 130 131 132 133 134 135 136 137 138 139 140\n"
             "141 142 143 144 145 146 147 148 149 150 151 152 153 154 155 156 157 158 159 160\n"
             "161 162 163 164 165 166 167 168 169 170 171 172 173 174 175 176 177 178 179 180\n"
             "181 182 183 184 185 186 187 188 189 190 191 192 193 194 195 196 197 198 199 200\n"
             "201 202 203 204 205 206 207 208 209 210 211 212 213 214 215 216 217 218 219 220\n"
             "221 222 223 224 225 226 227 228 229 230 231 232 233 234 235 236 237 238 239 240\n"
             "241 242 243 244 245 246 247 248 249 250 251 252 253 254 255 256 257 258 259 260\n"
             "261 262 263 264 265 266 267 268 269 270 271 272 273 274 275 276 277 278 279 280\n"
             "281 282 283 284 285 286 287 288 289 290 291 292 293 294 295 296 297 298 299 300\n"
             "301 302 303 304 305 306 307 308 309 310 311 312 313 314 315 316 317 318 319 320\n"
             "321 322 323 324 325 326 327 328 329 330 331 332 333 334 335 336 337 338 339 340\n"
             "341 342 343 344 345 346 347 348 349 350 351 352 353 354 355 356 357 358 359 360\n"
             "361 362 363 364 365 366 367 368 369 370 371 372 373 374 375 376 377 378 379 380\n"
             "381 382 383 384 385 386 387 388 389 390 391 392 393 394 395 396 397 398 399 400\n"
             "401 402 403 404 405 406 407 408 409 410 411 412 413 414 415 416 417 418 419 420\n"
             "421 422 423 424 425 426 427 428 429 430 431 432 433 434 435 436 437 438 439 440\n"
             "441 442 443 444 445 446 447 448 449 450 451 452 453 454 455 456 457 458 459 460\n"
             "461 462 463 464 465 466 467 468 469 470 471 472 473 474 475 476 477 478 479 480\n"
             "481 482 483 484 485 486 487 488 489 490 491 492 493 494 495 496 497 498 499 500\n"),
        ],
    ),
    dict(
        title="最长连续序列",
        star="中等",
        tags=["哈希表", "数组"],
        time_limit=1,
        mem_limit=30000,
        desc=r"""给定 n 个整数，它们可能重复、可能无序。求其中最长的连续整数序列的长度，序列中的数在原数组中不必相邻，但数值必须一个接一个，例如 3, 4, 5, 6。

## 输入格式

第一行一个整数 n，1 <= n <= 500。
第二行 n 个整数，0 <= 每个整数 <= 10^9。

## 输出格式

输出一个整数，表示最长连续整数序列的长度。

## 示例

```input
6
100 4 200 1 3 2
```

```output
4
```

## 提示

- 本题是 ACM 模式：提交完整程序（含 main），从标准输入读、向标准输出写。
- 相同的数只算一次，例如 1 1 1 的最长连续序列长度是 1。""",
        sample_in="6\n100 4 200 1 3 2\n",
        sample_out="4\n",
        ref=r"""#include <bits/stdc++.h>
using namespace std;
int main() {
    ios::sync_with_stdio(false);
    cin.tie(0);
    int n;
    cin >> n;
    unordered_set<long long> S;
    for (int i = 0; i < n; ++i) {
        long long x;
        cin >> x;
        S.insert(x);
    }
    int best = 0;
    for (unordered_set<long long>::iterator it = S.begin(); it != S.end(); ++it) {
        long long x = *it;
        if (S.find(x - 1) == S.end()) {
            int len = 0;
            long long y = x;
            while (S.find(y) != S.end()) {
                ++len;
                ++y;
            }
            if (len > best) best = len;
        }
    }
    cout << best << "\n";
    return 0;
}""",
        cases=[
            "6\n100 4 200 1 3 2\n",
            "1\n5\n",
            "5\n1 2 3 4 5\n",
            "6\n1 1 1 1 1 1\n",
            ("200\n"
             "1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20\n"
             "1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20\n"
             "1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20\n"
             "1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20\n"
             "1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20\n"
             "1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20\n"
             "1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20\n"
             "1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20\n"
             "1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20\n"
             "1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20\n"),
        ],
    ),
    dict(
        title="验证栈序列",
        star="中等",
        tags=["栈", "数组"],
        time_limit=1,
        mem_limit=30000,
        desc=r"""有一个栈，我们按 1, 2, 3, ..., n 的顺序依次把数字压入栈中。每次压入后、下一次压入前，都可以随时弹出栈顶元素。给定一个长度为 n 的排列，判断它是否可能是这个栈的弹出序列。

## 输入格式

第一行一个整数 n，1 <= n <= 500。
第二行 n 个整数，是 1 到 n 的一个排列。

## 输出格式

如果该序列可能是弹出序列，输出 YES，否则输出 NO。

## 示例

```input
5
4 5 3 2 1
```

```output
YES
```

## 提示

- 本题是 ACM 模式：提交完整程序（含 main），从标准输入读、向标准输出写。
- 入栈顺序固定为从小到大。""",
        sample_in="5\n4 5 3 2 1\n",
        sample_out="YES\n",
        ref=r"""#include <bits/stdc++.h>
using namespace std;
int main() {
    ios::sync_with_stdio(false);
    cin.tie(0);
    int n;
    cin >> n;
    vector<int> p(n);
    for (int i = 0; i < n; ++i) cin >> p[i];
    stack<int> st;
    int cur = 1;
    bool ok = true;
    for (int i = 0; i < n; ++i) {
        while (cur <= p[i]) {
            st.push(cur);
            ++cur;
        }
        if (st.empty() || st.top() != p[i]) {
            ok = false;
            break;
        }
        st.pop();
    }
    cout << (ok ? "YES\n" : "NO\n");
    return 0;
}""",
        cases=[
            "5\n4 5 3 2 1\n",
            "1\n1\n",
            "3\n3 1 2\n",
            "5\n1 2 3 4 5\n",
            ("200\n"
             "200 199 198 197 196 195 194 193 192 191 190 189 188 187 186 185 184 183 182 181\n"
             "180 179 178 177 176 175 174 173 172 171 170 169 168 167 166 165 164 163 162 161\n"
             "160 159 158 157 156 155 154 153 152 151 150 149 148 147 146 145 144 143 142 141\n"
             "140 139 138 137 136 135 134 133 132 131 130 129 128 127 126 125 124 123 122 121\n"
             "120 119 118 117 116 115 114 113 112 111 110 109 108 107 106 105 104 103 102 101\n"
             "100 99 98 97 96 95 94 93 92 91 90 89 88 87 86 85 84 83 82 81\n"
             "80 79 78 77 76 75 74 73 72 71 70 69 68 67 66 65 64 63 62 61\n"
             "60 59 58 57 56 55 54 53 52 51 50 49 48 47 46 45 44 43 42 41\n"
             "40 39 38 37 36 35 34 33 32 31 30 29 28 27 26 25 24 23 22 21\n"
             "20 19 18 17 16 15 14 13 12 11 10 9 8 7 6 5 4 3 2 1\n"),
        ],
    ),
    dict(
        title="最小栈",
        star="中等",
        tags=["栈", "设计"],
        time_limit=1,
        mem_limit=30000,
        desc=r"""设计一个支持 push、pop、top、getMin 四种操作的栈，其中 getMin 返回当前栈中的最小元素。所有操作都保证合法：pop、top、getMin 只会在栈非空时调用。

## 输入格式

第一行一个整数 q，1 <= q <= 1000，表示操作数。
接下来 q 行，每行是以下四种之一：
push x  把整数 x 压入栈，-10^9 <= x <= 10^9
pop     弹出栈顶元素
top     查询栈顶元素
getMin  查询当前栈中的最小元素

## 输出格式

对于每个 top 和 getMin 操作，按调用顺序各输出一行一个整数。

## 示例

```input
7
push -2
push 0
push -3
getMin
pop
top
getMin
```

```output
-3
0
-2
```

## 提示

- 本题是 ACM 模式：提交完整程序（含 main），从标准输入读、向标准输出写。
- 操作名都是小写字母。""",
        sample_in="7\npush -2\npush 0\npush -3\ngetMin\npop\ntop\ngetMin\n",
        sample_out="-3\n0\n-2\n",
        ref=r"""#include <bits/stdc++.h>
using namespace std;
int main() {
    ios::sync_with_stdio(false);
    cin.tie(0);
    int q;
    cin >> q;
    stack<long long> st, mn;
    while (q--) {
        string op;
        cin >> op;
        if (op == "push") {
            long long x;
            cin >> x;
            st.push(x);
            if (mn.empty() || x < mn.top()) mn.push(x);
            else mn.push(mn.top());
        } else if (op == "pop") {
            st.pop();
            mn.pop();
        } else if (op == "top") {
            cout << st.top() << "\n";
        } else if (op == "getMin") {
            cout << mn.top() << "\n";
        }
    }
    return 0;
}""",
        cases=[
            "7\npush -2\npush 0\npush -3\ngetMin\npop\ntop\ngetMin\n",
            "4\npush 5\ntop\ngetMin\npop\n",
            "4\npush 1\npush 2\npop\ngetMin\n",
            ("100\n"
             "push 1\npush 2\npush 3\npush 4\npush 5\npush 6\npush 7\npush 8\npush 9\npush 10\n"
             "push 11\npush 12\npush 13\npush 14\npush 15\npush 16\npush 17\npush 18\npush 19\npush 20\n"
             "push 21\npush 22\npush 23\npush 24\npush 25\npush 26\npush 27\npush 28\npush 29\npush 30\n"
             "push 31\npush 32\npush 33\npush 34\npush 35\npush 36\npush 37\npush 38\npush 39\npush 40\n"
             "push 41\npush 42\npush 43\npush 44\npush 45\npush 46\npush 47\npush 48\npush 49\npush 50\n"
             "getMin\ngetMin\ngetMin\ngetMin\ngetMin\ngetMin\ngetMin\ngetMin\ngetMin\ngetMin\n"
             "getMin\ngetMin\ngetMin\ngetMin\ngetMin\ngetMin\ngetMin\ngetMin\ngetMin\ngetMin\n"
             "getMin\ngetMin\ngetMin\ngetMin\ngetMin\ngetMin\ngetMin\ngetMin\ngetMin\ngetMin\n"
             "getMin\ngetMin\ngetMin\ngetMin\ngetMin\ngetMin\ngetMin\ngetMin\ngetMin\ngetMin\n"
             "getMin\ngetMin\ngetMin\ngetMin\ngetMin\ngetMin\ngetMin\ngetMin\ngetMin\ngetMin\n"),
        ],
    ),
    dict(
        title="螺旋矩阵",
        star="中等",
        tags=["矩阵", "模拟"],
        time_limit=1,
        mem_limit=30000,
        desc=r"""给定一个 n 行 m 列的整数矩阵，按顺时针螺旋顺序从外到内访问所有元素，并输出访问顺序。

## 输入格式

第一行两个整数 n 和 m，1 <= n, m <= 20。
接下来 n 行，每行 m 个整数，表示矩阵元素，|元素| <= 1000。

## 输出格式

输出一行，按螺旋顺序排列的所有元素，相邻整数之间用一个空格隔开。

## 示例

```input
3 3
1 2 3
4 5 6
7 8 9
```

```output
1 2 3 6 9 8 7 4 5
```

## 提示

- 本题是 ACM 模式：提交完整程序（含 main），从标准输入读、向标准输出写。
- 访问顺序依次是：向右、向下、向左、向上，然后不断向内收缩。""",
        sample_in="3 3\n1 2 3\n4 5 6\n7 8 9\n",
        sample_out="1 2 3 6 9 8 7 4 5\n",
        ref=r"""#include <bits/stdc++.h>
using namespace std;
int main() {
    ios::sync_with_stdio(false);
    cin.tie(0);
    int n, m;
    cin >> n >> m;
    vector<vector<long long> > a(n, vector<long long>(m));
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < m; ++j) cin >> a[i][j];
    vector<long long> res;
    int top = 0, bottom = n - 1, left = 0, right = m - 1;
    while (top <= bottom && left <= right) {
        for (int j = left; j <= right; ++j) res.push_back(a[top][j]);
        ++top;
        for (int i = top; i <= bottom; ++i) res.push_back(a[i][right]);
        --right;
        if (top <= bottom) {
            for (int j = right; j >= left; --j) res.push_back(a[bottom][j]);
            --bottom;
        }
        if (left <= right) {
            for (int i = bottom; i >= top; --i) res.push_back(a[i][left]);
            ++left;
        }
    }
    for (size_t i = 0; i < res.size(); ++i) {
        if (i) cout << " ";
        cout << res[i];
    }
    cout << "\n";
    return 0;
}""",
        cases=[
            "3 3\n1 2 3\n4 5 6\n7 8 9\n",
            "1 1\n7\n",
            "1 5\n1 2 3 4 5\n",
            "5 1\n1\n2\n3\n4\n5\n",
            ("20 20\n"
             "0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19\n"
             "20 21 22 23 24 25 26 27 28 29 30 31 32 33 34 35 36 37 38 39\n"
             "40 41 42 43 44 45 46 47 48 49 50 51 52 53 54 55 56 57 58 59\n"
             "60 61 62 63 64 65 66 67 68 69 70 71 72 73 74 75 76 77 78 79\n"
             "80 81 82 83 84 85 86 87 88 89 90 91 92 93 94 95 96 97 98 99\n"
             "100 101 102 103 104 105 106 107 108 109 110 111 112 113 114 115 116 117 118 119\n"
             "120 121 122 123 124 125 126 127 128 129 130 131 132 133 134 135 136 137 138 139\n"
             "140 141 142 143 144 145 146 147 148 149 150 151 152 153 154 155 156 157 158 159\n"
             "160 161 162 163 164 165 166 167 168 169 170 171 172 173 174 175 176 177 178 179\n"
             "180 181 182 183 184 185 186 187 188 189 190 191 192 193 194 195 196 197 198 199\n"
             "200 201 202 203 204 205 206 207 208 209 210 211 212 213 214 215 216 217 218 219\n"
             "220 221 222 223 224 225 226 227 228 229 230 231 232 233 234 235 236 237 238 239\n"
             "240 241 242 243 244 245 246 247 248 249 250 251 252 253 254 255 256 257 258 259\n"
             "260 261 262 263 264 265 266 267 268 269 270 271 272 273 274 275 276 277 278 279\n"
             "280 281 282 283 284 285 286 287 288 289 290 291 292 293 294 295 296 297 298 299\n"
             "300 301 302 303 304 305 306 307 308 309 310 311 312 313 314 315 316 317 318 319\n"
             "320 321 322 323 324 325 326 327 328 329 330 331 332 333 334 335 336 337 338 339\n"
             "340 341 342 343 344 345 346 347 348 349 350 351 352 353 354 355 356 357 358 359\n"
             "360 361 362 363 364 365 366 367 368 369 370 371 372 373 374 375 376 377 378 379\n"
             "380 381 382 383 384 385 386 387 388 389 390 391 392 393 394 395 396 397 398 399\n"),
        ],
    ),
    dict(
        title="矩阵置零",
        star="中等",
        tags=["矩阵", "数组"],
        time_limit=1,
        mem_limit=30000,
        desc=r"""给定一个 n 行 m 列的整数矩阵。如果某个元素等于 0，就把它所在的整行和整列都变成 0。请输出处理后的矩阵。

## 输入格式

第一行两个整数 n 和 m，1 <= n, m <= 20。
接下来 n 行，每行 m 个整数，表示矩阵元素，|元素| <= 10^9。

## 输出格式

输出 n 行，每行 m 个整数，表示处理后的矩阵。同一行的整数之间用一个空格隔开。

## 示例

```input
3 3
1 2 3
4 0 6
7 8 9
```

```output
1 0 3
0 0 0
7 0 9
```

## 提示

- 本题是 ACM 模式：提交完整程序（含 main），从标准输入读、向标准输出写。
- 置零要基于原矩阵中 0 的位置，不能边修改边判断。""",
        sample_in="3 3\n1 2 3\n4 0 6\n7 8 9\n",
        sample_out="1 0 3\n0 0 0\n7 0 9\n",
        ref=r"""#include <bits/stdc++.h>
using namespace std;
int main() {
    ios::sync_with_stdio(false);
    cin.tie(0);
    int n, m;
    cin >> n >> m;
    vector<vector<long long> > a(n, vector<long long>(m));
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < m; ++j) cin >> a[i][j];
    vector<char> row(n, 0), col(m, 0);
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < m; ++j)
            if (a[i][j] == 0) {
                row[i] = 1;
                col[j] = 1;
            }
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < m; ++j) {
            if (j) cout << " ";
            if (row[i] || col[j]) cout << 0;
            else cout << a[i][j];
        }
        cout << "\n";
    }
    return 0;
}""",
        cases=[
            "3 3\n1 2 3\n4 0 6\n7 8 9\n",
            "1 1\n0\n",
            "2 2\n1 2\n3 4\n",
            "3 4\n1 2 0 3\n4 5 6 7\n0 8 9 10\n",
            ("20 20\n"
             "0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19\n"
             "20 21 22 23 24 25 26 27 28 29 30 31 32 33 34 35 36 37 38 39\n"
             "40 41 42 43 44 45 46 47 48 49 50 51 52 53 54 55 56 57 58 59\n"
             "60 61 62 63 64 65 66 67 68 69 70 71 72 73 74 75 76 77 78 79\n"
             "80 81 82 83 84 85 86 87 88 89 90 91 92 93 94 95 96 97 98 99\n"
             "100 101 102 103 104 105 106 107 108 109 110 111 112 113 114 115 116 117 118 119\n"
             "120 121 122 123 124 125 126 127 128 129 130 131 132 133 134 135 136 137 138 139\n"
             "140 141 142 143 144 145 146 147 148 149 150 151 152 153 154 155 156 157 158 159\n"
             "160 161 162 163 164 165 166 167 168 169 170 171 172 173 174 175 176 177 178 179\n"
             "180 181 182 183 184 185 186 187 188 189 190 191 192 193 194 195 196 197 198 199\n"
             "200 201 202 203 204 205 206 207 208 209 210 211 212 213 214 215 216 217 218 219\n"
             "220 221 222 223 224 225 226 227 228 229 230 231 232 233 234 235 236 237 238 239\n"
             "240 241 242 243 244 245 246 247 248 249 250 251 252 253 254 255 256 257 258 259\n"
             "260 261 262 263 264 265 266 267 268 269 270 271 272 273 274 275 276 277 278 279\n"
             "280 281 282 283 284 285 286 287 288 289 290 291 292 293 294 295 296 297 298 299\n"
             "300 301 302 303 304 305 306 307 308 309 310 311 312 313 314 315 316 317 318 319\n"
             "320 321 322 323 324 325 326 327 328 329 330 331 332 333 334 335 336 337 338 339\n"
             "340 341 342 343 344 345 346 347 348 349 350 351 352 353 354 355 356 357 358 359\n"
             "360 361 362 363 364 365 366 367 368 369 370 371 372 373 374 375 376 377 378 379\n"
             "380 381 382 383 384 385 386 387 388 389 390 391 392 393 394 395 396 397 398 399\n"),
        ],
    ),
    dict(
        title="搜索二维矩阵",
        star="中等",
        tags=["矩阵", "二分查找"],
        time_limit=1,
        mem_limit=30000,
        desc=r"""给定一个 n 行 m 列的整数矩阵，矩阵的每一行都从左到右递增，并且每一行的第一个数都大于上一行的最后一个数。再给定一个目标值 target，判断它是否出现在矩阵中。

## 输入格式

第一行三个整数 n、m、target，1 <= n, m <= 20，|target| <= 10^9。
接下来 n 行，每行 m 个整数，表示严格递增的矩阵，|元素| <= 10^9。

## 输出格式

如果 target 在矩阵中，输出 YES，否则输出 NO。

## 示例

```input
3 4 7
1 3 5 7
10 11 16 20
23 30 34 50
```

```output
YES
```

## 提示

- 本题是 ACM 模式：提交完整程序（含 main），从标准输入读、向标准输出写。
- 整个矩阵按行展开后是一个严格递增的序列。""",
        sample_in="3 4 7\n1 3 5 7\n10 11 16 20\n23 30 34 50\n",
        sample_out="YES\n",
        ref=r"""#include <bits/stdc++.h>
using namespace std;
int main() {
    ios::sync_with_stdio(false);
    cin.tie(0);
    int n, m;
    long long target;
    cin >> n >> m >> target;
    vector<long long> a(n * m);
    for (int i = 0; i < n * m; ++i) cin >> a[i];
    int lo = 0, hi = n * m - 1;
    bool found = false;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        if (a[mid] == target) {
            found = true;
            break;
        } else if (a[mid] < target) {
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    cout << (found ? "YES\n" : "NO\n");
    return 0;
}""",
        cases=[
            "3 4 7\n1 3 5 7\n10 11 16 20\n23 30 34 50\n",
            "1 1 5\n5\n",
            "1 1 5\n4\n",
            "4 4 10\n2 4 6 8\n10 12 14 16\n18 20 22 24\n26 28 30 32\n",
            ("20 20 401\n"
             "0 2 4 6 8 10 12 14 16 18 20 22 24 26 28 30 32 34 36 38\n"
             "40 42 44 46 48 50 52 54 56 58 60 62 64 66 68 70 72 74 76 78\n"
             "80 82 84 86 88 90 92 94 96 98 100 102 104 106 108 110 112 114 116 118\n"
             "120 122 124 126 128 130 132 134 136 138 140 142 144 146 148 150 152 154 156 158\n"
             "160 162 164 166 168 170 172 174 176 178 180 182 184 186 188 190 192 194 196 198\n"
             "200 202 204 206 208 210 212 214 216 218 220 222 224 226 228 230 232 234 236 238\n"
             "240 242 244 246 248 250 252 254 256 258 260 262 264 266 268 270 272 274 276 278\n"
             "280 282 284 286 288 290 292 294 296 298 300 302 304 306 308 310 312 314 316 318\n"
             "320 322 324 326 328 330 332 334 336 338 340 342 344 346 348 350 352 354 356 358\n"
             "360 362 364 366 368 370 372 374 376 378 380 382 384 386 388 390 392 394 396 398\n"
             "400 402 404 406 408 410 412 414 416 418 420 422 424 426 428 430 432 434 436 438\n"
             "440 442 444 446 448 450 452 454 456 458 460 462 464 466 468 470 472 474 476 478\n"
             "480 482 484 486 488 490 492 494 496 498 500 502 504 506 508 510 512 514 516 518\n"
             "520 522 524 526 528 530 532 534 536 538 540 542 544 546 548 550 552 554 556 558\n"
             "560 562 564 566 568 570 572 574 576 578 580 582 584 586 588 590 592 594 596 598\n"
             "600 602 604 606 608 610 612 614 616 618 620 622 624 626 628 630 632 634 636 638\n"
             "640 642 644 646 648 650 652 654 656 658 660 662 664 666 668 670 672 674 676 678\n"
             "680 682 684 686 688 690 692 694 696 698 700 702 704 706 708 710 712 714 716 718\n"
             "720 722 724 726 728 730 732 734 736 738 740 742 744 746 748 750 752 754 756 758\n"
             "760 762 764 766 768 770 772 774 776 778 780 782 784 786 788 790 792 794 796 798\n"),
        ],
    ),
    dict(
        title="字符串相乘",
        star="中等",
        tags=["字符串", "数学"],
        time_limit=1,
        mem_limit=30000,
        desc=r"""给定两个用十进制字符串表示的非负整数，求它们的乘积。不能使用把字符串直接转成整数再相乘的内置大数功能。

## 输入格式

共两行，第一行一个字符串 a，第二行一个字符串 b。a、b 都只含数字 0-9，长度不超过 200，且没有前导零，除非这个数本身就是 0。

## 输出格式

输出一行一个十进制字符串，表示 a 与 b 的乘积，不能有前导零（乘积为 0 时输出 0）。

## 示例

```input
123
456
```

```output
56088
```

## 提示

- 本题是 ACM 模式：提交完整程序（含 main），从标准输入读、向标准输出写。
- 乘积的位数最多是 400 位。""",
        sample_in="123\n456\n",
        sample_out="56088\n",
        ref=r"""#include <bits/stdc++.h>
using namespace std;
int main() {
    ios::sync_with_stdio(false);
    cin.tie(0);
    string a, b;
    cin >> a >> b;
    if (a == "0" || b == "0") {
        cout << "0\n";
        return 0;
    }
    int n = a.size(), m = b.size();
    vector<int> res(n + m, 0);
    for (int i = n - 1; i >= 0; --i) {
        for (int j = m - 1; j >= 0; --j) {
            int mul = (a[i] - '0') * (b[j] - '0');
            int p1 = i + j, p2 = i + j + 1;
            int sum = mul + res[p2];
            res[p2] = sum % 10;
            res[p1] += sum / 10;
        }
    }
    for (int k = n + m - 1; k > 0; --k) {
        res[k - 1] += res[k] / 10;
        res[k] %= 10;
    }
    int start = 0;
    while (start < n + m && res[start] == 0) ++start;
    for (int k = start; k < n + m; ++k) cout << res[k];
    cout << "\n";
    return 0;
}""",
        cases=[
            "123\n456\n",
            "0\n0\n",
            "9\n9\n",
            "1\n999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999999\n",
            ("1234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890"
             "1234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890"
             "\n"
             "9876543210987654321098765432109876543210987654321098765432109876543210987654321098765432109876543210"
             "9876543210987654321098765432109876543210987654321098765432109876543210987654321098765432109876543210"
             "\n"),
        ],
    ),
    dict(
        title="整数转罗马数字",
        star="中等",
        tags=["字符串", "数学"],
        time_limit=1,
        mem_limit=30000,
        desc=r"""给定一个整数 n，把它转换成罗马数字。罗马数字由 I、V、X、L、C、D、M 组成，本题使用标准的减法规则，例如 4 写成 IV，9 写成 IX，40 写成 XL。

## 输入格式

一行一个整数 n，1 <= n <= 3999。

## 输出格式

输出一行，表示 n 的罗马数字。

## 示例

```input
1994
```

```output
MCMXCIV
```

## 提示

- 本题是 ACM 模式：提交完整程序（含 main），从标准输入读、向标准输出写。
- 罗马数字中的字母都是大写。""",
        sample_in="1994\n",
        sample_out="MCMXCIV\n",
        ref=r"""#include <bits/stdc++.h>
using namespace std;
int main() {
    ios::sync_with_stdio(false);
    cin.tie(0);
    int n;
    cin >> n;
    int val[13] = {1000, 900, 500, 400, 100, 90, 50, 40, 10, 9, 5, 4, 1};
    string sym[13] = {"M", "CM", "D", "CD", "C", "XC", "L", "XL", "X", "IX", "V", "IV", "I"};
    string res;
    for (int i = 0; i < 13; ++i) {
        while (n >= val[i]) {
            res += sym[i];
            n -= val[i];
        }
    }
    cout << res << "\n";
    return 0;
}""",
        cases=[
            "1994\n",
            "1\n",
            "4\n",
            "58\n",
            "3999\n",
        ],
    ),
    dict(
        title="十进制转任意进制",
        star="中等",
        tags=["数学", "字符串"],
        time_limit=1,
        mem_limit=30000,
        desc=r"""给定一个非负整数 n 和一个进制 b，把 n 转换成 b 进制表示。大于等于 10 的数字用相应的小写字母表示，其中 10 用 a、11 用 b，依此类推。

## 输入格式

一行两个整数 n 和 b，0 <= n <= 10^18，2 <= b <= 16。

## 输出格式

输出一行，表示 n 的 b 进制表示，不能有前导零，n = 0 时输出 0。

## 示例

```input
255 16
```

```output
ff
```

## 提示

- 本题是 ACM 模式：提交完整程序（含 main），从标准输入读、向标准输出写。
- 输出中的字母都是小写。""",
        sample_in="255 16\n",
        sample_out="ff\n",
        ref=r"""#include <bits/stdc++.h>
using namespace std;
int main() {
    ios::sync_with_stdio(false);
    cin.tie(0);
    unsigned long long n;
    int b;
    cin >> n >> b;
    if (n == 0) {
        cout << "0\n";
        return 0;
    }
    string s;
    while (n > 0) {
        int d = (int)(n % (unsigned long long)b);
        if (d < 10) s += char('0' + d);
        else s += char('a' + d - 10);
        n /= (unsigned long long)b;
    }
    reverse(s.begin(), s.end());
    cout << s << "\n";
    return 0;
}""",
        cases=[
            "255 16\n",
            "0 2\n",
            "10 2\n",
            "1000000000000000000 16\n",
            "1000000000000000000 7\n",
        ],
    ),
    dict(
        title="二进制求和",
        star="中等",
        tags=["字符串", "数学"],
        time_limit=1,
        mem_limit=30000,
        desc=r"""给定两个用二进制字符串表示的非负整数，求它们的和，并用二进制字符串输出。

## 输入格式

共两行，第一行一个二进制字符串 a，第二行一个二进制字符串 b。a、b 都只含 0 和 1，长度不超过 1000，且没有前导零，除非这个数本身就是 0。

## 输出格式

输出一行一个二进制字符串，表示 a + b，不能有前导零（和为 0 时输出 0）。

## 示例

```input
1010
1011
```

```output
10101
```

## 提示

- 本题是 ACM 模式：提交完整程序（含 main），从标准输入读、向标准输出写。
- 和可能比两个加数都多一位，例如 1 + 1 = 10。""",
        sample_in="1010\n1011\n",
        sample_out="10101\n",
        ref=r"""#include <bits/stdc++.h>
using namespace std;
int main() {
    ios::sync_with_stdio(false);
    cin.tie(0);
    string a, b;
    cin >> a >> b;
    int i = (int)a.size() - 1, j = (int)b.size() - 1, carry = 0;
    string res;
    while (i >= 0 || j >= 0 || carry) {
        int sum = carry;
        if (i >= 0) sum += a[i--] - '0';
        if (j >= 0) sum += b[j--] - '0';
        res += char('0' + sum % 2);
        carry = sum / 2;
    }
    reverse(res.begin(), res.end());
    size_t pos = res.find_first_not_of('0');
    if (pos == string::npos) cout << "0\n";
    else cout << res.substr(pos) << "\n";
    return 0;
}""",
        cases=[
            "1010\n1011\n",
            "0\n0\n",
            "1\n1\n",
            "111\n1\n",
            ("1111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111"
             "1111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111"
             "1111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111"
             "1111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111"
             "1111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111"
             "1111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111"
             "1111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111"
             "1111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111"
             "1111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111"
             "1111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111111"
             "\n1\n"),
        ],
    ),
    dict(
        title="柱状图中最大的矩形",
        star="困难",
        tags=["单调栈", "数组"],
        time_limit=1,
        mem_limit=30000,
        desc=r"""给定 n 个非负整数，表示一排宽度均为 1 的柱子的高度。求这排柱子能勾勒出的最大矩形面积。

## 输入格式

第一行一个整数 n，1 <= n <= 1000。
第二行 n 个整数，0 <= 每个整数 <= 10^9，表示每根柱子的高度。

## 输出格式

输出一个整数，表示最大矩形面积。

## 示例

```input
6
2 1 5 6 2 3
```

```output
10
```

## 提示

- 本题是 ACM 模式：提交完整程序（含 main），从标准输入读、向标准输出写。
- 面积可能超过 32 位整数范围，请使用 64 位整数。""",
        sample_in="6\n2 1 5 6 2 3\n",
        sample_out="10\n",
        ref=r"""#include <bits/stdc++.h>
using namespace std;
int main() {
    ios::sync_with_stdio(false);
    cin.tie(0);
    int n;
    cin >> n;
    vector<long long> h(n + 1);
    for (int i = 0; i < n; ++i) cin >> h[i];
    h[n] = 0;
    stack<int> st;
    long long ans = 0;
    for (int i = 0; i <= n; ++i) {
        while (!st.empty() && h[st.top()] >= h[i]) {
            long long height = h[st.top()];
            st.pop();
            int left = st.empty() ? -1 : st.top();
            long long width = (long long)i - left - 1;
            ans = max(ans, height * width);
        }
        st.push(i);
    }
    cout << ans << "\n";
    return 0;
}""",
        cases=[
            "6\n2 1 5 6 2 3\n",
            "1\n5\n",
            "5\n2 2 2 2 2\n",
            "6\n0 0 0 0 0 0\n",
            ("1000\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"
             "1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1\n"),
        ],
    ),
    dict(
        title="最大异或对",
        star="困难",
        tags=["位运算", "数组"],
        time_limit=1,
        mem_limit=30000,
        desc=r"""给定 n 个非负整数，从中选出两个不同位置的数进行异或运算，求能得到的结果的最大值。

## 输入格式

第一行一个整数 n，2 <= n <= 2000。
第二行 n 个整数，0 <= 每个整数 < 2^31。

## 输出格式

输出一个整数，表示最大异或结果。

## 示例

```input
3
3 10 5
```

```output
15
```

## 提示

- 本题是 ACM 模式：提交完整程序（含 main），从标准输入读、向标准输出写。
- 3 和 10 异或得到 9，10 和 5 异或得到 15，所以答案是 15。""",
        sample_in="3\n3 10 5\n",
        sample_out="15\n",
        ref=r"""#include <bits/stdc++.h>
using namespace std;
int trie[70005][2];
int sz = 1;
void insertNum(int x) {
    int u = 1;
    for (int b = 30; b >= 0; --b) {
        int bit = (x >> b) & 1;
        if (!trie[u][bit]) trie[u][bit] = ++sz;
        u = trie[u][bit];
    }
}
int queryNum(int x) {
    int u = 1, val = 0;
    for (int b = 30; b >= 0; --b) {
        int bit = (x >> b) & 1;
        int want = bit ^ 1;
        if (trie[u][want]) {
            val |= (1 << b);
            u = trie[u][want];
        } else {
            u = trie[u][bit];
        }
    }
    return val;
}
int main() {
    ios::sync_with_stdio(false);
    cin.tie(0);
    int n;
    cin >> n;
    int ans = 0;
    for (int i = 0; i < n; ++i) {
        int x;
        cin >> x;
        if (i == 0) {
            insertNum(x);
        } else {
            ans = max(ans, queryNum(x));
            insertNum(x);
        }
    }
    cout << ans << "\n";
    return 0;
}""",
        cases=[
            "3\n3 10 5\n",
            "2\n0 0\n",
            "2\n1 2\n",
            ("1000\n"
             "0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19\n"
             "20 21 22 23 24 25 26 27 28 29 30 31 32 33 34 35 36 37 38 39\n"
             "40 41 42 43 44 45 46 47 48 49 50 51 52 53 54 55 56 57 58 59\n"
             "60 61 62 63 64 65 66 67 68 69 70 71 72 73 74 75 76 77 78 79\n"
             "80 81 82 83 84 85 86 87 88 89 90 91 92 93 94 95 96 97 98 99\n"
             "100 101 102 103 104 105 106 107 108 109 110 111 112 113 114 115 116 117 118 119\n"
             "120 121 122 123 124 125 126 127 128 129 130 131 132 133 134 135 136 137 138 139\n"
             "140 141 142 143 144 145 146 147 148 149 150 151 152 153 154 155 156 157 158 159\n"
             "160 161 162 163 164 165 166 167 168 169 170 171 172 173 174 175 176 177 178 179\n"
             "180 181 182 183 184 185 186 187 188 189 190 191 192 193 194 195 196 197 198 199\n"
             "200 201 202 203 204 205 206 207 208 209 210 211 212 213 214 215 216 217 218 219\n"
             "220 221 222 223 224 225 226 227 228 229 230 231 232 233 234 235 236 237 238 239\n"
             "240 241 242 243 244 245 246 247 248 249 250 251 252 253 254 255 256 257 258 259\n"
             "260 261 262 263 264 265 266 267 268 269 270 271 272 273 274 275 276 277 278 279\n"
             "280 281 282 283 284 285 286 287 288 289 290 291 292 293 294 295 296 297 298 299\n"
             "300 301 302 303 304 305 306 307 308 309 310 311 312 313 314 315 316 317 318 319\n"
             "320 321 322 323 324 325 326 327 328 329 330 331 332 333 334 335 336 337 338 339\n"
             "340 341 342 343 344 345 346 347 348 349 350 351 352 353 354 355 356 357 358 359\n"
             "360 361 362 363 364 365 366 367 368 369 370 371 372 373 374 375 376 377 378 379\n"
             "380 381 382 383 384 385 386 387 388 389 390 391 392 393 394 395 396 397 398 399\n"
             "400 401 402 403 404 405 406 407 408 409 410 411 412 413 414 415 416 417 418 419\n"
             "420 421 422 423 424 425 426 427 428 429 430 431 432 433 434 435 436 437 438 439\n"
             "440 441 442 443 444 445 446 447 448 449 450 451 452 453 454 455 456 457 458 459\n"
             "460 461 462 463 464 465 466 467 468 469 470 471 472 473 474 475 476 477 478 479\n"
             "480 481 482 483 484 485 486 487 488 489 490 491 492 493 494 495 496 497 498 499\n"
             "500 501 502 503 504 505 506 507 508 509 510 511 512 513 514 515 516 517 518 519\n"
             "520 521 522 523 524 525 526 527 528 529 530 531 532 533 534 535 536 537 538 539\n"
             "540 541 542 543 544 545 546 547 548 549 550 551 552 553 554 555 556 557 558 559\n"
             "560 561 562 563 564 565 566 567 568 569 570 571 572 573 574 575 576 577 578 579\n"
             "580 581 582 583 584 585 586 587 588 589 590 591 592 593 594 595 596 597 598 599\n"
             "600 601 602 603 604 605 606 607 608 609 610 611 612 613 614 615 616 617 618 619\n"
             "620 621 622 623 624 625 626 627 628 629 630 631 632 633 634 635 636 637 638 639\n"
             "640 641 642 643 644 645 646 647 648 649 650 651 652 653 654 655 656 657 658 659\n"
             "660 661 662 663 664 665 666 667 668 669 670 671 672 673 674 675 676 677 678 679\n"
             "680 681 682 683 684 685 686 687 688 689 690 691 692 693 694 695 696 697 698 699\n"
             "700 701 702 703 704 705 706 707 708 709 710 711 712 713 714 715 716 717 718 719\n"
             "720 721 722 723 724 725 726 727 728 729 730 731 732 733 734 735 736 737 738 739\n"
             "740 741 742 743 744 745 746 747 748 749 750 751 752 753 754 755 756 757 758 759\n"
             "760 761 762 763 764 765 766 767 768 769 770 771 772 773 774 775 776 777 778 779\n"
             "780 781 782 783 784 785 786 787 788 789 790 791 792 793 794 795 796 797 798 799\n"
             "800 801 802 803 804 805 806 807 808 809 810 811 812 813 814 815 816 817 818 819\n"
             "820 821 822 823 824 825 826 827 828 829 830 831 832 833 834 835 836 837 838 839\n"
             "840 841 842 843 844 845 846 847 848 849 850 851 852 853 854 855 856 857 858 859\n"
             "860 861 862 863 864 865 866 867 868 869 870 871 872 873 874 875 876 877 878 879\n"
             "880 881 882 883 884 885 886 887 888 889 890 891 892 893 894 895 896 897 898 899\n"
             "900 901 902 903 904 905 906 907 908 909 910 911 912 913 914 915 916 917 918 919\n"
             "920 921 922 923 924 925 926 927 928 929 930 931 932 933 934 935 936 937 938 939\n"
             "940 941 942 943 944 945 946 947 948 949 950 951 952 953 954 955 956 957 958 959\n"
             "960 961 962 963 964 965 966 967 968 969 970 971 972 973 974 975 976 977 978 979\n"
             "980 981 982 983 984 985 986 987 988 989 990 991 992 993 994 995 996 997 998 999\n"),
        ],
    ),
    dict(
        title="矩阵中的最长递增路径",
        star="困难",
        tags=["矩阵", "动态规划"],
        time_limit=1,
        mem_limit=30000,
        desc=r"""给定一个 n 行 m 列的整数矩阵，找一条最长的严格递增路径。路径可以从任意一个格子开始，每一步可以向上、下、左、右移动到相邻格子，并且下一步的数字必须严格大于当前数字。

## 输入格式

第一行两个整数 n 和 m，1 <= n, m <= 20。
接下来 n 行，每行 m 个整数，表示矩阵元素，|元素| <= 10^9。

## 输出格式

输出一个整数，表示最长严格递增路径包含的格子数。

## 示例

```input
3 3
9 9 4
6 6 8
2 1 1
```

```output
4
```

## 提示

- 本题是 ACM 模式：提交完整程序（含 main），从标准输入读、向标准输出写。
- 严格递增可以保证路径不会绕圈，因此同一个格子不会被重复经过。""",
        sample_in="3 3\n9 9 4\n6 6 8\n2 1 1\n",
        sample_out="4\n",
        ref=r"""#include <bits/stdc++.h>
using namespace std;
int main() {
    ios::sync_with_stdio(false);
    cin.tie(0);
    int n, m;
    cin >> n >> m;
    vector<vector<long long> > a(n, vector<long long>(m));
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < m; ++j) cin >> a[i][j];
    vector<vector<int> > memo(n, vector<int>(m, -1));
    int dx[4] = {1, -1, 0, 0};
    int dy[4] = {0, 0, 1, -1};
    function<int(int, int)> dfs = [&](int x, int y) -> int {
        int &r = memo[x][y];
        if (r != -1) return r;
        r = 1;
        for (int d = 0; d < 4; ++d) {
            int nx = x + dx[d], ny = y + dy[d];
            if (nx >= 0 && nx < n && ny >= 0 && ny < m && a[nx][ny] > a[x][y]) {
                r = max(r, 1 + dfs(nx, ny));
            }
        }
        return r;
    };
    int ans = 0;
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < m; ++j) ans = max(ans, dfs(i, j));
    cout << ans << "\n";
    return 0;
}""",
        cases=[
            "3 3\n9 9 4\n6 6 8\n2 1 1\n",
            "1 1\n5\n",
            "2 2\n1 2\n3 4\n",
            "3 3\n1 1 1\n1 1 1\n1 1 1\n",
            ("20 20\n"
             "0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19\n"
             "20 21 22 23 24 25 26 27 28 29 30 31 32 33 34 35 36 37 38 39\n"
             "40 41 42 43 44 45 46 47 48 49 50 51 52 53 54 55 56 57 58 59\n"
             "60 61 62 63 64 65 66 67 68 69 70 71 72 73 74 75 76 77 78 79\n"
             "80 81 82 83 84 85 86 87 88 89 90 91 92 93 94 95 96 97 98 99\n"
             "100 101 102 103 104 105 106 107 108 109 110 111 112 113 114 115 116 117 118 119\n"
             "120 121 122 123 124 125 126 127 128 129 130 131 132 133 134 135 136 137 138 139\n"
             "140 141 142 143 144 145 146 147 148 149 150 151 152 153 154 155 156 157 158 159\n"
             "160 161 162 163 164 165 166 167 168 169 170 171 172 173 174 175 176 177 178 179\n"
             "180 181 182 183 184 185 186 187 188 189 190 191 192 193 194 195 196 197 198 199\n"
             "200 201 202 203 204 205 206 207 208 209 210 211 212 213 214 215 216 217 218 219\n"
             "220 221 222 223 224 225 226 227 228 229 230 231 232 233 234 235 236 237 238 239\n"
             "240 241 242 243 244 245 246 247 248 249 250 251 252 253 254 255 256 257 258 259\n"
             "260 261 262 263 264 265 266 267 268 269 270 271 272 273 274 275 276 277 278 279\n"
             "280 281 282 283 284 285 286 287 288 289 290 291 292 293 294 295 296 297 298 299\n"
             "300 301 302 303 304 305 306 307 308 309 310 311 312 313 314 315 316 317 318 319\n"
             "320 321 322 323 324 325 326 327 328 329 330 331 332 333 334 335 336 337 338 339\n"
             "340 341 342 343 344 345 346 347 348 349 350 351 352 353 354 355 356 357 358 359\n"
             "360 361 362 363 364 365 366 367 368 369 370 371 372 373 374 375 376 377 378 379\n"
             "380 381 382 383 384 385 386 387 388 389 390 391 392 393 394 395 396 397 398 399\n"),
        ],
    ),
]
