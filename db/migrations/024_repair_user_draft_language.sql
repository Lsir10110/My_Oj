-- 024: 修复迁移 023 给旧草稿统一回填 cpp 造成的语言错标。
--
-- A1 之前每道题只有一份草稿（没有语言维度）。旧版页面切换语言时，可能把通用
-- Python 模板或用户写的 Python 代码存进这份草稿；迁移 023 又把它统一标成了 cpp，
-- 于是 C++ 编辑器会读到 Python 内容。这里只修复 A1（023）账本之前创建的 cpp 行：
--   1) 删除内容恰好是通用 Python 模板的占位草稿（删除不丢真实内容）；
--   2) 将其余明显是 Python 的旧 cpp 草稿移回 python3；已有 python3 时保留较新内容。
-- 023 之后写入的草稿语言由接口明确指定，不做猜测。
SET @a1_applied := (
    SELECT applied_at FROM schema_migration
    WHERE name = '023_add_user_draft_language'
    LIMIT 1
);

START TRANSACTION;

-- 1) 通用 Python 占位模板：cpp 下必然是旧版切换语言留下的；python3 下与种子相同，删除也不丢内容。
DELETE FROM user_draft
WHERE code = '# 从标准输入读取，把答案写到标准输出
import sys


def main():
    data = sys.stdin.read().split()
    # TODO: 在这里写你的解法


if __name__ == "__main__":
    main()
'
   OR code = '# 从标准输入读取，把答案写到标准输出
import sys


def main():
    data = sys.stdin.read().split()
    # TODO: 在这里写你的解法

if __name__ == "__main__":
    main()
';

-- 2) 明显是 Python 的旧 cpp 草稿，且目标 python3 尚无草稿：直接改语言。
UPDATE user_draft AS d
LEFT JOIN user_draft AS p
       ON p.user_id = d.user_id
      AND p.question_number = d.question_number
      AND p.language = 'python3'
SET d.language = 'python3'
WHERE d.language = 'cpp'
  AND @a1_applied IS NOT NULL
  AND d.created_at < @a1_applied
  AND d.code NOT LIKE '%#include%'
  AND d.code NOT LIKE '%using namespace%'
  AND d.code NOT LIKE '%int main%'
  AND (d.code LIKE '%import %' OR d.code LIKE '%from %' OR d.code LIKE '%def %')
  AND p.user_id IS NULL;

-- 3) 有 python3 冲突时：较新的旧 cpp 内容覆盖 python3，再删除旧 cpp 行；较旧则直接删除旧 cpp 行。
UPDATE user_draft AS d
JOIN user_draft AS p
  ON p.user_id = d.user_id
 AND p.question_number = d.question_number
 AND p.language = 'python3'
SET p.code = d.code,
    p.updated_at = d.updated_at
WHERE d.language = 'cpp'
  AND @a1_applied IS NOT NULL
  AND d.created_at < @a1_applied
  AND d.code NOT LIKE '%#include%'
  AND d.code NOT LIKE '%using namespace%'
  AND d.code NOT LIKE '%int main%'
  AND (d.code LIKE '%import %' OR d.code LIKE '%from %' OR d.code LIKE '%def %')
  AND d.updated_at > p.updated_at;

DELETE d
FROM user_draft AS d
JOIN user_draft AS p
  ON p.user_id = d.user_id
 AND p.question_number = d.question_number
 AND p.language = 'python3'
WHERE d.language = 'cpp'
  AND @a1_applied IS NOT NULL
  AND d.created_at < @a1_applied
  AND d.code NOT LIKE '%#include%'
  AND d.code NOT LIKE '%using namespace%'
  AND d.code NOT LIKE '%int main%'
  AND (d.code LIKE '%import %' OR d.code LIKE '%from %' OR d.code LIKE '%def %');

COMMIT;
