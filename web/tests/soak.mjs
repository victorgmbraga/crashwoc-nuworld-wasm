// node soak.mjs [LEVEL [SECONDS [ROUNDS]]]: plays a level for a while, ROUNDS times one after another, and follows the memory
// (Linux, Chromium). Fails when the picture stops, an error is logged or the memory keeps growing.
import { readdirSync, readFileSync } from 'node:fs';
import { spawnSync } from 'node:child_process';
import { here, inWorker, launch, ready, seed, serve, watch } from './lib.mjs';

const [level = 'castle', span = '300', rounds = '1'] = process.argv.slice(2);
const folder = `${here}out/profile-soak`;
const server = await serve();
const context = await launch('chromium', folder);
const page = context.pages()[0];
const lines = watch(page);
const stop = async (code) => {
  await Promise.race([context.close(), new Promise((r) => setTimeout(r, 4000))]);
  spawnSync('pkill', ['-KILL', '-f', folder]);
  process.exit(code);
};

const resident = () => {
  const mb = { renderer: 0, 'gpu-process': 0 };
  for (const pid of readdirSync('/proc').filter((d) => /^\d+$/.test(d))) {
    try {
      const line = readFileSync(`/proc/${pid}/cmdline`, 'utf8'), kind = /--type=([\w-]+)/.exec(line)?.[1];
      // Children do not name the profile, their parent does.
      const parent = /^PPid:\s*(\d+)/m.exec(readFileSync(`/proc/${pid}/status`, 'utf8'))[1];
      const ours = [parent, /^PPid:\s*(\d+)/m.exec(readFileSync(`/proc/${parent}/status`, 'utf8'))[1]]
        .some((p) => p !== '0' && readFileSync(`/proc/${p}/cmdline`, 'utf8').includes(folder));
      if (kind in mb && ours) {
        mb[kind] += Number(/^Pss:\s*(\d+)/m.exec(readFileSync(`/proc/${pid}/smaps_rollup`, 'utf8'))[1]) / 1024;
      }
    } catch {}
  }
  return mb;
};
const count = `(() => { const g = testGL.currentContext.GLctx;
  if (globalThis.drawn === undefined) { const f = g.fenceSync.bind(g); globalThis.drawn = 0; g.fenceSync = (...a) => { drawn++; return f(...a); }; }
  const n = (t) => t.filter(Boolean).length;
  return { drawn, buffers: n(testGL.buffers), textures: n(testGL.textures), arrays: n(testGL.vaos) }; })()`;

await page.goto(`${server.url}?args=${encodeURIComponent(`--level ${level}`)}`);
await ready(page);
await seed(page);
await page.reload();
await ready(page);
const seen = [];
let failed = '';
for (let round = 1; round <= Number(rounds) && !failed; round++) {
  await page.click('#play');
  await page.waitForFunction(() => document.documentElement.dataset.game === 'running', null, { timeout: 30000 });
  // The first run in a new profile compiles the shaders: seconds with a software GPU.
  let before = null;
  for (let i = 0; i < 60 && !(before?.drawn > 30); i++) {
    await page.waitForTimeout(1000);
    before = await inWorker(page, count);
  }
  let last = Date.now();
  const end = last + Number(span) * 1000, keys = ['ArrowUp', 'ArrowLeft', 'ArrowDown', 'ArrowRight'];
  for (let i = 0; Date.now() < end && !failed; i++) {
    for (let j = 0; j < 5; j++) {
      const key = keys[(i + j) % 4];
      await page.keyboard.down(key);
      await page.waitForTimeout(1500);
      await page.keyboard.up(key);
      await page.keyboard.press('Space', { delay: 120 });
    }
    const now = await inWorker(page, count), time = Date.now(), mb = resident();
    const wasm = await page.evaluate(() => testMemory.buffer.byteLength / 1048576);
    const rate = (now.drawn - before.drawn) / ((time - last) / 1000);
    seen.push({ round, wasm, ...mb });
    console.log(`round ${round}: ${rate.toFixed(1)} frames/s, WebAssembly ${wasm.toFixed(0)} MB, page process ${mb.renderer.toFixed(0)} MB, ` +
      `GPU process ${mb['gpu-process'].toFixed(0)} MB, ${now.buffers} buffers, ${now.textures} textures, ${now.arrays} vertex arrays`);
    failed = rate < 1 ? 'the picture stopped' : lines.find((l) => /ERROR|pageerror|CRASH/.test(l)) || '';
    before = now;
    last = time;
  }
  await page.mouse.move(300, 200);
  await page.click('#quit');
  await page.waitForSelector('#home', { state: 'visible', timeout: 15000 });
  await ready(page);
}
const half = seen.slice(Math.floor(seen.length / 2));
const grown = half.at(-1).renderer - half[0].renderer;
console.log(`second half: page process ${grown >= 0 ? '+' : ''}${grown.toFixed(0)} MB, WebAssembly +${(half.at(-1).wasm - half[0].wasm).toFixed(0)} MB`);
failed ||= grown > 60 ? 'the memory keeps growing' : '';
console.log(failed ? `FAILED: ${failed}` : 'ok');
await stop(failed ? 1 : 0);
