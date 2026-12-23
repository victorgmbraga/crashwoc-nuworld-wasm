// node calls.mjs [LEVEL [WAIT [SECONDS]]]: WebGL calls, draws and uploaded bytes a frame, and the processor time of the page's
// threads: the game's own is the busiest one (Linux, Chromium). W and H set the window.
import { readdirSync, readFileSync } from 'node:fs';
import { spawnSync } from 'node:child_process';
import { here, inWorker, launch, ready, seed, serve, watch } from './lib.mjs';

const [level = 'castle', wait = '10', span = '6'] = process.argv.slice(2);
const folder = `${here}out/profile-calls`;
const server = await serve();
const context = await launch('chromium', folder);
const stop = async (code) => {
  await Promise.race([context.close(), new Promise((r) => setTimeout(r, 4000))]);
  spawnSync('pkill', ['-KILL', '-f', folder]);
  process.exit(code);
};
setTimeout(() => { console.log('took too long'); stop(1); }, 100000);
const page = context.pages()[0];
watch(page);
await page.goto(`${server.url}?args=${encodeURIComponent(`--level ${level}`)}`);
await ready(page);
await seed(page);
await page.reload();
await ready(page);
await page.click('#play');

// Milliseconds each thread of the renderer processes has run.
const threads = () => {
  const out = {};
  for (const pid of readdirSync('/proc').filter((d) => /^\d+$/.test(d))) {
    try {
      if (!readFileSync(`/proc/${pid}/cmdline`, 'utf8').includes('--type=renderer')) {
        continue;
      }
      for (const tid of readdirSync(`/proc/${pid}/task`)) {
        const stat = readFileSync(`/proc/${pid}/task/${tid}/stat`, 'utf8');
        const fields = stat.slice(stat.lastIndexOf(')') + 2).split(' ');
        out[tid] = (Number(fields[11]) + Number(fields[12])) * 10;
      }
    } catch {}
  }
  return out;
};

// One fence ends each frame.
const fences = `(() => { const g = testGL.currentContext.GLctx, f = g.fenceSync.bind(g);
  globalThis.drawn = 0; g.fenceSync = (...a) => { drawn++; return f(...a); }; return 1; })()`;
const counters = `(() => { const g = testGL.currentContext.GLctx, n = globalThis.counts = { from: drawn, bytes: 0, by: {} };
  for (const k in g) {
    if (typeof g[k] !== 'function') continue;
    const f = g[k].bind(g);
    g[k] = (...a) => {
      n.by[k] = (n.by[k] || 0) + 1;
      if (/^buffer(Sub)?Data$/.test(k)) n.bytes += a[4] || a[1]?.byteLength || 0;
      if (/^texSub/.test(k)) n.bytes += a[4] * a[5] * 16;
      return f(...a);
    };
  }
  return 1; })()`;

for (let i = 0; i < 60 && !await inWorker(page, fences); i++) {
  await page.waitForTimeout(500);
}
await page.waitForTimeout(Number(wait) * 1000);
const seconds = Number(span), from = await inWorker(page, 'drawn'), before = threads();
await page.waitForTimeout(seconds * 1000);
const after = threads(), frames = await inWorker(page, 'drawn') - from;
const busy = Object.entries(after).map(([t, ms]) => ms - (before[t] || 0)).sort((a, b) => b - a);
console.log(`${level}: ${(frames / seconds).toFixed(1)} frames/s; game thread ${(busy[0] / seconds / 10).toFixed(1)} % of a core, ` +
  `the next ${busy.slice(1, 5).map((ms) => (ms / seconds / 10).toFixed(1)).join(', ')} %`);
await inWorker(page, counters);
await page.waitForTimeout(3000);
const n = await inWorker(page, '({ ...counts, frames: drawn - counts.from })');
const calls = Object.values(n.by).reduce((a, b) => a + b, 0), draws = (n.by.drawElements || 0) + (n.by.drawArrays || 0);
const each = (v) => (v / n.frames).toFixed(0);
console.log(`a frame: ${each(calls)} WebGL calls, ${each(draws)} draws, ${each(n.bytes / 1024)} KB`);
console.log(Object.entries(n.by).sort((a, b) => b[1] - a[1]).slice(0, 12).map(([k, v]) => `${k} ${each(v)}`).join(', '));
await stop(0);
