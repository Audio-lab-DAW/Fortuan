import { lock } from './lock.js';

const main = document.getElementById('main'), link = document.getElementById('link'), level = document.getElementById('level');
const code = location.hash.slice(1), key = await lock(code);
let ws = null, ctx = null, stream = null, take = -1, sample = 0, say = null, tries = 0, over = '', known = false, line = Promise.resolve(), screen = '';

const el = (tag, words, cls) => { const e = document.createElement(tag); if (words != null) e.textContent = words; if (cls) e.className = cls; return e; };
const button = (words, run, cls) => { const b = el('button', words, cls); b.onclick = run; return b; };
const show = (...x) => main.replaceChildren(...x);
const end = (title, why) => { over = title; ws?.close(); ctx?.close(); stream?.getTracks().forEach(t => t.stop()); ctx = stream = null; level.hidden = true; link.textContent = ''; link.className = ''; show(el('h1', title), el('p', why)); };

// one after another, in the order they were said
const send = (kind, body) => { line = line.then(async () => { if (ws?.readyState === 1) ws.send(await key.close(kind, body)); }); return line; };
const tell = o => send(0, new TextEncoder().encode(JSON.stringify(o)));

function sound(x) {
  let top = 0;
  for (const v of x) top = Math.max(top, Math.abs(v));
  level.firstChild.style.transform = `scaleX(${Math.max(0, Math.min(1, 1 + 20 * Math.log10(top + 1e-6) / 60))})`;
  if (take < 0) return;
  const p = new ArrayBuffer(8 + 2 * x.length), v = new DataView(p);
  v.setUint32(0, take, true); v.setUint32(4, sample, true);
  for (let i = 0; i < x.length; i++) v.setInt16(8 + 2 * i, Math.max(-32768, Math.min(32767, Math.round(x[i] * 32768))), true);
  sample += x.length;
  send(1, p);
}

function connect() {
  ws = new WebSocket(`${location.protocol === 'http:' ? 'ws' : 'wss'}://${location.host}/api/phone/${key.room}`);
  ws.binaryType = 'arraybuffer';
  const me = ws;
  let inbox = Promise.resolve();
  ws.onopen = () => {
    tries = 0; link.textContent = 'Connected'; link.className = 'on';
    const s = stream?.getAudioTracks()[0]?.getSettings() ?? {};
    tell({ hello: 1, rate: ctx.sampleRate, processed: !!(s.echoCancellation || s.noiseSuppression || s.autoGainControl) });
  };
  ws.onmessage = e => { inbox = inbox.then(async () => { const m = await key.open(e.data); if (m?.kind === 0) heard(JSON.parse(new TextDecoder().decode(m.body))); }); };
  ws.onclose = e => {
    if (ws !== me || over) return;
    take = -1; link.textContent = 'Connecting…'; link.className = '';
    if (e.code === 4404 && !known) return end('Code is old', 'Open a new one in Fortuan, then scan again.');
    if (e.code === 4409) return end('Another phone took over', 'Scan again to use this one.');
    if (++tries > 12) return end('No connection', 'Check internet on phone and computer, then scan again.');
    setTimeout(connect, Math.min(4000, 300 * tries));
  };
}

function heard(m) {
  known = true;
  if (m.bye) return end('Done', 'You can close this page.');
  if (m.rec != null) { take = m.rec; sample = 0; ctx.resume(); return; }
  if (m.quit) { take = -1; return; }
  if (m.at != null) { main.querySelector('.ring')?.style.setProperty('--p', Math.round(m.at * 100) + '%'); return; }
  if (m.state) { say = m.state; draw(); }
}

// say: {step: "ready" | "run" | "done", spot, count, ok: [bool...], at: [[x, y]...] in 0..1, speakers: 1 | 2, title, text, bad, again, apply}
function draw() {
  const now = JSON.stringify(say);
  if (now === screen) return;
  screen = now;
  const s = say, h = el('h1', s.title), p = el('p', s.text, s.bad ? 'bad' : '');
  if (s.step === 'run') { const r = el('div', 'Spot ' + (s.spot + 1), 'ring'); return show(r, h, p, button('Stop', () => tell({ do: 'stop' }), 'two')); }
  const map = el('div', null, 'map');
  for (const x of s.speakers === 1 ? [.5] : [.32, .68]) { const u = el('u'); u.style.left = x * 100 + '%'; map.append(u); }
  s.at.forEach(([x, y], i) => { const b = el('i', s.ok[i] ? '✓' : i + 1, s.ok[i] ? 'ok' : i === s.spot && s.step === 'ready' ? 'now' : ''); b.style.left = x * 100 + '%'; b.style.top = y * 100 + '%'; map.append(b); });
  const b = [];
  if (s.step === 'ready') b.push(button('Measure', () => tell({ do: 'measure' })));
  if (s.apply) b.push(button('Apply', () => tell({ do: 'apply' }), s.step === 'ready' ? 'two' : ''));
  if (s.again) b.push(button('Measure last spot again', () => tell({ do: 'again' }), 'two'));
  show(map, h, p, ...b);
}

async function allow() {
  show(el('h1', 'Allow microphone'), el('p', 'Your phone asks for it now.'));
  try {
    ctx = new AudioContext();
    ctx.resume();   // within the tap, or an iPhone keeps it silent
    stream = await navigator.mediaDevices.getUserMedia({ audio: { echoCancellation: false, noiseSuppression: false, autoGainControl: false, channelCount: 1 } });
    await ctx.audioWorklet.addModule('listen.js');
    const node = new AudioWorkletNode(ctx, 'listen', { numberOfOutputs: 0 });
    node.port.onmessage = e => sound(e.data);
    ctx.createMediaStreamSource(stream).connect(node);
    stream.getAudioTracks()[0].onended = () => { if (!over) end('Microphone stopped', 'Scan again to go on.'); };
  } catch (e) {
    ctx?.close(); ctx = null; stream?.getTracks().forEach(t => t.stop()); stream = null;
    const no = e.name === 'NotAllowedError';
    return show(el('h1', no ? 'Microphone is blocked' : 'No microphone'), el('p', no ? 'Allow it for this page in browser settings, then try again.' : 'Another app may be using it. Close it, then try again.'), button('Try again', allow));
  }
  level.hidden = false;
  show(el('h1', 'Connecting…'));
  connect();
  awake();
}

// a screen that goes dark stops the microphone
async function awake() { try { if (ctx && !over && document.visibilityState === 'visible') await navigator.wakeLock?.request('screen'); } catch { /* not everywhere */ } }
document.addEventListener('visibilitychange', () => { awake(); if (document.visibilityState === 'visible') ctx?.resume(); });
addEventListener('hashchange', () => location.reload());

if (!key) end('Scan a code', 'In Fortuan, open Room correction and choose Your phone as input.');
else if (!navigator.mediaDevices?.getUserMedia || !window.AudioWorkletNode) end('Browser too old', 'Open this link in Safari or Chrome.');
else show(el('h1', 'Use this phone as microphone'), el('p', 'For room correction in Fortuan on your computer.'), button('Allow microphone', allow));
