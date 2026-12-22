// The game itself. Needs NUWORLD_TEST_DATA: the disc/ folder of an install.
import { mkdirSync } from 'node:fs';
import { join } from 'node:path';
import { expect, test } from './fixtures.mjs';
import { call, data, difference, here, inWorker, picture, ready, seed } from './lib.mjs';

test.slow(); // most machines that run this draw without a GPU
test.skip(!data, 'set NUWORLD_TEST_DATA to an imported disc/ folder');
// WebKit on Linux has no WebGL in workers: only the test without a picture runs there.
const drawing = () => test.skip(test.info().project.name === 'webkit', 'no WebGL in workers');

const shots = join(here, 'out/shots');
mkdirSync(shots, { recursive: true });
const shot = (page, name) => picture(page, join(shots, `${test.info().project.name}-${name}.png`));

// A sound meter on whatever reaches the speakers, and a gamepad the test holds.
const devices = () => {
  const connect = AudioNode.prototype.connect;
  AudioNode.prototype.connect = function (to, ...rest) {
    if (to instanceof AudioDestinationNode) {
      const meter = this.context.createAnalyser();
      connect.call(this, meter);
      globalThis.meter = meter;
      globalThis.audio = this.context;
    }
    return connect.call(this, to, ...rest);
  };
  globalThis.loudness = async (ms) => {
    const wave = new Float32Array(2048), end = performance.now() + ms;
    let most = 0;
    while (performance.now() < end) {
      globalThis.meter?.getFloatTimeDomainData(wave);
      most = Math.max(most, Math.sqrt(wave.reduce((sum, v) => sum + v * v, 0) / wave.length));
      await new Promise((r) => setTimeout(r, 20));
    }
    return most;
  };
  const pad = { id: 'Test pad (STANDARD GAMEPAD Vendor: 045e Product: 028e)', index: 0, connected: true, mapping: 'standard', timestamp: 0,
    axes: [0, 0, 0, 0], buttons: Array.from({ length: 17 }, () => ({ pressed: false, touched: false, value: 0 })) };
  globalThis.plug = () => {
    navigator.getGamepads = () => [pad, null, null, null];
    dispatchEvent(Object.assign(new Event('gamepadconnected'), { gamepad: pad }));
  };
  globalThis.press = (button, down) => {
    pad.buttons[button] = { pressed: down, touched: down, value: down ? 1 : 0 };
    pad.timestamp = performance.now();
  };
};

async function play(page, server, args = '--level castle') {
  drawing();
  await page.addInitScript(devices);
  await page.addInitScript(() => localStorage.setItem('touch', '0'));
  await page.goto(`${server.url}?args=${encodeURIComponent(args)}`);
  await ready(page);
  await seed(page);
  await page.reload();
  await ready(page);
  await page.click('#play');
  await page.waitForFunction(() => document.documentElement.dataset.game === 'running', null, { timeout: 30000 });
}

// The level's first frames are black: waits for a lit picture.
const bright = (page, size) =>
  expect.poll(async () => (await picture(page)).length, { timeout: 40000, intervals: [500] }).toBeGreaterThan(size);
async function lit(page) {
  await bright(page, 150000);
  await steady(page);
}

// Till fades and camera moves are over: only idle animation is left.
async function steady(page) {
  let last = await picture(page);
  await expect.poll(async () => {
    await page.waitForTimeout(400);
    const next = await picture(page), moved = await difference(page, last, next);
    last = next;
    return next.length > 150000 ? moved : 255; // a fade to black is not the end of it
  }, { timeout: 40000, intervals: [100] }).toBeLessThan(3);
}

async function hold(page, key, ms) {
  await page.keyboard.down(key);
  await page.waitForTimeout(ms);
  await page.keyboard.up(key);
}

