// Fortuan Native: what a Lab page finds around itself inside Fortuan (Settings > Developer), put in before its own scripts.
// 1 window.claude: the page's database, kept in the synced folder (labs/lab_folder.h). 2 dictation: Fortuan listens. 3 AudioContext: Fortuan's own sound
// output (labs/lab_mixer.h), for pages that say so in LAB.sound. The page itself is the one from the web, unchanged.
(() => {
'use strict';
const LAB = window.__LAB || {}, tell = m => window.webkit.messageHandlers.lab.postMessage(JSON.stringify(m));
// ---- the database: everything saved on the web, with what was picked here and is still on its way on top
let base = {}, outs = [], docs = {}, gotData, count = 0;
const first = new Promise(r => gotData = r), subs = new Set(), copy = x => JSON.parse(JSON.stringify(x));
const when = d => typeof d?.at === 'number' ? d.at : Date.parse(d?.at) || 0;
function mix() {
  const d = { ...base };
  for (const o of outs) {
    if (o.tell) continue;
    const old = d[o.path];
    if (!o.path.startsWith('now/') && old && when(old) > when(o.data) && when(o.data)) continue;   // picked later on another device
    if (o.op === 'delete') delete d[o.path]; else d[o.path] = o.op === 'set' ? o.data : { ...old, ...o.data };
  }
  docs = d;
}
function data(inn, out) {
  try { base = inn ? JSON.parse(inn).docs || {} : {} } catch { return }   // half a file never arrives, but then the next one does
  outs = out.map(t => { try { return JSON.parse(t) } catch { return null } }).filter(Boolean);
  mix(); gotData(); subs.forEach(f => f());
}
function write(op, path, data) {
  if (path.split('/').length % 2) throw Object.assign(Error('A document needs an even path'), { code: 'invalid_argument' });
  const o = { path, op, data: data === undefined ? {} : copy(data), t: Date.now() };
  outs.push(o); mix(); tell({ put: JSON.stringify(o) }); queueMicrotask(() => subs.forEach(f => f()));
}
const shot = (path, d) => ({ id: path.split('/').pop(), exists: d !== undefined, data: () => d === undefined ? undefined : copy(d), metadata: { fromCache: false, hasPendingWrites: false }, ref: doc(path) });
function watch(read, f) {
  let last; const run = () => { const [s, sign] = read(); if (sign !== last) { last = sign; f(s) } };
  first.then(() => { if (!gone) run() }); let gone = false; subs.add(run); return () => { gone = true; subs.delete(run) };
}
function doc(path) {
  const id = path.split('/').pop(), get = () => shot(path, docs[path]);
  return { id, path, get: async () => { await first; return get() }, set: async (d, o) => write(o?.merge ? 'merge' : 'set', path, d), update: async d => write('merge', path, d), delete: async () => write('delete', path, { at: Date.now() }),
    onSnapshot: f => watch(() => [get(), JSON.stringify(docs[path])], f), collection: c => coll(path + '/' + c) };
}
function coll(path, q = {}) {
  const ops = { '==': (a, b) => a === b, '!=': (a, b) => a !== b, '<': (a, b) => a < b, '<=': (a, b) => a <= b, '>': (a, b) => a > b, '>=': (a, b) => a >= b, in: (a, b) => b.includes(a), 'not-in': (a, b) => !b.includes(a), 'array-contains': (a, b) => Array.isArray(a) && a.includes(b) };
  const read = () => {
    let l = Object.entries(docs).filter(([p]) => p.startsWith(path + '/') && !p.slice(path.length + 1).includes('/'));
    for (const [f, o, v] of q.w || []) l = l.filter(([, d]) => ops[o](d[f], v));
    if (q.o) { const [f, dir] = q.o, s = dir === 'desc' ? -1 : 1; l = l.filter(([, d]) => d[f] !== undefined).sort(([, a], [, b]) => a[f] < b[f] ? -s : a[f] > b[f] ? s : 0) }
    if (q.n) l = l.slice(0, q.n);
    const ds = l.map(([p, d]) => shot(p, d));
    return [{ docs: ds, size: ds.length, empty: !ds.length, forEach: f => ds.forEach(f), metadata: { fromCache: false, hasPendingWrites: false } }, JSON.stringify(l)];
  };
  return { path, id: path.split('/').pop(), doc: id => doc(path + '/' + (id ?? Date.now().toString(36) + (++count).toString(36))), add: async d => { const x = coll(path).doc(); await x.set(d); return x },
    get: async () => { await first; return read()[0] }, onSnapshot: f => watch(read, f),
    where: (...w) => coll(path, { ...q, w: [...(q.w || []), w] }), orderBy: (f, d = 'asc') => coll(path, { ...q, o: [f, d] }), limit: n => coll(path, { ...q, n }) };
}
// ---- talking: Fortuan listens (labs_mac.mm), the page gets the words, as it does from Claude's own dictation
const mic = (() => {
  let state = 'idle', had = '', said = false, open = null; const on = { partial: new Set(), final: new Set(), state: new Set() }, ends = [];
  const fire = (k, e) => on[k].forEach(f => { try { f(e) } catch (x) { setTimeout(() => { throw x }) } }), sub = (k, f) => { on[k].add(f); return () => on[k].delete(f) };
  const settle = t => { had = ''; fire('partial', { text: '' }); if (t = t.trim()) { fire('final', { text: (said ? ' ' : '') + t }); said = true } };
  const go = (s, reason) => { if (s === state) return; state = s; fire('state', reason ? { state, reason } : { state }); if (s === 'idle') ends.splice(0).forEach(f => f()) };
  const no = code => Object.assign(Error('Dictation: ' + code), { code });
  function hear(m) {
    if (m.text !== undefined) {   // after a pause it may begin a new text without having closed the one before
      if (had && m.text.length < had.length * .6 && m.text.slice(0, 6).toLowerCase() !== had.slice(0, 6).toLowerCase()) settle(had);
      if (m.done) settle(m.text || had); else { had = m.text; fire('partial', { text: had }) }
    }
    if (m.state === 'listening') { go('listening'); open?.ok(); open = null }
    if (m.state === 'idle') { if (had) settle(had); const r = m.reason || 'stopped'; go('idle', r); open?.no(no(r)); open = null }
  }
  const api = {
    async start(o = {}) {
      if (state === 'finishing') await new Promise(r => ends.push(r));
      if (state === 'listening') return;
      if (open) return open.p;
      const w = {}; w.p = new Promise((ok, bad) => { w.ok = ok; w.no = bad }); open = w; go('starting');
      tell({ mic: 'start', lang: o.language || document.documentElement.lang || navigator.language }); return w.p;
    },
    async stop() { if (state === 'idle') return; const p = new Promise(r => ends.push(r)); if (state === 'listening') go('finishing'); tell({ mic: 'stop' }); return p },
    active: () => state !== 'idle',
    onPartial: f => sub('partial', f), onFinal: f => sub('final', f),
    onState: f => { if (state !== 'idle') queueMicrotask(() => on.state.has(f) && f({ state })); return sub('state', f) },
  };
  return { api: Object.freeze(api), hear };
})();
const names = {
  db: { doc, collection: c => coll(c) },
  // "the round is finished": told by Fortuan Link, from the page's place on the web
  comments: { anchorFor: async () => null, sendToClaude: async m => { const o = { tell: String(m?.text || '').slice(0, 4000), t: Date.now() }; if (o.tell) tell({ put: JSON.stringify(o) }) } },
  ...(LAB.mic ? { dictation: mic.api } : {}),
};
Object.defineProperty(window, 'claude', { value: Object.freeze({ use: async n => names[n] || null, fortuan: true }), enumerable: true });

// ---- the sound. Each context has its own mixer at its own rate; the one that started something last is heard.
const ctxs = new Map();
if (LAB.sound) {
  let nid = 0;
  const b64 = f => { const u = new Uint8Array(f.buffer, f.byteOffset, f.byteLength); let s = ''; for (let i = 0; i < u.length; i += 32768) s += String.fromCharCode.apply(null, u.subarray(i, i + 32768)); return btoa(s) };
  const STEP = 196608;
  class Param {
    constructor(g) { this.g = g; this._v = 1; this.defaultValue = 1 }
    _say(...o) { this.g.context._send(o); return this }
    get value() { return this._v } set value(v) { this._v = +v; this._say('v', this.g.id, 3, +v, 0, 0) }
    setValueAtTime(v, t) { this._v = +v; return this._say('v', this.g.id, 0, +v, t, 0) }
    linearRampToValueAtTime(v, t) { this._v = +v; return this._say('v', this.g.id, 1, +v, t, 0) }
    exponentialRampToValueAtTime(v, t) { return this.linearRampToValueAtTime(v, t) }
    setTargetAtTime(v, t, c) { this._v = +v; return this._say('v', this.g.id, 2, +v, t, c) }
    cancelScheduledValues(t) { return this._say('x', this.g.id, t) }
  }
  class Gain {   // goes to one place, the last it was connected to
    constructor(c) { this.context = c; this.id = ++nid; this.gain = new Param(this); c._send(['g', this.id, -1]); c._gone.register(this, ['fg', this.id]) }
    connect(to) { this._to = to; this.context._send(['r', this.id, to.id]); return to }
    disconnect() { this._to = null; this.context._send(['r', this.id, -1]) }
  }
  class Source {
    constructor(c) { this.context = c; this.id = ++nid; this.buffer = null; this.loop = false; this.loopStart = this.loopEnd = 0; this.onended = null }
    connect(to) { this._to = to; return to } disconnect() { this.stop(0) }
    start(t = 0, off = 0) { if (!this.buffer || !this._to || this._on) return; this._on = true; const c = this.context, b = c._over(this.buffer); c._live.set(this.id, this); c._send(['s', this.id, b, this._to.id, t, off, this.loop, this.loopStart, this.loopEnd]) }
    stop(t = 0) { if (this._on) this.context._send(['e', this.id, t]) }
    addEventListener(n, f) { if (n === 'ended') this.onended = f }
  }
  class Context extends EventTarget {
    constructor(o = {}) {
      super(); this.id = ++nid; this.sampleRate = o.sampleRate || LAB.rate || 48000; this.state = 'running'; this.destination = { id: 0, context: this, maxChannelCount: 2 }; this.baseLatency = this.outputLatency = 0; this.onstatechange = null;
      this._clock = this._at = this._shown = 0; this._live = new Map(); this._bufs = new WeakMap(); this._list = []; this._due = false; this._off = new OfflineAudioContext(2, 1, this.sampleRate); this._gone = new FinalizationRegistry(o => this.state !== 'closed' && this._send(o));
      ctxs.set(this.id, this); tell({ open: this.id, rate: this.sampleRate });
    }
    _send(o) { this._list.push(o); if (!this._due) { this._due = true; queueMicrotask(() => { this._due = false; this._flush() }) } }
    _flush() { if (this._list.length) tell({ c: this.id, ops: JSON.stringify(this._list.splice(0)) }) }
    // a sound goes over once: the first time it is played, a long one as soon as it is loaded
    _over(b) {
      if (this._bufs.has(b)) return this._bufs.get(b);
      const id = ++nid, ch = Math.min(2, b.numberOfChannels); this._bufs.set(b, id); this._gone.register(b, ['fb', id]);
      this._send(['b', id, ch, b.length, b.sampleRate]); this._flush();
      for (let c = 0; c < ch; c++) { const d = b.getChannelData(c); for (let i = 0; i < d.length; i += STEP) tell({ c: this.id, b: id, ch: c, at: i, v: b64(d.subarray(i, i + STEP)) }) }
      return id;
    }
    get currentTime() { const t = this._clock + (this._at ? Math.min(.25, (performance.now() - this._at) / 1000) : 0); return this._shown = Math.max(this._shown, t) }
    createGain() { return new Gain(this) } createBufferSource() { return new Source(this) } createBuffer(c, n, r) { return this._off.createBuffer(c, n, r) }
    decodeAudioData(a, y, n) { const p = this._off.decodeAudioData(a).then(b => { if (b.length > 480000 && this.state !== 'closed') this._over(b); return b }); if (y) p.then(y, n); return p }
    resume() { return Promise.resolve() } suspend() { return Promise.resolve() }
    close() { this.state = 'closed'; ctxs.delete(this.id); tell({ close: this.id }); return Promise.resolve() }
  }
  window.AudioContext = window.webkitAudioContext = Context;
}
Object.defineProperty(window, '__lab', { value: Object.freeze({
  data, mic: mic.hear,
  tick(id, t, ended) {
    const c = ctxs.get(id); if (!c) return; c._clock = t; c._at = performance.now();
    for (const e of ended) { const s = c._live.get(e); if (s) { c._live.delete(e); try { s.onended?.({ target: s }) } catch (x) { setTimeout(() => { throw x }) } } }
  },
}) });
tell({ hello: 1 });
})();
