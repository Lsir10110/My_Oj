#include "compile_run.hpp"
#include "../comm/httplib.h"
using namespace compile_run;
using namespace httplib;
void USAGE(std::string proc)
{
    std::cerr << "Usage:" << "\n\t" << proc << " prot" << std::endl;
}
int main(int argc, char *argv[])
{
    if(argc != 2)
    {
        USAGE(argv[0]);
        return 1;
    }
    Server svr;
    svr.Get("/hello", [](const Request &req, Response &res)
            { res.set_content("hello , 你好", "text/plain;charset=utf-8"); });
    svr.Post("/compile_and_run", [](const Request &req, Response &res)
             {
        std::string req_json = req.body;
        std::string res_json;
        if(!req_json.empty()){
        CompileAndRun::Start(req_json, &res_json);
        res.set_content(res_json,"application/json;charset=utf-8");
 } });
    // 批量接口：编译一次，按顺序跑 N 组输入。ACM 判题用它，省掉 N-1 次重复编译。
    svr.Post("/compile_and_run_batch", [](const Request &req, Response &res)
             {
        std::string req_json = req.body;
        std::string res_json;
        if(!req_json.empty()){
        CompileAndRun::StartBatch(req_json, &res_json);
        res.set_content(res_json,"application/json;charset=utf-8");
 } });
    svr.listen("0.0.0.0", atoi(argv[1]));
}