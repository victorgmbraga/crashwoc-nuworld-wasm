import { mkdirSync, readFileSync, rmSync } from 'node:fs';
import { spawnSync } from 'node:child_process';
import { join } from 'node:path';
import { test as base } from '@playwright/test';
import { here, launch, serve, watch } from './lib.mjs';

export { expect } from '@playwright/test';
const PORT = { chromium: 8471, firefox: 8472, webkit: 8473 };

// One browser profile per browser, kept between runs: a disc is 400 MB to copy.
export const test = base.extend({
  server: [async ({ browserName }, use) => {
    // WebKit on Linux has no WebGL in workers; everything but the picture can be tested all the same.
    const server = await serve({ port: PORT[browserName], anyway: browserName === 'webkit' });
    await use(server);
    server.close();
  }, { scope: 'worker' }],
  serviceWorkers: ['block', { option: true }],
  profile: [null, { option: true }],
  context: async ({ browserName, serviceWorkers, profile }, use) => {
    const folder = join(here, 'out', `${profile || 'profile'}-${browserName}`);
    if (profile) {
      rmSync(folder, { recursive: true, force: true });
    }
    mkdirSync(folder, { recursive: true });
    const context = await launch(browserName, folder, { serviceWorkers, acceptDownloads: true });
    await use(context);
    await Promise.race([context.close(), new Promise((r) => setTimeout(r, 5000))]);
    spawnSync('pkill', ['-KILL', '-f', folder]);
  },
  lines: async ({}, use, info) => {
    const lines = [];
    await use(lines);
    await info.attach('console', { body: lines.join('\n'), contentType: 'text/plain' });
  },
  page: async ({ context, lines }, use) => {
    const page = context.pages()[0] || await context.newPage();
    watch(page, lines);
    await use(page);
  },
});

export const text = (path) => readFileSync(path, 'utf8');
