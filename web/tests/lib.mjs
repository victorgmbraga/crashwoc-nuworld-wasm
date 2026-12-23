// Shared by the tests: a web server with the test's disc data, and a browser that has it in its storage.
import { readFileSync, writeFileSync, appendFileSync, createReadStream, readdirSync, statSync, existsSync } from 'node:fs';
import { createServer } from 'node:http';
import { extname, join, normalize, relative } from 'node:path';
import { fileURLToPath } from 'node:url';
import * as playwright from '@playwright/test';

export const here = fileURLToPath(new URL('.', import.meta.url));
export const app = process.env.NUWORLD_WEB || join(here, '../../build/web-release/web');
// The disc/ folder of an install, as for the C tests. Never part of the repo.
export const data = process.env.NUWORLD_TEST_DATA || '';

const TYPES = { '.html': 'text/html', '.js': 'text/javascript', '.css': 'text/css', '.wasm': 'application/wasm',
  '.svg': 'image/svg+xml', '.png': 'image/png', '.webmanifest': 'application/manifest+json', '.txt': 'text/plain' };

export async function serve({ isolated = true, folder = app, port = 0, anyway = false } = {}) {
  const requests = [];
  const server = createServer((req, res) => {
    const path = decodeURIComponent(new URL(req.url, 'http://x').pathname);
    requests.push({ method: req.method, path });
    const root = path.startsWith('/__disc/') ? data : folder;
    const file = join(root, normalize(path.replace('/__disc/', '/')).replace(/\/$/, '/index.html'));
    if (relative(root, file).startsWith('..') || !existsSync(file) || !statSync(file).isFile()) {
      res.writeHead(404).end();
      return;
    }
    const headers = { 'Content-Type': TYPES[extname(file)] || 'application/octet-stream', 'Content-Length': statSync(file).size,
      'Cache-Control': 'no-cache' };
    if (isolated) {
      Object.assign(headers, { 'Cross-Origin-Opener-Policy': 'same-origin', 'Cross-Origin-Embedder-Policy': 'require-corp',
        'Cross-Origin-Resource-Policy': 'same-origin' });
    }
    if (path.endsWith('/NuWorld.js')) {
      // The tests reach the worker's WebGL context and the game's memory through this.
      const text = Buffer.from(readFileSync(file, 'utf8').replace(/\bvar GL=\{/, 'var GL=globalThis.testGL={')
        .replace(/\bwasmMemory=new /, 'wasmMemory=globalThis.testMemory=new '));
      headers['Content-Length'] = text.length;
      res.writeHead(200, headers).end(text);
      return;
    }
    if (anyway && path === '/probe.js') {
      headers['Content-Length'] = 17;
      res.writeHead(200, headers).end('postMessage(true)');
      return;
    }
    res.writeHead(200, headers);
    createReadStream(file).pipe(res);
  });
  await new Promise((ok) => server.listen(port, '127.0.0.1', ok));
  return { url: `http://localhost:${server.address().port}/`, requests, close: () => { server.closeAllConnections(); server.close(); } };
}

const ARGS = {
  chromium: { args: [process.env.ANGLE || '--use-angle=gl-egl', '--ignore-gpu-blocklist', '--autoplay-policy=no-user-gesture-required'] },
  firefox: { firefoxUserPrefs: { 'webgl.force-enabled': true, 'media.autoplay.default': 0, 'browser.tabs.unloadOnLowMemory': false } },
  webkit: {},
};

export async function launch(name, profile, options = {}) {
  const context = await playwright[name].launchPersistentContext(profile, { ...ARGS[name], headless: !process.env.HEADED, serviceWorkers: 'block', viewport: { width: Number(process.env.W || 640), height: Number(process.env.H || 360) }, ...options });
  if (name === 'firefox') {
    context.pages().forEach((page) => { page.firefox = true; });
  }
  return context;
}

export function watch(page, lines = [], file = '') {
  const push = lines.push.bind(lines);
  lines.push = (line) => { if (file) appendFileSync(file, `${line}\n`); return push(line); };
  page.on('console', (m) => lines.push(`${m.type()}: ${m.text()}`));
  page.on('pageerror', (e) => lines.push(`pageerror: ${e.stack || e.message}`));
  page.on('crash', () => lines.push('CRASH'));
  return lines;
}

export const ready = (page) => page.waitForFunction(() => document.documentElement.dataset.ready === '1', null, { timeout: 30000 });

// One call of files.js, the page's storage worker; 'read' is the tests' own.
export const call = (page, message) => page.evaluate((m) => new Promise((ok, fail) => {
  const worker = new Worker('files.js');
  worker.onmessage = ({ data }) => {
    worker.terminate();
    if (!data.ok) {
      fail(new Error(data.error));
    } else {
      const found = m.op === 'read' && data.value.find((f) => f.path === m.path);
      ok(m.op === 'read' ? found && new TextDecoder().decode(found.data) : m.op === 'list' ? data.value.map((f) => f.path) : data.value);
    }
  };
  worker.postMessage({ id: 0, ...m, op: m.op === 'read' ? 'list' : m.op, skip: ['disc'],
    data: m.text === undefined ? undefined : new TextEncoder().encode(m.text).buffer });
}), message);

// Copies the disc's files into the page's private storage, unless they are there.
export async function seed(page) {
  const files = readdirSync(data, { recursive: true, withFileTypes: true }).filter((f) => f.isFile())
    .map((f) => relative(data, join(f.parentPath, f.name))).sort((a, b) => (a === '.nuworld-disc') - (b === '.nuworld-disc'));
  return page.evaluate(async (names) => {
    const worker = new Worker('files.js');
    const call = (message) => new Promise((ok, fail) => {
      worker.onmessage = ({ data: r }) => (r.ok ? ok(r.value) : fail(new Error(r.error)));
      worker.postMessage({ id: 0, ...message });
    });
    if (!await call({ op: 'exists', path: 'disc/.nuworld-disc' })) {
      for (const name of names) {
        const bytes = await (await fetch(`/__disc/${name}`)).arrayBuffer();
        await call({ op: 'write', path: `disc/${name}`, data: bytes });
      }
    }
    worker.terminate();
    return names.length;
  }, files);
}

// The game's picture. Chromium's page screenshots wait for a software GPU that never gets idle, so there it is read from the
// canvas; Firefox waits seconds for a canvas that a worker draws.
export async function picture(page, file) {
  let png;
  if (page.firefox) {
    // It is black when the worker has sent no frame since the last one.
    for (let i = 0; i < 5 && !(png?.length > 5000); i++) {
      await page.waitForTimeout(200);
      png = await page.screenshot({ style: '#touch, #bar-top { visibility: hidden !important; }', timeout: 20000 });
    }
  } else {
    const url = await page.evaluate(() => {
      const from = document.getElementById('canvas'), to = document.createElement('canvas');
      to.width = from.width;
      to.height = from.height;
      to.getContext('2d').drawImage(from, 0, 0);
      return to.toDataURL('image/png');
    });
    png = Buffer.from(url.split(',')[1], 'base64');
  }
  if (file) {
    writeFileSync(file, png);
  }
  return png;
}

// How far apart two pictures are: the mean difference of a colour channel, 0 to 255.
export const difference = (page, a, b) => page.evaluate(async (urls) => {
  const [x, y] = await Promise.all(urls.map(async (url) => {
    const image = await createImageBitmap(await Promise.resolve(new Blob([Uint8Array.from(atob(url.split(',')[1]), (c) => c.charCodeAt(0))])));
    const context = new OffscreenCanvas(160, 90).getContext('2d');
    context.drawImage(image, 0, 0, 160, 90);
    return context.getImageData(0, 0, 160, 90).data;
  }));
  return x.reduce((sum, v, i) => sum + Math.abs(v - y[i]), 0) / (160 * 90 * 3);
}, [a, b].map((png) => `data:image/png;base64,${png.toString('base64')}`));

// Runs code in the worker that draws: the others wait and never answer.
export async function inWorker(page, code) {
  const answers = page.workers().map((worker) => worker.evaluate(code));
  return Promise.race([Promise.any(answers), new Promise((r) => setTimeout(r, 5000, null))]);
}
