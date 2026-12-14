const { test, expect } = require('@playwright/test');
const { USER } = require('./helpers');

test.describe('登录页', () => {
  test('密码显示/隐藏按钮可用，登录后跳转 next', async ({ page }) => {
    await page.goto('/login.html?next=/question/1');
    const password = page.locator('#password');
    const eye = page.locator('#pwd-eye');

    await expect(eye).toBeVisible();
    await expect(password).toHaveAttribute('type', 'password');
    await password.fill('Test12345');
    await password.click();
    await expect(eye).toBeVisible();

    await eye.click();
    await expect(password).toHaveAttribute('type', 'text');
    await expect(eye).toHaveAttribute('aria-pressed', 'true');
    await expect(password).toHaveValue('Test12345');

    await eye.click();
    await expect(password).toHaveAttribute('type', 'password');
    await expect(eye).toHaveAttribute('aria-pressed', 'false');

    // 窄屏下按钮也必须完全落在视口内，不能只剩一半/被输入框盖住。
    await page.setViewportSize({ width: 360, height: 740 });
    await expect(eye).toBeVisible();
    const box = await eye.boundingBox();
    expect(box).not.toBeNull();
    expect(box.x).toBeGreaterThanOrEqual(0);
    expect(box.x + box.width).toBeLessThanOrEqual(360);
    await eye.click();
    await expect(password).toHaveAttribute('type', 'text');

    await page.setViewportSize({ width: 1280, height: 720 });
    await page.fill('#username', USER.username);
    await page.fill('#password', USER.password);
    await page.click('#btn');
    await page.waitForURL((url) => url.pathname === '/question/1');
    await expect(page.locator('#userchip')).toBeVisible();
    await expect(page.locator('#userchip')).toContainText(USER.username);
  });
});
