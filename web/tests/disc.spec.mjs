// A real disc image: imported packed, and played without a copy. Needs NUWORLD_TEST_ISO.
import { statSync } from 'node:fs';
import { basename } from 'node:path';
import { expect, test } from './fixtures.mjs';
import { call, picture, ready } from './lib.mjs';

const image = process.env.NUWORLD_TEST_ISO || '';
test.slow();
test.skip(!image, 'set NUWORLD_TEST_ISO to a disc image');

const stored = (page) => page.evaluate(async () => {
  let total = 0, count = 0;
  const walk = async (dir) => {
    for await (const handle of dir.values()) {
      if (handle.kind === 'directory') {
        await walk(handle);
      } else {
        total += (await handle.getFile()).size;
        count++;
      }
    }
  };
  await walk(await navigator.storage.getDirectory());
  return { total, count };
});

async function choose(page, button, file = image) {
  const chooser = page.waitForEvent('filechooser');
  await page.click(button);
  await (await chooser).setFiles(file);
}

const running = (page) => page.waitForFunction(() => document.documentElement.dataset.game === 'running', null, { timeout: 60000 });
const lit = (page) => expect.poll(async () => (await picture(page)).length, { timeout: 60000, intervals: [500] }).toBeGreaterThan(150000);
const good = (page) => expect(page.locator('#message')).toHaveClass(/good/, { timeout: 120000 });

async function quit(page) {
  await page.mouse.move(300, 200);
  await page.click('#quit');
  await expect(page.locator('#home')).toBeVisible({ timeout: 15000 });
  await ready(page);
}

test.describe('disc image', () => {
  test.use({ profile: 'disc' });

  test('plays without a copy, asks for the file again, and imports packed', async ({ page, server, browserName, lines }) => {
    await page.addInitScript(() => { delete globalThis.showOpenFilePicker; });
    const url = `${server.url}?args=${encodeURIComponent('--level castle')}`;
    await page.goto(url);
    await ready(page);
    let from = Date.now();
    await choose(page, '#link');
    await good(page);
    console.log(`${browserName}: checked in ${Date.now() - from} ms`);
    await expect(page.locator('#linked')).toContainText(basename(image));
    expect((await stored(page)).total).toBeLessThan(1 << 20);

    if (browserName !== 'webkit') { // no WebGL in workers there
      // A new page has only the name: it asks, and a file that is the same is not checked again.
      await page.goto(url);
      await ready(page);
      from = Date.now();
      await choose(page, '#play');
      await running(page);
      console.log(`${browserName}: running from the image after ${Date.now() - from} ms`);
      await lit(page);
      expect((await stored(page)).total).toBeLessThan(20 << 20); // logs, settings, the shaders' cache
      await quit(page);
    }

    from = Date.now();
    await choose(page, '#import');
    await good(page);
    const { total, count } = await stored(page);
    console.log(`${browserName}: imported in ${Date.now() - from} ms, ${count} files, ${total} bytes`);
    expect(total).toBeGreaterThan(100 << 20);
    expect(total).toBeLessThan(statSync(image).size * 0.8);
    await expect(page.locator('#linked')).toBeHidden();
    if (browserName !== 'webkit') {
      from = Date.now();
      await page.click('#play');
      await running(page);
      console.log(`${browserName}: running from the packed copy after ${Date.now() - from} ms`);
      await lit(page);
      await quit(page);
    }

    // Back to the file: the copy goes after a question, the saves stay.
    await call(page, { op: 'write', path: 'saves/mine.bin', text: 'mine' });
    page.once('dialog', (dialog) => dialog.accept());
    await choose(page, '#link');
    await good(page);
    expect(await call(page, { op: 'exists', path: 'disc/.nuworld-disc' })).toBe(false);
    expect(await call(page, { op: 'read', path: 'saves/mine.bin' })).toBe('mine');
    expect(lines.filter((l) => /ERROR|pageerror|CRASH/.test(l))).toEqual([]);
  });

  test('remembers the file where the browser can', async ({ page, server, browserName }) => {
    test.skip(browserName !== 'chromium', 'only Chromium has showOpenFilePicker');
    // The dialog cannot be driven: a handle of the page's own storage stands in for the player's file.
    await page.addInitScript(() => {
      globalThis.showOpenFilePicker = async () => [await (await navigator.storage.getDirectory()).getFileHandle('own.iso')];
    });
    await page.goto(`${server.url}?args=${encodeURIComponent('--level castle')}`);
    await ready(page);
    await page.evaluate(() => {
      const input = document.createElement('input');
      input.type = 'file';
      input.id = 'own';
      input.onchange = async () => {
        const handle = await (await navigator.storage.getDirectory()).getFileHandle('own.iso', { create: true });
        await input.files[0].stream().pipeTo(await handle.createWritable());
        input.dataset.done = '1';
      };
      document.body.append(input);
    });
    await page.setInputFiles('#own', image);
    await expect(page.locator('#own')).toHaveAttribute('data-done', '1', { timeout: 60000 });
    await page.click('#link');
    await good(page);
    await page.reload();
    await ready(page);
    await expect(page.locator('#linked')).toContainText('own.iso');
    await page.click('#play');
    await running(page);
    await lit(page);

    // The file goes while the game runs, which streams its music from it: the page says so.
    await page.evaluate(() => { Blob.prototype.arrayBuffer = () => Promise.reject(new DOMException('gone', 'NotReadableError')); });
    await expect(page.locator('#lost')).toBeVisible({ timeout: 30000 });
    await expect(page.locator('#lost-text')).toContainText(/moved|movido/);
    page.once('dialog', (dialog) => dialog.accept()); // the page asks before it closes a running game
    await page.mouse.move(300, 200);
    await page.click('#quit', { noWaitAfter: true });
    await expect(page.locator('#home')).toBeVisible({ timeout: 15000 });
    await ready(page);

    // And at the next start: the page asks for the file.
    await page.evaluate(async () => (await navigator.storage.getDirectory()).removeEntry('own.iso'));
    const chooser = page.waitForEvent('filechooser');
    await page.click('#play');
    await chooser;
    await expect(page.locator('#message')).toContainText('own.iso');
    await page.reload();
    await ready(page);
    page.once('dialog', (dialog) => dialog.accept());
    await page.click('#data summary');
    await page.click('#remove');
    await expect(page.locator('#play')).toBeDisabled();
    await expect(page.locator('#setup')).toBeVisible();
  });
});
