#pragma once
// 草稿接口（M4-4a / A1）：GET/POST/DELETE /api/draft/{题号}?language=cpp。
//
// 身份只认 HttpOnly Cookie 里的 JWT；语言走 query，请求体只携带代码正文。
// 路由层只做 HTTP 包装（方法、题号捕获、超大请求体拒绝），
// 鉴权/校验/限频/落库全部在 DraftControl，便于回归脚本直接打接口。
#include "../../../libs/vendor/httplib.h"
#include <string>
#include "draft_control.hpp"

namespace ns_routes
{
    void RegisterDraftRoutes(httplib::Server &svr, ns_draft_control::DraftControl &ctrl)
    {
        using namespace httplib;
        // 草稿是用户私有数据，任何代理/浏览器都不应缓存
        const char *kNoStore = "no-store";
        auto send = [](Response &res, int http_code, const std::string &json) {
            res.status = http_code;
            res.set_header("Cache-Control", "no-store");
            res.set_content(json, "application/json;charset=utf-8");
        };

        svr.Get(R"(/api/draft/(\d+))", [&ctrl, &send](const Request &req, Response &res) {
            std::string json;
            int code = 200;
            ctrl.GetDraft(req.get_header_value("Cookie"), req.matches[1].str(),
                          req.get_param_value("language"), &json, &code);
            send(res, code, json);
        });

        svr.Post(R"(/api/draft/(\d+))", [&ctrl, &send](const Request &req, Response &res) {
            // 限一个宽松的上限，防止超大请求体先把内存吃掉；
            // 真正的 64KB 草稿上限由 DraftControl 按"代码字节数"判断。
            if (req.body.size() > 128 * 1024)
            {
                send(res, 413, R"({"code":1002,"msg":"请求体过大","data":null})");
                return;
            }
            std::string json;
            int code = 200;
            ctrl.SaveDraft(req.get_header_value("Cookie"), req.matches[1].str(),
                           req.get_param_value("language"), req.body, &json, &code);
            send(res, code, json);
        });

        svr.Delete(R"(/api/draft/(\d+))", [&ctrl, &send](const Request &req, Response &res) {
            std::string json;
            int code = 200;
            ctrl.DeleteDraft(req.get_header_value("Cookie"), req.matches[1].str(),
                             req.get_param_value("language"), &json, &code);
            send(res, code, json);
        });
    }
} // namespace ns_routes
