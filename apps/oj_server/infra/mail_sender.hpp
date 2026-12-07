#pragma once
// 发信通道（第 47 轮 E1）
//
// 设计：业务层只调 MailSender::Send()，不关心怎么发。
//   后端 1：log  —— 把邮件写到日志（开发/测试用，不需要任何 SMTP 配置）
//   后端 2：curl —— 调 `curl --config <临时配置> --upload-file <临时邮件>`，走 smtps://
// 配置来源（优先级从高到低）：环境变量 > conf/mail.conf > 内置默认。
//   OJ_MAIL_BACKEND=log|curl
//   OJ_SMTP_URL=smtps://smtp.example.com:465
//   OJ_SMTP_USER / OJ_SMTP_PASS
//   OJ_MAIL_FROM=no-reply@example.com
//   OJ_BASE_URL=https://oj.example.com   （拼验证链接用，反代后不要信 Host 头）
#include <string>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include "../../../libs/common/Log.hpp"

namespace ns_mail
{
    using namespace ns_log;

    struct MailConfig
    {
        std::string backend = "log";             // log | curl
        std::string url;                         // smtps://host:465
        std::string user;
        std::string pass;
        std::string from = "no-reply@localhost";
        std::string base_url = "http://127.0.0.1:8080";
    };

    class MailSender
    {
    public:
        MailSender() { Load(); }

        const MailConfig &Config() const { return cfg_; }

        // 发一封纯文本邮件。失败返回 false 并填 err（业务层按"不影响注册主流程"处理）
        bool Send(const std::string &to, const std::string &subject,
                  const std::string &body, std::string *err)
        {
            const std::string msg = BuildMessage(cfg_.from, to, subject, body);
            if (cfg_.backend == "curl")
                return SendCurl(to, msg, err);
            return SendLog(to, subject, body, err);
        }

    private:
        MailConfig cfg_;

        void Load()
        {
            // 1) 配置文件（相对进程启动目录；服务由 systemd 拉起时 WorkingDirectory 就是 oj_server/）
            std::ifstream in("conf/mail.conf");
            std::string line;
            while (std::getline(in, line))
            {
                if (!line.empty() && line.back() == '\r')
                    line.pop_back();
                if (line.empty() || line[0] == '#')
                    continue;
                size_t eq = line.find('=');
                if (eq == std::string::npos)
                    continue;
                Apply(Trim(line.substr(0, eq)), Trim(line.substr(eq + 1)));
            }
            // 2) 环境变量覆盖
            ApplyEnv("OJ_MAIL_BACKEND", "backend");
            ApplyEnv("OJ_SMTP_URL", "url");
            ApplyEnv("OJ_SMTP_USER", "user");
            ApplyEnv("OJ_SMTP_PASS", "pass");
            ApplyEnv("OJ_MAIL_FROM", "from");
            ApplyEnv("OJ_BASE_URL", "base_url");

            if (cfg_.backend != "log" && cfg_.backend != "curl")
                cfg_.backend = "log"; // 配错就退回 log，绝不因为配置笔误把注册打挂
        }

        void ApplyEnv(const char *name, const std::string &key)
        {
            const char *v = getenv(name);
            if (v != nullptr && *v != '\0')
                Apply(key, Trim(v));
        }

        void Apply(const std::string &key, const std::string &val)
        {
            if (key == "backend") cfg_.backend = val;
            else if (key == "url") cfg_.url = val;
            else if (key == "user") cfg_.user = val;
            else if (key == "pass") cfg_.pass = val;
            else if (key == "from") cfg_.from = val;
            else if (key == "base_url") cfg_.base_url = val;
        }

        bool SendLog(const std::string &to, const std::string &subject,
                     const std::string &body, std::string *err)
        {
            (void)err;
            // 只写日志：测试脚本从 /tmp/oj.log 里 grep 链接就能端到端验证。
            // 正文里的换行转义成 \\n，保证一封邮件只占一行（否则链接会落在下一行，grep 取不到）。
            std::string one_line;
            one_line.reserve(body.size() + 16);
            for (char c : body)
            {
                if (c == '\n')
                    one_line += "\\n";
                else if (c == '\r')
                    one_line += "\\r";
                else
                    one_line += c;
            }
            LOG(INFO) << "[MAIL][log] to=" << to << " subject=" << subject
                      << " body=" << one_line << "\n";
            return true;
        }

