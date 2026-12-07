#pragma once
// 发信重试队列（第 58 轮 C-1）
//
// 为什么单开一个小队列：SMTP 抖动/网络超时不应该让"注册/找回密码"直接失败，
// 也不该在请求线程里同步重试把页面卡住。业务层先同步发一次（大多数情况一次就成），
// 失败后把同一封信塞进队列，后台线程按 5s / 20s 退避重试，最多 3 次。
//
// 设计取舍：
//   - 只放内存：重启丢队列可以接受（验证码本身 10 分钟过期，用户可重新获取）；
//   - 同一个收件人只保留最新一封：新验证码会先 CancelPending()，避免旧码的邮件迟到；
//   - 单线程顺序发：发信量很小，不需要并发，也避免同时 fork 多个 curl。
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <atomic>
#include <cstddef>
#include <ctime>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include "mail_sender.hpp"

namespace ns_mail
{
    struct MailQueueStats
    {
        std::size_t pending = 0;
        unsigned long long sent = 0;
        unsigned long long retried = 0;
        unsigned long long failed = 0;
        // 最近一次"放弃发送"的现场，给管理端排查用（授权码不会出现在这里）
        std::string last_error;
        std::string last_error_to;
        std::string last_error_at;
    };

    class MailQueue
    {
    public:
        explicit MailQueue(MailSender *sender) : sender_(sender) {}
        ~MailQueue() { Stop(); }

        void Start()
        {
            bool expected = false;
            if (!running_.compare_exchange_strong(expected, true))
                return;
            worker_ = std::thread(&MailQueue::Loop, this);
        }

        void Stop()
        {
            if (!running_.exchange(false))
                return;
            {
                std::lock_guard<std::mutex> lock(mtx_);
            }
            cv_.notify_all();
            if (worker_.joinable())
                worker_.join();
        }

        // 加入（或替换同一收件人的）待发邮件
        void Enqueue(const std::string &to, const std::string &subject, const std::string &body)
        {
            {
                std::lock_guard<std::mutex> lock(mtx_);
                for (auto it = jobs_.begin(); it != jobs_.end();)
                {
                    if (it->to == to)
                        it = jobs_.erase(it);
                    else
                        ++it;
                }
                Job j;
                j.to = to;
                j.subject = subject;
                j.body = body;
                j.next = std::chrono::steady_clock::now();
                jobs_.push_back(j);
            }
            cv_.notify_all();
        }

        // 作废某个收件人的待发邮件：用户重新获取验证码时调用，避免旧码邮件迟到
        void CancelPending(const std::string &to)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            for (auto it = jobs_.begin(); it != jobs_.end();)
            {
                if (it->to == to)
                    it = jobs_.erase(it);
                else
                    ++it;
            }
        }

        MailQueueStats Stats()
        {
            std::lock_guard<std::mutex> lock(mtx_);
            MailQueueStats s;
            s.pending = jobs_.size();
            s.sent = sent_;
            s.retried = retried_;
            s.failed = failed_;
            s.last_error = last_error_;
            s.last_error_to = last_error_to_;
            s.last_error_at = last_error_at_;
            return s;
        }

    private:
        struct Job
        {
            std::string to;
            std::string subject;
            std::string body;
            int attempts = 0; // 已经失败过的次数
            std::chrono::steady_clock::time_point next;
        };

        void Loop()
        {
            while (running_)
            {
                Job job;
                bool has = false;
                {
                    std::unique_lock<std::mutex> lock(mtx_);
                    while (running_ && jobs_.empty())
                        cv_.wait_for(lock, std::chrono::seconds(1));
                    if (!running_)
                        break;
                    auto now = std::chrono::steady_clock::now();
                    auto it = std::min_element(jobs_.begin(), jobs_.end(),
                                               [](const Job &a, const Job &b) { return a.next < b.next; });
                    if (it == jobs_.end())
                        continue;
                    if (it->next > now)
                    {
                        cv_.wait_until(lock, it->next);
                        continue;
                    }
                    job = *it;
                    jobs_.erase(it);
                    has = true;
                }
                if (!has)
                    continue;

                std::string err;
                const bool ok = (sender_ != nullptr) && sender_->Send(job.to, job.subject, job.body, &err);
                std::lock_guard<std::mutex> lock(mtx_);
                if (ok)
                {
                    sent_++;
                    if (job.attempts > 0)
                        retried_++;
                    continue;
                }
                job.attempts++;
                if (job.attempts >= 3)
                {
                    failed_++;
                    last_error_ = err;
                    last_error_to_ = job.to;
                    last_error_at_ = NowString();
                    LOG(ERROR) << "[MAIL][queue] 放弃发送 to=" << job.to << " err=" << err << "\n";
                    continue;
                }
                // 第 1 次失败等 5 秒，第 2 次等 20 秒；总量很小，不引入更复杂的调度
                const int delay_sec = (job.attempts == 1) ? 5 : 20;
                job.next = std::chrono::steady_clock::now() + std::chrono::seconds(delay_sec);
                LOG(WARNING) << "[MAIL][queue] 发送失败，将重试(" << job.attempts << "/3) to="
                             << job.to << " err=" << err << "\n";
                jobs_.push_back(job);
            }
        }

        static std::string NowString()
        {
            std::time_t t = std::time(nullptr);
            std::tm tmv;
            localtime_r(&t, &tmv);
            char buf[32] = {0};
            std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tmv);
            return std::string(buf);
        }

        MailSender *sender_;
        std::mutex mtx_;
        std::condition_variable cv_;
        std::deque<Job> jobs_;
        std::thread worker_;
        std::atomic<bool> running_{false};
        unsigned long long sent_ = 0;
        unsigned long long retried_ = 0;
        unsigned long long failed_ = 0;
        std::string last_error_;
        std::string last_error_to_;
        std::string last_error_at_;
    };
} // namespace ns_mail
