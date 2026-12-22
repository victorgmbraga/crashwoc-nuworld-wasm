import { defineConfig } from '@playwright/test';

export default defineConfig({
  testMatch: '*.spec.mjs',
  outputDir: 'out/results',
  timeout: 90000,
  workers: 1, // the game wants the machine for itself: most have no GPU
  retries: 0,
  reporter: [['list'], ['json', { outputFile: 'out/report.json' }]],
  projects: ['chromium', 'firefox', 'webkit'].map((name) => ({ name, use: { browserName: name } })),
});
