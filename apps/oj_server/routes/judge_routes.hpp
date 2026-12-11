#pragma once
#include "../../../libs/vendor/httplib.h"
#include <iostream>
#include <thread>
#include <chrono>
#include <jsoncpp/json/json.h>
#include "oj_control.hpp"
#include "user_control.hpp"
#include "admin_control.hpp"
#include "forum_control.hpp"
#include "route_common.hpp"

extern ns_user_control::UserControl user_ctrl;

namespace ns_routes
{
void RegisterJudgeRoutes(httplib::Server &svr, ns_control::Control &ctrl)
{
    using namespace httplib;
    using ns_user_control::UserControl;
    // 判断题目(测试用例+compile_and_run)——需要登录态
    svr.Post(R"(/judge/(\d+))", [&ctrl](const Request &req, Response &res)
             {
                 Json::Value user;
                 if (!user_ctrl.CheckToken(req.get_header_value("Cookie"), &user, false))
                 {
                     res.status = 401;
                     res.set_content(R"({"code":4001,"msg":"请先登录后再提交代码","data":null})",
                                     "application/json;charset=utf-8");
                     return;
                 }
                 std::string number = req.matches[1];
                 // sub 是 JWT 里的用户 id（登录时写入），用于把提交记录挂到人身上
                 uint64_t user_id = static_cast<uint64_t>(user["sub"].asInt64());
                 // 封禁必须立刻生效：JWT 两小时内都有效，只验签名等于封不住。
                 // 每次提交多查一次库（主键查询，代价远小于一次判题）。
                 ns_user_model::User u;
                 if (!user_ctrl.GetUserById(user_id, &u) || u.status != 0)
                 {
                     res.status = 403;
                     res.set_content(R"({"code":4003,"msg":"账号已被封禁，请联系管理员","data":null})",
                                     "application/json;charset=utf-8");
                     return;
                 }
                 // 未验证邮箱的账号不能提交（存量无邮箱账号与管理员豁免，见 CanSubmit）
                 if (!UserControl::CanSubmit(u))
                 {
                     res.status = 403;
                     res.set_content(R"({"code":4004,"msg":"请先完成邮箱验证后再提交代码","data":null})",
                                     "application/json;charset=utf-8");
                     return;
                 }
                 std::string result;
                 if (ctrl.AsyncJudgeEnabled())
                 {
                     // 队列满：必须让前端看到 429，而不是 200 + SE 让用户以为判题机坏了。
                     if (ctrl.JudgeAsync(user_id, number, req.body, &result) == 1)
                         res.status = 429;
                 }
                 else
                     ctrl.Judge(user_id, number, req.body, &result);
                 res.set_content(result, "application/json;charset=utf-8"); });

    // S11c：判题进度轮询（前端提交后拿它刷"判题中"）。公开，不要求登录：
    // 详情页本来就不登录也能看，这里没有多暴露任何东西。
    svr.Get(R"(/submission/(\d+)/status)", [&ctrl](const Request &req, Response &res)
            {
        std::string number = req.matches[1];
        std::string json;
        bool found = false;
        ctrl.SubmissionStatus(number, &json, &found);
        res.status = found ? 200 : 404;
        res.set_content(json, "application/json;charset=utf-8"); });
}
} // namespace ns_routes
