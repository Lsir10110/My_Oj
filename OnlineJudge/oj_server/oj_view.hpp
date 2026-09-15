#pragma once
#include <iostream>
#include <ctemplate/template.h>
#include <vector>
#include "oj_model.hpp"

namespace ns_view
{
    const std::string template_path = "./templatehtml/";
    using namespace ns_model;
    class View
    {
    public:
        View()
        {
        }
        ~View()
        {
        }
        void AllExpandHtml(const std::vector<Question> &all, std::string *html)
        {
            std::string src_html = template_path + "all_questions.html";
            ctemplate::TemplateDictionary root("all_questions");
            for (auto &q : all)
            {
                ctemplate::TemplateDictionary *sub = root.AddSectionDictionary("question_list");
                sub->SetValue("number", q.number);
                sub->SetValue("title", q.title);
                sub->SetValue("star", q.star);
            }
            // 获取渲染的html
            ctemplate::Template *tpl = ctemplate::Template::GetTemplate(src_html, ctemplate::DO_NOT_STRIP);

            // 开始完成渲染功能
            tpl->Expand(html, &root);
        }
        void OneExpandHtml(const Question &q, std::string *html)
        {
            std::string src_html = template_path + "one_question.html";
            ctemplate::TemplateDictionary root("one_question");
            root.SetValue("number", q.number);
            root.SetValue("title", q.title);
            root.SetValue("star", q.star);
            root.SetValue("desc", q.desc);
            root.SetValue("pre_code", q.hander);
            ctemplate::Template *tpl = ctemplate::Template::GetTemplate(src_html, ctemplate::DO_NOT_STRIP);
            tpl->Expand(html, &root);
        }
    };
}