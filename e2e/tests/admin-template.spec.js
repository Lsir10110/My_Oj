const { test, expect } = require('@playwright/test');
const { ADMIN, login } = require('./helpers');

async function openPythonBlock(page) {
  const block = page.locator('#py-block');
  if (!(await block.evaluate((el) => el.open))) {
    await page.locator('#py-block summary').click();
  }
  await expect(page.locator('#header_py')).toBeVisible();
}

async function saveForm(page) {
  await Promise.all([
    page.waitForURL((url) => url.pathname === '/admin/problems', { timeout: 30000 }),
    page.locator('form.form-card button[type="submit"]').click()
  ]);
}

test.describe('管理后台模板编辑', () => {
  test('可以展开、切换并保存 Python 模板（仅修改临时题库副本）', async ({ page }) => {
    await login(page, ADMIN, '/admin/problems/1/edit');
    await expect(page.locator('#mode')).toHaveValue('func');

    await openPythonBlock(page);
    const headerPy = page.locator('#header_py');
    const original = await headerPy.inputValue();
    expect(original.trim().length).toBeGreaterThan(0);
    expect((await page.locator('#tail_py').inputValue()).trim().length).toBeGreaterThan(0);

    await page.selectOption('#mode', 'acm');
    await expect(page.locator('#py-block')).toBeHidden();
    await expect(page.locator('#cases-block')).toBeVisible();
    await page.selectOption('#mode', 'func');
    await expect(page.locator('#py-block')).toBeVisible();
    await openPythonBlock(page);

    const marker = '# e2e-admin-marker-' + Date.now();
    const changed = marker + '\n' + original;
    await headerPy.fill(changed);
    await saveForm(page);

    await page.goto('/admin/problems/1/edit');
    await openPythonBlock(page);
    await expect(page.locator('#header_py')).toHaveValue(changed);

    await page.locator('#header_py').fill(original);
    await saveForm(page);

    await page.goto('/admin/problems/1/edit');
    await openPythonBlock(page);
    await expect(page.locator('#header_py')).toHaveValue(original);
  });
});
