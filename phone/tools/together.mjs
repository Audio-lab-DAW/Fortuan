// The whole way in one go: Fortuan, the server on this computer, and the page in a real browser whose microphone hears what the speaker plays.
//   node tools/together.mjs PATH/fortuan_native_room_test      (needs ffmpeg and Chrome, see test.mjs)
import { spawn, execFileSync } from 'node:child_process';
import { mkdtempSync } from 'node:fs';
import { tmpdir } from 'node:os';
import puppeteer from 'puppeteer-core';

const PORT = 8792, wait = ms => new Promise(r => setTimeout(r, ms)), out = mkdtempSync(tmpdir() + '/together-');
const dev = spawn('npx', ['wrangler', 'dev', '--port', PORT, '--ip', '127.0.0.1'], { cwd: new URL('..', import.meta.url), detached: true, stdio: 'ignore' });
let code = 1, browser;
try {
  for (let i = 0; ; i++) { try { if ((await fetch(`http://127.0.0.1:${PORT}/`)).ok) break; } catch { if (i > 100) throw new Error('the server did not start'); } await wait(250); }
  const app = spawn(process.argv[2], ['--out', out, '--theme', 'flat', '--phone', `http://127.0.0.1:${PORT}`], { cwd: process.argv[2].replace(/[^/]*$/, '') || '.', stdio: ['ignore', 'pipe', 'inherit'] });
  const ended = new Promise(r => app.on('exit', r));
  const address = await new Promise((r, no) => { let s = ''; app.stdout.on('data', d => { process.stdout.write(d); s += d; const m = s.match(/address (\S+)\n/); if (m) r(m[1]); }); app.on('exit', () => no(new Error('Fortuan ended'))); });
  execFileSync('ffmpeg', ['-v', 'error', '-y', '-f', 's16le', '-ar', '48000', '-ac', '1', '-i', out + '/phone.raw', out + '/phone.wav']);
  browser = await puppeteer.launch({ executablePath: process.env.CHROME || '/usr/bin/google-chrome', args: ['--no-sandbox', '--use-fake-ui-for-media-stream', '--use-fake-device-for-media-stream', `--use-file-for-fake-audio-capture=${out}/phone.wav`] });
  const page = await browser.newPage();
  await page.goto(address); await page.waitForSelector('button'); await page.click('button');
  const from = Date.now();                                                     // the microphone's 15 s begin
  await page.waitForFunction(() => document.querySelector('main button')?.textContent === 'Measure');
  await wait(15000 - (Date.now() - from));                                     // and begin again: now the sound comes 2 s after Measure
  await page.click('main button');
  code = await ended;
  console.log('the page says:', await page.$eval('h1', e => e.textContent), '\npicture:', out + '/together.png');
} finally { await browser?.close(); process.kill(-dev.pid); }
process.exit(code);
