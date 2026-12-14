// S11a 数据层单元测试：直接测 SubmissionModel 的队列方法，不经过 HTTP。
//
// 编译（在 oj_server/ 目录下）：
//   g++ -std=c++11 -I. -Iinfra -Imodel -I../../libs/common -o ../test/queue_model_test ../test/queue_model_test.cc \
//       -lmysqlclient -lpthread
// 运行：
//   ./test/queue_model_test
//
// 会往 l_oj.submission 里插入 user_id=0、question_number='TESTQ' 的临时记录，跑完自己删掉。
#include "submission_model.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>

// 数据库连接参数：与 oj_server 一样优先读 OJ_DB_* 环境变量，未设置时回退开发默认值。
static std::string env_or(const char *key, const char *fallback)
{
    const char *v = std::getenv(key);
    return (v != nullptr && *v != '\0') ? std::string(v) : std::string(fallback);
}
static std::string mysql_cmd()
{
    return "mysql -h '" + env_or("OJ_DB_HOST", "127.0.0.1") +
           "' -P '" + env_or("OJ_DB_PORT", "3306") +
           "' -u '" + env_or("OJ_DB_USER", "oj") +
           "' -p'" + env_or("OJ_DB_PASS", "oj123456") +
           "' '" + env_or("OJ_DB_NAME", "l_oj") + "'";
}

static int g_pass = 0, g_fail = 0;
static void ok(const std::string &m) { printf("  [PASS] %s\n", m.c_str()); ++g_pass; }
static void bad(const std::string &m) { printf("  [FAIL] %s\n", m.c_str()); ++g_fail; }