test('runs the game to its title movie without a picture', async ({ page, server, lines }) => {
  await page.goto(`${server.url}?args=${encodeURIComponent('--stepped --boot-check --loads 2')}`);
  await ready(page);
  await seed(page);
  await page.reload();
  await ready(page);
  await page.click('#play');
  // An exit code other than 0 shows a message; the last lines of the log can go with the page.
  await expect.poll(() => lines.join('\n'), { timeout: 60000 }).toMatch(/boot-check: load 1 ended/);
  await expect(page.locator('#home')).toBeVisible({ timeout: 60000 });
  await ready(page);
  await expect(page.locator('#message')).toBeHidden();
});

test('says why the game stopped', async ({ page, server }) => {
  await page.goto(`${server.url}?args=${encodeURIComponent('--stepped --boot-check --level nosuch')}`);
  await ready(page);
  await seed(page);
  await page.reload();
  await ready(page);
  await page.click('#play');
  await expect(page.locator('#message')).toContainText('no such level', { timeout: 30000 });
  await expect(page.locator('#home')).toBeVisible();
});

test('draws a level, plays its sound, and closes', async ({ page, server, lines }) => {
  await play(page, server);
  await lit(page);
  await shot(page, 'level');
  expect(await page.evaluate(() => loudness(1500))).toBeGreaterThan(0.001);
  await page.mouse.move(300, 200);
  await page.click('#quit');
  await expect(page.locator('#home')).toBeVisible({ timeout: 15000 });
  await expect(page.locator('#message')).toBeHidden();
  expect(lines.filter((l) => /ERROR|pageerror|CRASH/.test(l))).toEqual([]);
  // And again: closing made a new page.
  await ready(page);
  await page.click('#play');
  await page.waitForFunction(() => document.documentElement.dataset.game === 'running', null, { timeout: 30000 });
  await lit(page);
});

// Standing still changes about 3 of 255, a second's walk 20 or more.
async function moves(page, name, walk) {
  await lit(page);
  const start = await picture(page);
  await walk();
  await page.waitForTimeout(1500);
  expect(await difference(page, start, await shot(page, name))).toBeGreaterThan(8);
}

test('the keyboard moves Crash', async ({ page, server }) => {
  await play(page, server);
  await moves(page, 'keyboard', () => hold(page, 'KeyW', 900));
});

test('a gamepad moves Crash', async ({ page, server }) => {
  await play(page, server);
  await moves(page, 'gamepad', async () => {
    await page.evaluate(() => plug());
    await page.waitForTimeout(700);
    await page.evaluate(() => press(12, true));
    await page.waitForTimeout(900);
    await page.evaluate(() => press(12, false));
  });
});

test('the touch controls move Crash', async ({ page, server }) => {
  await play(page, server);
  await moves(page, 'touch', async () => {
    await page.mouse.move(320, 200);
    await page.click('#touch-toggle');
    const stick = await page.locator('[data-button=STICK]').boundingBox();
    await page.mouse.move(stick.x + stick.width / 2, stick.y + stick.height / 2);
    await page.mouse.down();
    await page.mouse.move(stick.x + stick.width / 2, stick.y + 4);
    await page.waitForTimeout(900);
    await page.mouse.up();
  });
});

test('volume reaches the speakers and settings outlive a reload', async ({ page, server }) => {
  await play(page, server);
  await lit(page);
  await page.mouse.move(300, 200);
  await page.locator('#volume').fill('0');
  await page.waitForTimeout(1200);
  expect(await page.evaluate(() => loudness(800))).toBeLessThan(0.0005);
  await page.locator('#volume').fill('37');
  await page.waitForTimeout(3000); // settings.toml is written a moment after the last change
  expect(await page.evaluate(() => loudness(1500))).toBeGreaterThan(0.0005);
  expect(await call(page, { op: 'read', path: 'settings.toml' })).toMatch(/37/);
  await play(page, server);
  await expect(page.locator('#volume')).toHaveValue('37', { timeout: 20000 });
  await page.locator('#volume').fill('100');
  await page.waitForTimeout(3000);
});

// The title screen turns for ever; it opens on New Game, and takes no button till its menu is in.
async function title(page) {
  await bright(page, 100000);
  await page.waitForTimeout(12000);
}

