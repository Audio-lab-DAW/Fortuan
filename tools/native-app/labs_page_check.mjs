// A Lab's real page in Chromium, wired to the app's own side of it (native/app/labs): is it ready, does it sound, are picks kept?
//   node labs_page_check.mjs <labs_test program> <settings folder with labs/<id>/site> <id> [shot.png]
import { spawn } from 'node:child_process';
import { readFileSync, existsSync, statSync } from 'node:fs';
import { createRequire } from 'node:module';
import { createInterface } from 'node:readline';
const { chromium } = createRequire(process.env.PLAYWRIGHT || '/opt/node22/lib/node_modules/')('playwright');
const [prog, dir, id, shot] = process.argv.slice(2), raw = '/tmp/labs-page.f32', here = new URL('.', import.meta.url).pathname;
const desk = spawn(prog, ['--page', dir, id, raw], { stdio: ['pipe', 'pipe', 'inherit'] });
const b = await chromium.launch({ args: ['--autoplay-policy=no-user-gesture-required'] }), p = await b.newPage({ viewport: { width: 1234, height: 985 } });
const errs = []; p.on('pageerror', e => errs.push(String(e))); p.on('console', m => m.type() === 'error' && !/ERR_|Failed to load/.test(m.text()) && errs.push(m.text()));
await p.exposeFunction('__toLab', t => { desk.stdin.write(t + '\n') });
await p.addInitScript(`window.webkit={messageHandlers:{lab:{postMessage:t=>window.__toLab(t)}}};window.__LAB={sound:${id === 'sound'},rate:48000};\n` + readFileSync(here + '../../native/app/labs/lab_page.js', 'utf8'));
await p.route('**/*', r => { const u = new URL(r.request().url()); if (u.host !== 'lab.test') return r.abort(); const f = `${dir}/labs/${id}/site${u.pathname === '/' ? '/index.html' : u.pathname}`; return existsSync(f) ? r.fulfill({ path: f }) : r.fulfill({ status: 404, body: '' }) });
createInterface({ input: desk.stdout }).on('line', l => p.evaluate(l).catch(() => {}));
await p.goto('https://lab.test/index.html');
const wait = ms => new Promise(r => setTimeout(r, ms));
await wait(+(process.env.WAIT || 4000));
for (const k of (process.env.KEYS || '').split(',').filter(Boolean)) { if (/^\d+ms$/.test(k)) await wait(parseInt(k)); else if (k[0] === '#') await p.click(k); else await p.keyboard.press(k) }
if (shot) await p.screenshot({ path: shot });
const text = (await p.evaluate(() => document.body.innerText)).slice(0, 700);
await b.close(); desk.stdin.end(); await new Promise(r => desk.on('exit', r));
const a = existsSync(raw) && statSync(raw).size ? new Float32Array(readFileSync(raw).buffer.slice(0)) : new Float32Array(0);
let peak = 0, sum = 0; for (const v of a) { peak = Math.max(peak, Math.abs(v)); sum += v * v }
console.log(JSON.stringify({ errs, frames: a.length, peak, rms: Math.sqrt(sum / Math.max(1, a.length)) }), '\n' + text);
