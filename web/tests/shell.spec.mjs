// The page around the game: everything that needs no disc.
import { readFileSync } from 'node:fs';
import { expect, test } from './fixtures.mjs';
import { call, ready, serve } from './lib.mjs';

test.describe('page', () => {
  test.use({ profile: 'shell' });

  test('starts, isolated, with no disc', async ({ page, server }) => {
    await page.goto(server.url);
    await ready(page);
    expect(await page.evaluate(() => crossOriginIsolated)).toBe(true);
    await expect(page.locator('#setup')).toBeVisible();
    await expect(page.locator('#play')).toBeDisabled();
    await expect(page.locator('#import')).toBeEnabled();
    await expect(page.locator('#message')).toBeHidden();
    await expect(page.locator('#version')).toHaveText(/^\d+\.\d+\.\d+/);
  });

  test('refuses a file that is no disc, and says why', async ({ page, server }) => {
    await page.goto(server.url);
    await ready(page);
    const chooser = page.waitForEvent('filechooser');
    await page.click('#import');
    await (await chooser).setFiles({ name: 'holiday.iso', mimeType: 'application/octet-stream', buffer: Buffer.alloc(3 << 20, 7) });
    await expect(page.locator('#message')).toBeVisible({ timeout: 30000 });
    const message = await page.locator('#message').textContent();
    expect(message).toMatch(/disc|ISO|image/i);
    await expect(page.locator('#play')).toBeDisabled();
    await expect(page.locator('#import')).toBeEnabled();
  });

  test('sends nothing: only GET requests to its own files', async ({ page, server }) => {
    const elsewhere = [];
    page.on('request', (r) => (r.url().startsWith(server.url) || r.url().startsWith('blob:') || r.url().startsWith('data:')) || elsewhere.push(r.url()));
    server.requests.length = 0;
    await page.goto(server.url);
    await ready(page);
    const chooser = page.waitForEvent('filechooser');
    await page.click('#import');
    await (await chooser).setFiles({ name: 'secret.iso', mimeType: 'application/octet-stream', buffer: Buffer.alloc(1 << 20, 3) });
    await expect(page.locator('#message')).toBeVisible({ timeout: 30000 });
    expect(elsewhere).toEqual([]);
    expect(server.requests.length).toBeGreaterThan(5);
    expect(server.requests.filter((r) => r.method !== 'GET')).toEqual([]);
    expect(server.requests.filter((r) => /secret|iso/.test(r.path))).toEqual([]);
  });

  test('exports the data and takes it back', async ({ page, server }) => {
    await page.goto(server.url);
    await ready(page);
    await call(page, { op: 'write', path: 'settings.toml', text: '# mine\n' });
    await call(page, { op: 'write', path: 'saves/card/one.bin', text: 'a save' });
    await call(page, { op: 'write', path: 'disc/not-this.dat', text: 'the disc' });
    await page.click('#data summary');
    const download = page.waitForEvent('download');
    await page.click('#export');
    const file = await (await download).path();
    const bytes = readFileSync(file);
    expect(bytes.includes('saves/card/one.bin')).toBe(true);
    expect(bytes.includes('not-this')).toBe(false);
    await call(page, { op: 'remove', path: 'settings.toml' });
    await call(page, { op: 'remove', path: 'saves' });
    const chooser = page.waitForEvent('filechooser');
    await page.click('#restore');
    await (await chooser).setFiles({ name: 'data.zip', mimeType: 'application/zip', buffer: bytes });
    await expect(page.locator('#message')).toHaveClass(/good/);
    await page.reload();
    await ready(page);
    expect(await call(page, { op: 'read', path: 'saves/card/one.bin' })).toBe('a save');
    expect(await call(page, { op: 'read', path: 'settings.toml' })).toBe('# mine\n');
    await call(page, { op: 'remove', path: 'disc' });
  });

  test('refuses a second tab', async ({ page, context, server }) => {
    await page.goto(server.url);
    await ready(page);
    const second = await context.newPage();
    await second.goto(server.url);
    await ready(second);
    await page.evaluate(() => { navigator.locks.request('nuworld-data', () => new Promise(() => {})); });
    await second.click('#data summary');
    await second.click('#export');
    await expect(second.locator('#message')).toContainText(/tab|aba/);
    await second.close();
  });
});

test.describe('installed', () => {
  test.use({ profile: 'pwa', serviceWorkers: 'allow' });
  test.skip(({ browserName }) => browserName === 'webkit', 'Playwright\'s WebKit on Linux has no service workers in this mode');

  test('works offline, and isolates itself on a host without the headers', async ({ page, context, browserName }) => {
    const plain = await serve({ isolated: false });
    await page.goto(plain.url);
    await ready(page);
    expect(await page.evaluate(() => crossOriginIsolated)).toBe(true);
    const manifest = await page.evaluate(async () => (await fetch(document.querySelector('link[rel=manifest]').href)).json());
    expect(manifest.icons.length).toBeGreaterThan(1);
    plain.close(); // there is no server any more
    await page.goto(plain.url);
    await ready(page);
    expect(await page.evaluate(() => crossOriginIsolated)).toBe(true);
    // The program itself runs too.
    const chooser = page.waitForEvent('filechooser');
    await page.click('#import');
    await (await chooser).setFiles({ name: 'x.iso', mimeType: 'application/octet-stream', buffer: Buffer.alloc(1 << 20) });
    await expect(page.locator('#message')).toBeVisible({ timeout: 30000 });
  });
});

test.describe('without a copy', () => {
  test.use({ profile: 'link' });

  test('refuses a file that is no disc and links nothing', async ({ page, server }) => {
    await page.addInitScript(() => { delete globalThis.showOpenFilePicker; }); // no test can use its dialog
    await page.goto(server.url);
    await ready(page);
    const chooser = page.waitForEvent('filechooser');
    await page.click('#link');
    await (await chooser).setFiles({ name: 'holiday.iso', mimeType: 'application/octet-stream', buffer: Buffer.alloc(3 << 20, 7) });
    await expect(page.locator('#message')).toBeVisible({ timeout: 30000 });
    expect(await page.locator('#message').textContent()).toMatch(/disc|ISO|image/i);
    await expect(page.locator('#play')).toBeDisabled();
    await expect(page.locator('#linked')).toBeHidden();
    expect(await call(page, { op: 'list' })).toEqual([]);
  });
});
