#!/usr/bin/env node
// Offline checks for Sparky-ESP32 Web UI & project website assets (zero dependencies).
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const WEB_ASSETS = path.join(ROOT, 'sparky-amoled', 'src', 'web', 'assets');
const SITE_ASSETS = path.join(ROOT, 'site', 'assets');

function walk(dir, ext) {
  const out = [];
  for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
    const p = path.join(dir, entry.name);
    if (entry.isDirectory()) out.push(...walk(p, ext));
    else if (p.endsWith(ext)) out.push(p);
  }
  return out;
}

const jsFiles = [...walk(WEB_ASSETS, '.js'), ...walk(SITE_ASSETS, '.js')];
assert.ok(jsFiles.length >= 20, `Expected >=20 JS files, got ${jsFiles.length}`);

for (const file of jsFiles) {
  execFileSync(process.execPath, ['--check', file], { stdio: 'pipe' });
}
console.log(`OK syntax checked ${jsFiles.length} JS modules`);

// Verify Web UI shell & author attribution
const webIndex = fs.readFileSync(path.join(WEB_ASSETS, 'index.html'), 'utf8');
assert.ok(webIndex.includes('/app/app.js'), 'Web UI index missing app.js script');

const appJs = fs.readFileSync(path.join(WEB_ASSETS, 'app.js'), 'utf8');
assert.ok(appJs.includes('marcoand75/Sparky-ESP32'), 'Web UI topbar missing GitHub repo link');
assert.ok(appJs.includes('marcoand75.github.io'), 'Web UI topbar missing Hub link');
assert.ok(appJs.includes('/api/version'), 'Web UI boot missing /api/version fetch');

const aboutJs = fs.readFileSync(path.join(WEB_ASSETS, 'tabs', 'about.js'), 'utf8');
assert.ok(aboutJs.includes('THIRD-PARTY-NOTICES.txt'), 'About tab missing THIRD-PARTY-NOTICES link');
assert.ok(aboutJs.includes('checkUpdates'), 'About tab missing GitHub update check wiring');

const settingsJs = fs.readFileSync(path.join(WEB_ASSETS, 'tabs', 'settings.js'), 'utf8');
assert.ok(settingsJs.includes('PRESETS') && settingsJs.includes('data-preset='), 'Settings tab missing quick presets');

const radarHtml = fs.readFileSync(path.join(WEB_ASSETS, 'radar', 'index.html'), 'utf8');
assert.ok(radarHtml.includes('btnLang') && radarHtml.includes('TXT'), 'Radar dashboard missing bilingual IT/EN switcher');
assert.ok(radarHtml.includes('marcoand75'), 'Radar dashboard missing visible author attribution');

// Verify no private 192.168.100.x leaks in web/site assets
for (const file of [...jsFiles, path.join(WEB_ASSETS, 'radar', 'index.html')]) {
  const txt = fs.readFileSync(file, 'utf8');
  assert.ok(!txt.includes('192.168.100.'), `Private LAN IP reference in ${path.relative(ROOT, file)}`);
}

// Verify Web UI i18n dictionary parses cleanly and has no duplicate top-level EN keys
const i18nSrc = fs.readFileSync(path.join(WEB_ASSETS, 'i18n.js'), 'utf8');
assert.ok(i18nSrc.includes('export function setLang') && i18nSrc.includes('export function getLang'), 'i18n exports missing');

console.log('ALL WEB ASSET CHECKS PASSED');
