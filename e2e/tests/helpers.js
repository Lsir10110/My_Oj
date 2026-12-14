const { expect } = require('@playwright/test');

// 账号由 scripts/test/e2e_seed.sh 在同一测试库中创建/重置，名字和密码需保持一致。
const USER = {
  username: 'e2euser01',
  email: 'e2euser01@example.com',
  password: 'Test12345'
};
const ADMIN = {
  username: 'e2eadmin01',
  email: 'e2eadmin01@example.com',
  password: 'Test12345'
};

async function login(page, account, nextPath = '/') {
  await page.goto('/login.html?next=' + encodeURIComponent(nextPath));
  await expect(page.locator('#username')).toBeVisible();
  await page.fill('#username', account.username);
  await page.fill('#password', account.password);
  await page.click('#btn');
  const expected = new URL(nextPath, 'http://localhost');
  await page.waitForURL(
    (url) => url.pathname === expected.pathname && url.search === expected.search,
    { timeout: 15000 }
  );
  await expect(page.locator('#userchip')).toBeVisible();
}

async function editorValue(page) {
  return page.evaluate(() => {
    if (window.editor && typeof window.editor.getValue === 'function') {
      return window.editor.getValue();
    }
    const fallback = document.getElementById('code-fallback');
    if (fallback) return fallback.value;
    const code = document.getElementById('code');
    return code ? (code.value || code.textContent || '') : '';
  });
}

async function setEditorValue(page, value) {
  await page.evaluate((v) => {
    if (window.editor && typeof window.editor.setValue === 'function') {
      window.editor.setValue(v, -1);
      return;
    }
    const el = document.getElementById('code-fallback') || document.getElementById('code');
    if (!el) throw new Error('code editor not found');
    el.value = v;
    el.dispatchEvent(new Event('input', { bubbles: true }));
  }, value);
}

// 只有登录完成且服务端草稿读取结束后，页面才会置 draft.ready=true；
// 此时自动保存监听已挂上，避免输入被异步模板加载覆盖。
async function waitForDraftReady(page) {
  await expect
    .poll(
      () =>
        page.evaluate(() => {
          return !!(window.draft && window.draft.ready && window.draft.logged);
        }),
      { timeout: 15000 }
    )
    .toBe(true);
}

async function saveDraftAndWait(page, number, language, code) {
  const responsePromise = page.waitForResponse(
    (response) => {
      if (response.request().method() !== 'POST') return false;
      let url;
      try {
        url = new URL(response.url());
      } catch (e) {
        return false;
      }
      if (url.pathname !== `/api/draft/${number}`) return false;
      if (url.searchParams.get('language') !== language) return false;
      try {
        return JSON.parse(response.request().postData() || '{}').code === code;
      } catch (e) {
        return false;
      }
    },
    { timeout: 20000 }
  );
  await setEditorValue(page, code);
  const response = await responsePromise;
  expect(response.ok(), `保存草稿失败：HTTP ${response.status()}`).toBeTruthy();
  const body = await response.json().catch(() => null);
  expect(body && body.code, '保存草稿接口未返回 code=0').toBe(0);
  await expect(page.locator('#draft_state')).toContainText('已保存');
}

async function clearDrafts(page, number, languages = ['cpp', 'python3']) {
  const results = await page.evaluate(
    async ({ num, langs }) => {
      const out = [];
      for (const lang of langs) {
        const response = await fetch(`/api/draft/${num}?language=${encodeURIComponent(lang)}`, {
          method: 'DELETE',
          credentials: 'same-origin'
        });
        out.push({ lang, status: response.status });
      }
      for (const key of Object.keys(localStorage)) {
        if (key.startsWith('oj_draft_v1:') || key.startsWith('oj_lang_v1:')) {
          localStorage.removeItem(key);
        }
      }
      return out;
    },
    { num: number, langs: languages }
  );
  for (const item of results) {
    expect(item.status, `清理 ${item.lang} 草稿失败`).toBe(200);
  }
}

module.exports = {
  USER,
  ADMIN,
  login,
  editorValue,
  setEditorValue,
  waitForDraftReady,
  saveDraftAndWait,
  clearDrafts
};
