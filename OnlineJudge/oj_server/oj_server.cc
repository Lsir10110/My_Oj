#include "../comm/httplib.h"
#include <iostream>
#include <signal.h>
#include <boost/algorithm/string.hpp>
#include "oj_control.hpp"
using namespace httplib;
using namespace ns_control;
Control *ctrl_ptr = nullptr;
void Recovery(int signal)
{
    ctrl_ptr->Recovery();
}
int main()
{
    signal(SIGQUIT, Recovery);
    Server svr;
    Control ctrl;
    ctrl_ptr = &ctrl;
    // 获取全部题目
    svr.set_base_dir("./wwwroot");
    svr.Get("/all_questions", [&ctrl](const Request &req, Response &res)
            { std::string html;
                ctrl.AllQuestions(&html);
                res.set_content(html, "text/html;charset=utf-8"); });
    // 根据获取指定题目
    svr.Get(R"(/question/(\d+))", [&ctrl](const Request &req, Response &res)
            {
        std::string number = req.matches[1];
        std::string html;
        ctrl.OneQuestion(number,&html);
        res.set_content(html,"text/html;charset=utf-8"); });
    // 判断题目(测试用例+compile_and_run)
    svr.Post(R"(/judge/(\d+))", [&ctrl](const Request &req, Response &res)
             {
                 std::string number = req.matches[1];
                 std::string result;
                 ctrl.Judge(number, req.body, &result);
                 res.set_content(result, "text/html;charset=utf-8");
                 // res.set_content("指定判题功能"+number,"text/plain;charset=utf-8");
             });
    std::string out;
    // ctrl.Judge("1",R"({"code" : "#include<iostream>\nint main(){\nstd::cout<<\"hello\"<<std::endl;}","input" : "","cpu_limit" : 1,"mem_limit" : 50000})",&out);
    svr.set_base_dir("./wwwroot");

    svr.listen("0.0.0.0", 8080);
    return 0;
}