        bool SendCurl(const std::string &to, const std::string &msg, std::string *err)
        {
            if (cfg_.url.empty())
            {
                *err = "未配置 SMTP 地址（OJ_SMTP_URL / conf/mail.conf 的 url）";
                return false;
            }
            char msg_path[] = "/tmp/oj_mail_XXXXXX";
            int mfd = mkstemp(msg_path);
            if (mfd < 0)
            {
                *err = "创建临时邮件文件失败";
                return false;
            }
            {
                std::string data = msg;
                ssize_t off = 0;
                while (off < (ssize_t)data.size())
                {
                    ssize_t n = write(mfd, data.data() + off, data.size() - off);
                    if (n <= 0)
                        break;
                    off += n;
                }
            }
            close(mfd);

            char cfg_path[] = "/tmp/oj_mailcfg_XXXXXX";
            int cfd = mkstemp(cfg_path);
            if (cfd < 0)
            {
                unlink(msg_path);
                *err = "创建临时配置失败";
                return false;
            }
            std::string conf;
            conf += "url = \"" + EscapeCfg(cfg_.url) + "\"\n";
            conf += "mail-from = \"" + EscapeCfg(cfg_.from) + "\"\n";
            conf += "mail-rcpt = \"" + EscapeCfg(to) + "\"\n";
            conf += "upload-file = \"" + EscapeCfg(msg_path) + "\"\n";
            conf += "silent\nshow-error\nmax-time = 10\n";
            if (!cfg_.user.empty())
            {
                conf += "user = \"" + EscapeCfg(cfg_.user + ":" + cfg_.pass) + "\"\n";
                // QQ/网易等只接受 AUTH LOGIN，curl 默认先试 PLAIN 会被判 Login denied
                conf += "login-options = \"AUTH=LOGIN\"\n";
            }
            write(cfd, conf.data(), conf.size());
            close(cfd);
            chmod(cfg_path, 0600);

            pid_t pid = fork();
            if (pid < 0)
            {
                unlink(msg_path);
                unlink(cfg_path);
                *err = "fork 失败";
                return false;
            }
            if (pid == 0)
            {
                execlp("curl", "curl", "--config", cfg_path, (char *)nullptr);
                _exit(127);
            }
            int status = 0;
            waitpid(pid, &status, 0);
            unlink(msg_path);
            unlink(cfg_path);
            if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
            {
                *err = "curl 发送失败（退出码 " + std::to_string(WEXITSTATUS(status)) + "）";
                return false;
            }
            // 调试开关：OJ_MAIL_ECHO=1 时把正文也打进日志（默认关，只在联调 SMTP 时临时开）
            const char *echo = getenv("OJ_MAIL_ECHO");
            if (echo != nullptr && std::string(echo) == "1")
            {
                std::string one = msg;
                std::string esc;
                for (char c : one)
                    esc += (c == '\n') ? std::string("\\n") : std::string(1, c);
                LOG(INFO) << "[MAIL][echo] to=" << to << " body=" << esc << "\n";
            }
            return true;
        }

        // curl 配置里的双引号转义（配置来自本地文件/环境变量，仍按最小信任处理）
        static std::string EscapeCfg(const std::string &s)
        {
            std::string out;
            for (char c : s)
            {
                if (c == '"' || c == '\\')
                    out += '\\';
                out += c;
            }
            return out;
        }

        static std::string BuildMessage(const std::string &from, const std::string &to,
                                        const std::string &subject, const std::string &body)
        {
            std::string m;
            m += "From: " + from + "\r\n";
            m += "To: " + to + "\r\n";
            m += "Subject: =?UTF-8?B?" + Base64(subject) + "?=\r\n";
            m += "MIME-Version: 1.0\r\n";
            m += "Content-Type: text/plain; charset=UTF-8\r\n";
            m += "Content-Transfer-Encoding: 8bit\r\n";
            m += "\r\n";
            m += body;
            return m;
        }

        static std::string Base64(const std::string &in)
        {
            static const char *tbl =
                "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
            std::string out;
            int val = 0, bits = -6;
            for (unsigned char c : in)
            {
                val = (val << 8) + c;
                bits += 8;
                while (bits >= 0)
                {
                    out += tbl[(val >> bits) & 0x3F];
                    bits -= 6;
                }
            }
            if (bits > -6)
                out += tbl[((val << 8) >> (bits + 8)) & 0x3F];
            while (out.size() % 4 != 0)
                out += '=';
            return out;
        }

        static std::string Trim(const std::string &s)
        {
            size_t b = s.find_first_not_of(" \t\r\n");
            if (b == std::string::npos)
                return "";
            size_t e = s.find_last_not_of(" \t\r\n");
            return s.substr(b, e - b + 1);
        }
    };
}
