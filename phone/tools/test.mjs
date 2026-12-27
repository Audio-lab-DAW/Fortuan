// The server and the page in a real browser, with a made-up microphone, and Fortuan's side played by this test:
//   npm install && npm test      (needs Chrome: CHROME=/path, and puppeteer-core in tools/ or above)
import { test, before, after } from 'node:test';
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { lock, b64url } from '../public/lock.js';

const PORT = 8791, BASE = `http://127.0.0.1:${PORT}`, wait = ms => new Promise(r => setTimeout(r, ms));
let dev;
before(async () => {
  dev = spawn('npx', ['wrangler', 'dev', '--port', PORT, '--ip', '127.0.0.1'], { cwd: new URL('..', import.meta.url), detached: true, stdio: 'ignore' });
  for (let i = 0; i < 120; i++) { try { if ((await fetch(BASE + '/')).ok) return; } catch { /* not yet */ } await wait(250); }
  throw new Error('the server did not start');
});
after(() => { try { process.kill(-dev.pid); } catch { /* gone */ } });

const fresh = () => b64url(crypto.getRandomValues(new Uint8Array(16)));
async function app(code) {   // Fortuan's side
  const k = await lock(code, 2);
  let next = 0, phone = 0;
  return {
    get phone() { return phone; },
    async pull() {
      const r = await fetch(`${BASE}/api/pull/${k.room}?after=${next}&phone=${phone}`), b = await r.arrayBuffer(), v = new DataView(b), got = [];
      next = v.getUint32(0, true); phone = v.getUint32(4, true);
      for (let at = 8; at < b.byteLength;) { const n = v.getUint32(at, true); got.push(await k.open(b.slice(at + 4, at + 4 + n))); at += 4 + n; }
      return got.map(m => m && (m.kind ? m : JSON.parse(new TextDecoder().decode(m.body))));
    },
    push: async o => (await fetch(`${BASE}/api/push/${k.room}`, { method: 'POST', body: await k.close(0, new TextEncoder().encode(JSON.stringify(o))) })).status
  };
}

test('a code nobody asks for is refused', async () => {
  const k = await lock(fresh()), ws = new WebSocket(`ws://127.0.0.1:${PORT}/api/phone/${k.room}`);
  assert.equal(await new Promise(r => { ws.onclose = e => r(e.code); }), 4404);
});
test('other addresses and too much at once are refused', async () => {
  assert.equal((await fetch(BASE + '/api/pull/short')).status, 404);
  const k = await lock(fresh());
  assert.equal((await fetch(`${BASE}/api/push/${k.room}`, { method: 'POST', body: new Uint8Array(70000) })).status, 413);
  assert.equal((await fetch(`${BASE}/api/push/${k.room}`, { method: 'POST', body: new Uint8Array(70) })).status, 409);
});
test('an old parcel played again is not opened', async () => {
  const c = fresh(), a = await lock(c, 1), b = await lock(c, 2), p = await a.close(0, new Uint8Array([1, 2, 3]));
  assert.ok(await b.open(p.buffer)); assert.equal(await b.open(p.buffer), null);
  assert.equal(await (await lock(fresh(), 2)).open((await a.close(0, new Uint8Array(1))).buffer), null);
});
test('the page: allow, hello, words, sound without a gap, buttons, goodbye', { timeout: 60000 }, async () => {
  const { default: puppeteer } = await import('puppeteer-core');
  const b = await puppeteer.launch({ executablePath: process.env.CHROME || '/usr/bin/google-chrome', args: ['--no-sandbox', '--use-fake-ui-for-media-stream', '--use-fake-device-for-media-stream', '--autoplay-policy=no-user-gesture-required'] });
  try {
    const code = fresh(), me = await app(code), page = await b.newPage(), errors = [];
    page.on('pageerror', e => errors.push(e.message)); page.on('console', m => m.type() === 'error' && errors.push(m.text()));
    await page.setViewport({ width: 390, height: 780, isMobile: true, hasTouch: true, deviceScaleFactor: 2 });
    const shot = n => process.env.SHOTS && page.screenshot({ path: `${process.env.SHOTS}/${n}.png` }), h1 = () => page.$eval('h1', e => e.textContent);
    const first = me.pull();
    await page.goto(`${BASE}/#${code}`); await page.waitForSelector('button'); await shot('1-allow');
    await page.click('button');
    let got = await first; while (!got.some(m => m?.hello)) got = await me.pull();
    assert.equal(me.phone, 1); assert.ok(got.find(m => m?.hello).rate >= 8000); assert.equal(got.find(m => m?.hello).processed, false);
    const state = { step: 'ready', spot: 1, ok: [true, false, false, false, false], at: [[.5, .58], [.3, .58], [.7, .58], [.33, .35], [.67, .35]], speakers: 2, title: 'Move phone to spot 2', text: '0.35 m left of spot 1, 1.2 m high', bad: false, again: true, apply: false };
    assert.equal(await me.push({ state }), 204); await page.waitForFunction(() => document.querySelector('h1').textContent.startsWith('Move')); await shot('2-ready');
    assert.equal(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth && document.documentElement.scrollHeight <= innerHeight), true);
    await page.tap('main button'); got = await me.pull(); assert.equal(got[0].do, 'measure');
    await me.push({ rec: 7 }); await me.push({ state: { ...state, step: 'run', title: 'Measuring', text: 'Keep phone still' } }); await me.push({ at: .4 });
    let next = 0;
    while (next < 48000) for (const m of await me.pull()) { const v = new DataView(m.body.buffer, m.body.byteOffset, m.body.byteLength); assert.equal(v.getUint32(0, true), 7); assert.equal(v.getUint32(4, true), next); next += (m.body.byteLength - 8) / 2; }
    await shot('3-measuring'); assert.equal(await h1(), 'Measuring');
    await me.push({ quit: 1 }); await me.push({ state: { ...state, step: 'done', spot: 0, ok: [true, true, true, true, true], title: 'All spots measured', text: 'Apply, then listen', apply: true } });
    await page.waitForFunction(() => document.querySelector('h1').textContent.startsWith('All')); await shot('4-done');
    await me.push({ bye: 1 }); await page.waitForFunction(() => document.querySelector('h1').textContent === 'Done'); await shot('5-bye');
    assert.deepEqual(errors, []);
  } finally { await b.close(); }
});
