// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// Draws the artwork set: node render.mjs <output folder> [name...]
// Writes <name>.svg and, when playwright-core is installed where node finds it, <name>.png through an installed Edge or Chrome.
import fs from 'node:fs';
import * as kit from './kit.mjs';
import { scenes } from './scenes.mjs';

const [out, ...only] = process.argv.slice(2);
if (!out) {
  console.error('usage: node render.mjs <output folder> [name...]');
  process.exit(2);
}
fs.mkdirSync(out, { recursive: true });
const { chromium } = await import('playwright-core').catch(() => ({}));
const browser = await chromium?.launch({ channel: process.platform === 'win32' ? 'msedge' : 'chrome', headless: true });
for (const [name, { w = 1024, h = 1024, draw, clear }] of Object.entries(scenes)) {
  if (only.length && !only.includes(name)) continue;
  kit.reset();
  const svg = kit.svg(draw(), w, h);
  fs.writeFileSync(`${out}/${name}.svg`, svg);
  if (!browser) continue;
  const page = await browser.newPage({ viewport: { width: w, height: h } });
  await page.setContent(`<body style="margin:0;background:transparent">${svg}</body>`);
  await page.waitForTimeout(150);
  await page.screenshot({ path: `${out}/${name}.png`, omitBackground: Boolean(clear) });
  await page.close();
}
await browser?.close();
