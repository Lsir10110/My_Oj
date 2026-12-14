const { test, expect } = require('@playwright/test');
const {
  USER,
  login,
  editorValue,
  waitForDraftReady,
  saveDraftAndWait,
  clearDrafts
} = require('./helpers');

const ACM_NUMBER = 13;
const STATUS_PILL = '#rows tr[data-id="13"] td:nth-child(4) .pill';

test.describe('提交与做题状态', () => {
  test('只写草稿不显示状态；提交 AC 后显示通过并清除草稿', async ({ page }) => {
    await login(page, USER, '/all_questions');
    await clearDrafts(page, ACM_NUMBER, ['cpp', 'python3']);

    await expect(page.locator(STATUS_PILL)).toHaveText('—');

    await page.goto(`/question/${ACM_NUMBER}`);
    await waitForDraftReady(page);
    const code = [
      '#include <iostream>',
      'using namespace std;',
      '',
      'int main() {',
      '    long long a = 0, b = 0;',
      '    cin >> a >> b;',
      '    cout << (a + b) << "\\n";',
      '    return 0;',
      '}',
      ''
    ].join('\n');
    await saveDraftAndWait(page, ACM_NUMBER, 'cpp', code);

    await page.goto('/all_questions');
    await expect(page.locator(STATUS_PILL)).toHaveText('—');

    await page.goto(`/question/${ACM_NUMBER}`);
    await waitForDraftReady(page);
    await expect.poll(() => editorValue(page)).toBe(code);
    await page.click('#submit_btn');
    await expect(page.locator('#result .verdict-line .pill')).toHaveText('AC', { timeout: 30000 });

    await page.goto('/all_questions');
    const pill = page.locator(STATUS_PILL);
    await expect(pill).toHaveText('通过');
    await expect(pill).toHaveClass(/st-pass/);

    await expect
      .poll(
        () =>
          page.evaluate(async (num) => {
            const response = await fetch(`/api/draft/${num}?language=cpp`, {
              credentials: 'same-origin'
            });
            const body = await response.json();
            return !!(body && body.code === 0 && body.data && body.data.exists);
          }, ACM_NUMBER),
        { timeout: 8000 }
      )
      .toBe(false);
  });
});