test('a typed name and its save outlive a reload', async ({ page, server }) => {
  drawing();
  await page.goto(server.url);
  await ready(page);
  await call(page, { op: 'remove', path: 'saves' });
  await play(page, server, '');
  await title(page);
  await page.keyboard.press('Space', { delay: 400 });
  await page.waitForTimeout(3000);
  for (const key of 'WEB') {
    await page.keyboard.press(`Key${key}`, { delay: 400 });
    await page.waitForTimeout(300);
  }
  await page.keyboard.press('Enter', { delay: 400 });
  await page.waitForTimeout(3000);
  await shot(page, 'autosave');
  await page.keyboard.press('Space', { delay: 400 }); // Enable
  const save = () => call(page, { op: 'read', path: 'saves/autosave001.toml' });
  await expect.poll(save, { timeout: 20000 }).toMatch(/"WEB"/i);
  await page.goto('about:blank');
  await page.goto(`${server.url}?args=`);
  await ready(page);
  await page.click('#play');
  await page.waitForFunction(() => document.documentElement.dataset.game === 'running', null, { timeout: 30000 });
  await title(page);
  await page.keyboard.press('ArrowDown', { delay: 400 });
  await page.waitForTimeout(1000);
  await page.keyboard.press('Space', { delay: 400 }); // Load Game
  await page.waitForTimeout(8000);
  await page.keyboard.press('Space', { delay: 400 });
  await page.waitForTimeout(5000);
  await shot(page, 'load');
  expect(await save()).toMatch(/"WEB"/i);
});

test('follows the window and stands still while hidden', async ({ page, server }) => {
  await play(page, server);
  await lit(page);
  await page.setViewportSize({ width: 800, height: 360 });
  await expect.poll(() => page.evaluate(() => document.getElementById('canvas').width), { timeout: 10000 }).toBe(800);
  await page.waitForTimeout(1500);
  await shot(page, 'wide');
  await page.setViewportSize({ width: 640, height: 360 });
  await page.waitForTimeout(1500);

  const hide = (hidden) => page.evaluate((on) => {
    Object.defineProperty(document, 'hidden', { configurable: true, get: () => on });
    document.dispatchEvent(new Event('visibilitychange'));
  }, hidden);
  await hide(true);
  await page.waitForTimeout(1500);
  expect(await page.evaluate(() => audio.state)).toBe('suspended');
  const before = await picture(page);
  await page.waitForTimeout(2000);
  expect(await difference(page, before, await picture(page))).toBeLessThan(0.2);
  await hide(false);
  await expect.poll(() => page.evaluate(() => audio.state), { timeout: 10000 }).toBe('running');
  await page.waitForTimeout(1000);
  const running = await picture(page);
  await page.waitForTimeout(700);
  expect(await difference(page, running, await picture(page))).toBeGreaterThan(0);
});

test('survives a lost context', async ({ page, server, browserName }) => {
  test.skip(browserName !== 'chromium', 'the test reaches the worker\'s context in Chromium only');
  await play(page, server);
  await lit(page);
  const full = await picture(page);
  expect(await inWorker(page, '(globalThis.lose = testGL.currentContext.GLctx.getExtension("WEBGL_lose_context")).loseContext(), 1')).toBe(1);
  await expect(page.locator('#lost')).toBeVisible();
  await page.waitForTimeout(800);
  await inWorker(page, 'lose.restoreContext(), 1');
  await expect(page.locator('#lost')).toBeHidden({ timeout: 10000 });
  await page.waitForTimeout(1500);
  expect(await difference(page, full, await shot(page, 'restored'))).toBeLessThan(6);
});

test('goes full screen and back', async ({ page, server }) => {
  await play(page, server);
  await page.mouse.move(300, 200);
  await page.click('#fullscreen');
  await page.waitForFunction(() => document.fullscreenElement?.id === 'stage', null, { timeout: 10000 });
  await page.evaluate(() => document.exitFullscreen());
  await page.waitForFunction(() => !document.fullscreenElement);
});
