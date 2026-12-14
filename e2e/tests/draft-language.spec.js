const { test, expect } = require('@playwright/test');
const {
  USER,
  login,
  editorValue,
  waitForDraftReady,
  saveDraftAndWait,
  clearDrafts
} = require('./helpers');

test.describe('多语言草稿', () => {
  test('C++ 与 Python 草稿按语言隔离，刷新后可分别恢复', async ({ page }) => {
    await login(page, USER, '/all_questions');
    await clearDrafts(page, 1, ['cpp', 'python3']);

    await page.goto('/question/1');
    await waitForDraftReady(page);
    await expect(page.locator('#language')).toHaveValue('cpp');
    await expect(page.locator('#language option[value="python3"]')).toHaveCount(1);

    const cppSeed = await editorValue(page);
    expect(cppSeed).toContain('class Solution');
    expect(cppSeed).not.toContain('def isPalindrome');

    const stamp = Date.now();
    const cppCode = `// e2e-cpp-${stamp}\n${cppSeed}`;
    await saveDraftAndWait(page, 1, 'cpp', cppCode);

    await page.selectOption('#language', 'python3');
    await expect.poll(() => editorValue(page)).toContain('def isPalindrome');
    await waitForDraftReady(page);
    await expect(page.locator('#language')).toHaveValue('python3');

    const pySeed = await editorValue(page);
    const pyCode = `# e2e-py-${stamp}\n${pySeed}`;
    await saveDraftAndWait(page, 1, 'python3', pyCode);

    await page.selectOption('#language', 'cpp');
    await expect.poll(() => editorValue(page)).toBe(cppCode);
    await waitForDraftReady(page);

    // 留下 Python 为最后语言，刷新后验证语言记忆与两份草稿都在。
    await page.selectOption('#language', 'python3');
    await expect.poll(() => editorValue(page)).toBe(pyCode);
    await waitForDraftReady(page);

    await page.reload();
    await waitForDraftReady(page);
    await expect(page.locator('#language')).toHaveValue('python3');
    await expect.poll(() => editorValue(page)).toBe(pyCode);

    await page.selectOption('#language', 'cpp');
    await expect.poll(() => editorValue(page)).toBe(cppCode);
    await waitForDraftReady(page);
  });
});
