// node capture.mjs BROWSER OUT LIST LEVEL...: --capture in the browser, for a pixel comparison with the desktop version.
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { spawnSync } from 'node:child_process';
import { here, launch, ready, seed, serve, watch } from './lib.mjs';

mkdirSync(process.argv[3], { recursive: true });
const [name, out, list, ...levels] = process.argv.slice(2);
const server = await serve({ port: { chromium: 8471, firefox: 8472, webkit: 8473 }[name] });
const context = await launch(name, `${here}out/profile-${name}`);
const stop = async (code) => {
  await Promise.race([context.close(), new Promise((r) => setTimeout(r, 4000))]);
  spawnSync('pkill', ['-KILL', '-f', `${here}out/profile-${name}`]);
  process.exit(code);
};
setTimeout(() => { console.log('LIMIT'); stop(1); }, Number(process.env.LIMIT || 100) * 1000);
const page = context.pages()[0] || await context.newPage();
const lines = watch(page, [], join(out, `${name}.log`));
let failed = 0;
for (const level of levels) {
  await page.goto(server.url);
  await ready(page);
  await seed(page);
  const write = (path, text) => page.evaluate(([p, t]) => new Promise((ok, fail) => {
    const worker = new Worker('files.js');
    worker.onmessage = ({ data }) => (data.ok ? ok() : fail(new Error(data.error)));
    worker.postMessage({ id: 0, op: 'write', path: p, data: new TextEncoder().encode(t).buffer });
  }), [path, text]);
  await write('list.txt', readFileSync(list, 'utf8'));
  const start = Date.now();
  await page.goto(`${server.url}?args=${encodeURIComponent(`--level ${level} --capture /opfs/nuworld/list.txt --capture-dir /opfs/nuworld/captures/web`)}`);
  await ready(page);
  await page.click('#play');
  await page.waitForFunction(() => document.getElementById('home').hidden);
  await page.waitForFunction(() => !document.getElementById('home').hidden, null, { timeout: 90000 });
  const error = await page.textContent('#message');
  const files = await page.evaluate(() => new Promise((ok, fail) => {
    const worker = new Worker('files.js');
    worker.onmessage = async ({ data }) => {
      if (!data.ok) {
        fail(new Error(data.error));
        return;
      }
      const base64 = (buffer) => new Promise((r) => {
        const reader = new FileReader();
        reader.onload = () => r(reader.result.split(',')[1]);
        reader.readAsDataURL(new Blob([buffer]));
      });
      const shots = [];
      for (const f of data.value.filter((v) => v.path.startsWith('captures/web/'))) {
        shots.push([f.path.split('/').at(-1), await base64(f.data)]);
      }
      worker.onmessage = () => ok(shots);
      worker.postMessage({ id: 1, op: 'remove', path: 'captures' });
    };
    worker.postMessage({ id: 0, op: 'list', skip: ['disc'] });
  }));
  mkdirSync(join(out, level), { recursive: true });
  for (const [file, data] of files) {
    writeFileSync(join(out, level, file), Buffer.from(data, 'base64'));
  }
  console.log(`${level}: ${files.length} pictures, ${((Date.now() - start) / 1000).toFixed(1)} s ${error}`);
  failed += error || !files.length ? 1 : 0;
}
await stop(failed ? 1 : 0);
