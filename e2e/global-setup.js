const fs = require('fs');
const path = require('path');

// 浏览器 E2E 会登录、改草稿、提交，并可能编辑临时题库里的题目标题/模板。
// 因此只允许由 scripts/test/browser_e2e.sh 在本机临时 test_env 中启动。
module.exports = async () => {
  const fail = (message) => {
    throw new Error('[e2e] ' + message);
  };

  if (process.env.OJ_E2E_SAFE !== '1') {
    fail('缺少 OJ_E2E_SAFE=1；请通过 scripts/test/browser_e2e.sh 运行，不要直接 npx playwright test');
  }

  const base = process.env.OJ_BASE_URL || process.env.OJ_BASE || '';
  let parsed;
  try {
    parsed = new URL(base);
  } catch (e) {
    fail('OJ_BASE_URL/OJ_BASE 不是有效 URL：' + base);
  }
  if (!['http:', 'https:'].includes(parsed.protocol)) {
    fail('OJ_BASE 必须是 http/https：' + base);
  }
  if (!['127.0.0.1', 'localhost', '[::1]'].includes(parsed.hostname)) {
    fail('浏览器 E2E 只允许访问本机临时环境，当前主机：' + parsed.hostname);
  }
  if (parsed.port === '8080') {
    fail('拒绝访问生产端口 8080；请使用 test_env.sh 启动的临时端口');
  }
  if (parsed.port === '8081' || parsed.port === '8082' || parsed.port === '8083') {
    fail('拒绝访问生产 compile_server 端口：' + parsed.port);
  }

  const questions = process.env.OJ_QUESTIONS_DIR || '';
  const resolved = path.resolve(questions);
  if (!questions || !(resolved === '/tmp' || resolved.startsWith('/tmp/'))) {
    fail('OJ_QUESTIONS_DIR 必须位于 /tmp 下，当前值：' + (questions || '(空)'));
  }
  if (process.env.OJ_MAIL_BACKEND !== 'log') {
    fail('OJ_MAIL_BACKEND 必须是 log（test_env.sh 会设置），当前值：' + (process.env.OJ_MAIL_BACKEND || '(空)'));
  }

  for (const required of ['1/header.py', '1/header.cpp', '13/header.cpp']) {
    if (!fs.existsSync(path.join(resolved, required))) {
      fail('临时题库缺少关键文件：' + required);
    }
  }
};
