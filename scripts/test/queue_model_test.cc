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
#include "judge_event_model.hpp"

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
    ns_judge_event_model::JudgeEventModel event_model;

    // 0) 清掉上次跑剩下的临时记录（先删引用提交的事件）
    std::string clean = mysql_cmd() + " -N -B -e \"DELETE FROM judge_event WHERE submission_id IN (SELECT id FROM submission WHERE question_number='TESTQ'); DELETE FROM submission WHERE question_number='TESTQ'\" 2>/dev/null";
    system(clean.c_str());

    // 1) 插入一条 pending
    Submission s;
    s.user_id = 0;
    s.question_number = "TESTQ";
    s.mode = "func";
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
    if (model.GetById(id, &got) && got.state == "pending" && got.mode == "func")
        ok("GetById 读回 state=pending、mode=func");
    else
        bad("GetById 的 state/mode 不对：" + got.state + "/" + got.mode);

    // 把排队起点挪到 2 秒前，这样 Claim 能算出正的真实等待（不依赖 sleep）
    std::string delay = mysql_cmd() + " -N -B -e \"SET time_zone='+08:00'; UPDATE submission SET enqueued_at=NOW()-INTERVAL 2 SECOND WHERE id=" +
                        std::to_string(id) + "\" 2>/dev/null";
    system(delay.c_str());

    // 3) 认领：应该抢到这一条，并变成 judging
    Submission claimed;
    bool claimed_ok = false;
    for (int i = 0; i < 50 && !claimed_ok; i++) // 队列里可能有别人正在处理的记录，多试几次
    {
        if (model.ClaimPending(&claimed) && claimed.id == static_cast<uint64_t>(id))
            claimed_ok = true;
    }
    if (claimed_ok && claimed.state == "judging" && claimed.queue_wait_ms >= 1000 && claimed.enqueued_at.empty())
        ok("ClaimPending 认领到本记录、置为 judging 并累计等待（" + std::to_string(claimed.queue_wait_ms) + "ms）");
    else
        bad("ClaimPending 结果不对（id=" + std::to_string(claimed.id) + " state=" + claimed.state +
            " wait=" + std::to_string(claimed.queue_wait_ms) + " enqueued=" + claimed.enqueued_at + "）");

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

    // 5) 回填结果（同时验证 D3 的编译/墙钟耗时与模式快照）
    if (model.Finish(id, "AC", 0, "reason-ok", "hello\n", "", 12, 3400, false, -1, 7, 9, "func"))
        ok("Finish 回填成功");
    else
        bad("Finish 回填失败");
    Submission fin;
    if (model.GetById(id, &fin) && fin.state == "done" && fin.verdict == "AC" &&
        fin.stdout_text == "hello\n" && fin.time_ms == 12 && fin.memory_kb == 3400 &&
        fin.compile_time_ms == 7 && fin.run_wall_ms == 9 && fin.mode == "func")
        ok("回填后 state=done、verdict/输出/耗时内存/编译/墙钟/mode 都对");
    else
        bad("回填后的内容不对：state=" + fin.state + " verdict=" + fin.verdict +
            " stdout=" + fin.stdout_text + " time=" + std::to_string(fin.time_ms) +
            " compile=" + std::to_string(fin.compile_time_ms) +
            " wall=" + std::to_string(fin.run_wall_ms) + " mode=" + fin.mode);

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
    if (reset >= 1 && model.GetById(id2, &after) && after.state == "pending" &&
        after.requeue_count == 1)
        ok("ResetStale 把卡住的 judging 放回 pending 并累计重排（重置 " + std::to_string(reset) + " 条）");
    else
        bad("ResetStale 没有生效：reset=" + std::to_string(reset) + " state=" + after.state +
            " requeue=" + std::to_string(after.requeue_count));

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
    if (requeued && got5 && attempt_now == 2 && c5.requeue_count == 1)
        ok("Requeue 后重新认领，judge_attempt 变为 2、requeue_count=1");
    else
        bad("Requeue 后重新认领失败：requeued=" + std::to_string(requeued) +
            " attempt=" + std::to_string(attempt_now) +
            " requeue=" + std::to_string(c5.requeue_count));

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

    // 9) 重判：清零本轮计时/重排，保留 mode 与 judge_attempt
    Submission rej;
    rej.user_id = 0;
    rej.question_number = "TESTQ";
    rej.mode = "acm";
    rej.state = "pending";
    long long id5 = model.Insert(rej);
    Submission c6;
    bool got6 = false;
    for (int i = 0; i < 50 && !got6; i++)
        if (model.ClaimPending(&c6) && c6.id == static_cast<uint64_t>(id5))
            got6 = true;
    bool rej_done = got6 && model.Finish(id5, "AC", 0, "ok", "", "", 5, 6, false, 1, 11, 12, "acm");
    std::string old_v, why5;
    int rejudged = rej_done ? model.RejudgeOne(id5, &old_v, &why5) : -1;
    Submission after_rej;
    if (rejudged == 1 && old_v == "AC" && model.GetById(id5, &after_rej) &&
        after_rej.state == "pending" && after_rej.queue_wait_ms == 0 &&
        after_rej.compile_time_ms == 0 && after_rej.run_wall_ms == 0 &&
        after_rej.requeue_count == 0 && after_rej.judge_attempt == 1 &&
        !after_rej.enqueued_at.empty() && after_rej.mode == "acm")
        ok("RejudgeOne 清零等待/编译/墙钟/重排，保留 mode 与 judge_attempt");
    else
        bad("RejudgeOne 状态不对：rejudged=" + std::to_string(rejudged) +
            " state=" + after_rej.state + " wait=" + std::to_string(after_rej.queue_wait_ms) +
            " compile=" + std::to_string(after_rej.compile_time_ms) +
            " wall=" + std::to_string(after_rej.run_wall_ms) +
            " requeue=" + std::to_string(after_rej.requeue_count) +
            " attempt=" + std::to_string(after_rej.judge_attempt) + " mode=" + after_rej.mode);

    // 10) JudgeEventModel：写失败事件、计数、最近失败、按天清理
    int before_ev = -1;
    bool cnt_ok = event_model.CountSince(3600, "backend_fail", &before_ev);
    bool ins_ok = event_model.Insert(static_cast<uint64_t>(id5), 1, "backend_fail",
                                     "127.0.0.1:65000", "busy", "单元测试事件");
    int after_ev = -1;
    event_model.CountSince(3600, "backend_fail", &after_ev);
    std::vector<ns_judge_event_model::JudgeEvent> evs;
    bool recent_ok = event_model.RecentFailures(5, &evs);
    bool found_ev = false;
    for (size_t i = 0; i < evs.size(); i++)
        if (evs[i].submission_id == static_cast<uint64_t>(id5) &&
            evs[i].machine == "127.0.0.1:65000" && evs[i].code == "busy")
            found_ev = true;
    if (cnt_ok && ins_ok && after_ev == before_ev + 1 && recent_ok && found_ev)
        ok("JudgeEventModel 写入、CountSince、RecentFailures 正常");
    else
        bad("JudgeEventModel 读写出错：count=" + std::to_string(before_ev) + "->" +
            std::to_string(after_ev) + " insert=" + std::to_string(ins_ok) + " found=" + std::to_string(found_ev));

    event_model.Insert(0, 0, "backend_fail", "old", "old", "old-event-d3a");
    std::string age = mysql_cmd() + " -N -B -e \"SET time_zone='+08:00'; UPDATE judge_event SET create_time=NOW()-INTERVAL 30 DAY WHERE detail='old-event-d3a'\" 2>/dev/null";
    system(age.c_str());
    int deleted = event_model.DeleteBefore(14);
    std::vector<ns_judge_event_model::JudgeEvent> recent_after;
    event_model.Recent(200, &recent_after, "backend_fail");
    bool old_gone = true;
    for (size_t i = 0; i < recent_after.size(); i++)
        if (recent_after[i].detail == "old-event-d3a")
            old_gone = false;
    if (deleted >= 1 && old_gone)
        ok("JudgeEventModel.DeleteBefore(14) 清理过期事件");
    else
        bad("JudgeEventModel.DeleteBefore 未清理：deleted=" + std::to_string(deleted) +
            " old_gone=" + std::to_string(old_gone));

    // 收尾：删掉临时记录与事件（先删事件再删提交）
    std::string clean2 = mysql_cmd() + " -N -B -e \"DELETE FROM judge_event WHERE submission_id IN (SELECT id FROM submission WHERE question_number='TESTQ') OR machine='127.0.0.1:65000'; DELETE FROM submission WHERE question_number='TESTQ'\" 2>/dev/null";
    system(clean2.c_str());

    printf("============================================================\n");
    printf("  PASS=%d  FAIL=%d\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
