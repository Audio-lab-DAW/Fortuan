// The phone's page in a real browser (Chromium) against the app: node phone_page.mjs <fortuan_native_phone_test> <out folder>
// Three sizes: a phone, a foldable that is open, a tablet. What a finger does there is checked in the app's own values.
import { spawn } from 'node:child_process';
import { createRequire } from 'node:module';
const { chromium } = createRequire(import.meta.url)('playwright');
const [, , bin, out] = process.argv, port = 24310 + Math.floor(Math.random() * 40);
let bad = 0;
const check = (ok, what) => { console.log(ok ? 'ok  ' : 'FAIL', 'phone page:', what); if (!ok) ++bad; };
const app = spawn(bin, ['--out', out, '--serve', String(port)], { stdio: ['pipe', 'pipe', 'inherit'] });
let said = '';
const want = [];
app.stdout.on('data', (d) => { said += d; for (let i; (i = said.indexOf('\n')) >= 0;) { const l = said.slice(0, i); said = said.slice(i + 1); const w = want.findIndex((x) => l.startsWith(x.s)); if (w >= 0) want.splice(w, 1)[0].ok(l.slice(want.length >= 0 ? l.indexOf(' ') + 1 : 0)); } });
const line = (s) => new Promise((ok, no) => { want.push({ s, ok }); setTimeout(() => no(new Error('no answer: ' + s)), 30000); });
const ask = (cmd, s) => { const p = line(s); app.stdin.write(cmd + '\n'); return p; };
const state = async () => JSON.parse(await ask('state', 'state'));
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const opened = await line('open');
check(opened.startsWith('1'), 'the app listens');
const browser = await chromium.launch();
const errors = [];
try {
  const sizes = { side: { width: 780, height: 390 }, phone: { width: 390, height: 780 }, fold: { width: 840, height: 740 }, tablet: { width: 1180, height: 760 } };
  for (const [name, viewport] of Object.entries(sizes)) {
    const ctx = await browser.newContext({ viewport, hasTouch: true, isMobile: true, deviceScaleFactor: 2 });
    const page = await ctx.newPage();
    page.on('pageerror', (e) => errors.push(String(e)));
    page.on('console', (m) => { if (m.type() === 'error') errors.push(m.text()); });
    await page.goto(`http://localhost:${port}/`);
    await page.waitForFunction(() => /^\d{4}$/.test(document.querySelector('#code').textContent));
    const code = await page.textContent('#code');
    if (name === 'phone') await page.screenshot({ path: `${out}/page-ask.png` });
    check((await ask('allow', 'code')) === code, `${name}: both screens show the same number`);
    await page.waitForFunction(() => document.querySelector('#over').classList.contains('off'));
    await sleep(400);
    for (const p of ['knobs', 'window', 'keys', 'mix']) {
      await page.click(`#tabs button[data-p=${p}]`);
      await sleep(p === 'window' ? 1200 : 350);
      await page.screenshot({ path: `${out}/page-${name}-${p}.png` });
      const wide = await page.evaluate(() => document.documentElement.scrollWidth > innerWidth + 1);
      check(!wide, `${name}, ${p}: nothing sticks out`);
      if (p === 'knobs') check(await page.evaluate(() => [...document.querySelectorAll('.knob')].every((k) => k.querySelector('.n').getBoundingClientRect().bottom <= k.querySelector('.t').getBoundingClientRect().top + 1)), `${name}: a knob's name and value have room`);
      if (p === 'window') check(await page.evaluate(() => { const i = document.querySelector('#shot img'); return i.naturalWidth > 100; }), `${name}: the device's window shows`);
    }
    if (name === 'phone') {
      const drag = async (sel, dx, dy) => { const b = await page.locator(sel).first().boundingBox(); const x = b.x + b.width / 2, y = b.y + b.height / 2; await page.mouse.move(x, y); await page.mouse.down(); await page.mouse.move(x + dx / 2, y + dy / 2, { steps: 4 }); await page.mouse.move(x + dx, y + dy, { steps: 4 }); await page.mouse.up(); await sleep(300); };
      let a = await state();
      await page.click('#tabs button[data-p=mix]');
      await drag('.strip:nth-child(2) .fad', 0, 60);
      let b = await state();
      check(b.volume !== a.volume, `a fader moves the song's (${a.volume.toFixed(2)} to ${b.volume.toFixed(2)})`);
      await page.click('#tabs button[data-p=knobs]');
      await drag('.knob', 0, -70);
      a = await state();
      check(a.knob !== b.knob, `a knob turns ${a.device} (${b.knob.toFixed(2)} to ${a.knob.toFixed(2)})`);
      await ask('mouse 0 0 -1 0', 'mouse');
      await ask('mouse 150 0 -1', 'mouse');
      await sleep(200);
      check(await page.evaluate(() => document.querySelector('#ptr').style.display === 'block'), "the computer's mouse shows on the phone");
      await page.screenshot({ path: `${out}/page-mouse.png` });
    }
    await ctx.close();
    await sleep(200);
  }
  check(!errors.length, 'no errors in the browser ' + errors.slice(0, 3).join(' | '));
} catch (e) { check(false, String(e)); }
await browser.close();
app.stdin.write('quit\n');
await new Promise((r) => { app.on('exit', r); setTimeout(() => { app.kill(); r(); }, 8000); });
console.log(bad ? `FAIL: ${bad} failed` : 'ok: 0 failed');
process.exit(bad ? 1 : 0);