int main()
{
    using ns_submission_model::Submission;
    ns_submission_model::SubmissionModel model;

    // 0) 清掉上次跑剩下的临时记录
    std::string clean = mysql_cmd() + " -N -B -e \"DELETE FROM submission WHERE question_number='TESTQ'\" 2>/dev/null";
    system(clean.c_str());

    // 1) 插入一条 pending
    Submission s;
    s.user_id = 0;
    s.question_number = "TESTQ";
    s.verdict = "";
    s.status = 0;
    s.cpu_limit = 1;
    s.mem_limit = 30000;
    s.code = "int main(){return 0;}";
    s.state = "pending";
    long long id = model.Insert(s);
    if (id > 0)
        ok("插入 pending 记录 id=" + std::to_string(id));
    else
    {
        bad("插入 pending 记录失败");
        return 1;
    }

    // 2) 详情里能读到 state=pending
    Submission got;
    if (model.GetById(id, &got) && got.state == "pending")
        ok("GetById 读回 state=pending");
    else
        bad("GetById 的 state 不是 pending：" + got.state);

    // 3) 认领：应该抢到这一条，并变成 judging
    Submission claimed;
    bool claimed_ok = false;
    for (int i = 0; i < 50 && !claimed_ok; i++) // 队列里可能有别人正在处理的记录，多试几次
    {
        if (model.ClaimPending(&claimed) && claimed.id == static_cast<uint64_t>(id))
            claimed_ok = true;
    }
    if (claimed_ok && claimed.state == "judging")
        ok("ClaimPending 认领到本记录并置为 judging");
    else
        bad("ClaimPending 没有认领到本记录（id=" + std::to_string(claimed.id) + " state=" + claimed.state + "）");

    // 4) 同一条不能被二次认领
    Submission again;
    bool stolen = false;
    for (int i = 0; i < 50; i++)
    {
        if (!model.ClaimPending(&again))
            break;
        if (again.id == static_cast<uint64_t>(id))
            stolen = true;
    }
    if (!stolen)
        ok("同一条记录不会被二次认领");
    else
        bad("同一条记录被认领了两次");

    // 5) 回填结果
    if (model.Finish(id, "AC", 0, "reason-ok", "hello\n", "", 12, 3400, false))
        ok("Finish 回填成功");
    else
        bad("Finish 回填失败");
    Submission fin;
    if (model.GetById(id, &fin) && fin.state == "done" && fin.verdict == "AC" &&
        fin.stdout_text == "hello\n" && fin.time_ms == 12 && fin.memory_kb == 3400)
        ok("回填后 state=done、verdict/输出/耗时内存都对");
    else
        bad("回填后的内容不对：state=" + fin.state + " verdict=" + fin.verdict +
            " stdout=" + fin.stdout_text + " time=" + std::to_string(fin.time_ms));

    // 6) 卡住的 judging 能被重置回 pending
    Submission stuck;
    stuck.user_id = 0;
    stuck.question_number = "TESTQ";
    stuck.state = "pending";
    long long id2 = model.Insert(stuck);
    Submission c2;
    bool got2 = false;
    for (int i = 0; i < 50 && !got2; i++)
        if (model.ClaimPending(&c2) && c2.id == static_cast<uint64_t>(id2))
            got2 = true;
    // 把 judge_time 改成 10 分钟前，模拟 worker 崩了
    // 注意：应用的连接把会话时区设成了 +08:00，这里也要对齐，否则“10 分钟前”会变成 8 小时前
    std::string sql = mysql_cmd() + " -e \"SET time_zone='+08:00'; UPDATE submission SET judge_time=NOW()-INTERVAL 600 SECOND WHERE id=" +
                      std::to_string(id2) + "\" 2>/dev/null";
    system(sql.c_str());
    int reset = model.ResetStale(120);
    Submission after;
    if (reset >= 1 && model.GetById(id2, &after) && after.state == "pending")
        ok("ResetStale 把卡住的 judging 放回 pending（重置 " + std::to_string(reset) + " 条）");
    else
        bad("ResetStale 没有生效：reset=" + std::to_string(reset) + " state=" + after.state);

    // 7) 干净记录不会被误重置
    Submission fresh;
    fresh.user_id = 0;
    fresh.question_number = "TESTQ";
    fresh.state = "pending";
    long long id3 = model.Insert(fresh);
    Submission c3;
    bool got3 = false;
    for (int i = 0; i < 50 && !got3; i++)
        if (model.ClaimPending(&c3) && c3.id == static_cast<uint64_t>(id3))
            got3 = true;
    int reset2 = model.ResetStale(120);
    Submission still;
    if (model.GetById(id3, &still) && still.state == "judging")
        ok("刚开始判的记录不会被 ResetStale 误伤（本次重置 " + std::to_string(reset2) + " 条）");
    else
        bad("刚开始判的记录被误重置了：state=" + still.state);

    // 8) 旧 judge_attempt 的回填必须被拒绝，不能覆盖后来认领的结果（F3）
    Submission race;
    race.user_id = 0;
    race.question_number = "TESTQ";
    race.state = "pending";
    long long id4 = model.Insert(race);
    Submission c4;
    bool got4 = false;
    for (int i = 0; i < 50 && !got4; i++)
        if (model.ClaimPending(&c4) && c4.id == static_cast<uint64_t>(id4))
            got4 = true;
    std::string why4;
    bool requeued = got4 && model.Requeue(id4, 1, &why4);
    Submission c5;
    bool got5 = false;
    if (requeued)
        for (int i = 0; i < 50 && !got5; i++)
            if (model.ClaimPending(&c5) && c5.id == static_cast<uint64_t>(id4))
                got5 = true;
    int attempt_now = c5.judge_attempt;
    if (requeued && got5 && attempt_now == 2)
        ok("Requeue 后重新认领，judge_attempt 变为 2");
    else
        bad("Requeue 后重新认领失败：requeued=" + std::to_string(requeued) +
            " attempt=" + std::to_string(attempt_now));

    bool stale_rejected = !model.Finish(id4, "WA", 1, "stale-result", "", "", 0, 0, false, 1);
    Submission during;
    if (stale_rejected && model.GetById(id4, &during) && during.state == "judging" &&
        during.verdict != "WA" && during.judge_attempt == 2)
        ok("旧 judge_attempt=1 的回填被拒绝，不会覆盖新认领");
    else
        bad("旧 judge_attempt 回填没有被拒绝：state=" + during.state +
            " verdict=" + during.verdict + " attempt=" + std::to_string(during.judge_attempt));

    if (model.Finish(id4, "AC", 0, "fresh-result", "ok\n", "", 1, 2, false, 2))
    {
        Submission done4;
        if (model.GetById(id4, &done4) && done4.state == "done" && done4.verdict == "AC" &&
            done4.judge_attempt == 2)
            ok("新 judge_attempt=2 的回填成功，最终结论正确");
        else
            bad("新回填结果不对：state=" + done4.state + " verdict=" + done4.verdict);
    }
    else
        bad("新 judge_attempt=2 的回填失败");

    // 收尾：删掉临时记录
    std::string clean2 = mysql_cmd() + " -N -B -e \"DELETE FROM submission WHERE question_number='TESTQ'\" 2>/dev/null";
    system(clean2.c_str());

    printf("============================================================\n");
    printf("  PASS=%d  FAIL=%d\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
