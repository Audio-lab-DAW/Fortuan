import test, { after } from 'node:test'; import assert from 'node:assert/strict'; import { readFileSync, readdirSync } from 'node:fs'; import { fileURLToPath } from 'node:url';
import { choose, settled } from '../public/choose.js'; import { gist } from '../desk/gist.js';
import { add } from './lessons.mjs'; import { symbols, symbolise, group } from '../desk/crashes.js'; import worker from '../src/worker.js';
const themes = JSON.parse(readFileSync(new URL('../desk/themes.json', import.meta.url))), now = 1e12;
const a = (id, text, more = {}) => ({ id, at: now - 1000, src: 'x', text, more: '', used: '', votes: {}, ...more });
test('a clear question is settled, a split or young one is not', () => { assert(settled({ y: 90, n: 10 })); assert(!settled({ y: 50, n: 50 })); assert(!settled({ y: 9, n: 0 })); });
test('settled questions are never shown', () => { for (let i = 0; i < 200; i++) assert.equal(choose([{ id: 'a' }, { id: 'b' }], { a: { y: 90, n: 10 } }, 1)[0].id, 'b'); });
test('repeats count once, the rest waits for a reader', () => {
  const g = gist([a('1', 'My VST3 folder is not found'), a('2', 'my vst3 folder is NOT found!'), a('3', 'Pre-fader sends please')], themes, [], { now });
  assert.equal(g.repeats, 1); assert.equal(g.points[0].id, 'plug'); assert.deepEqual(g.loose.map(x => x.id), ['3']);
});
test('a hand-set answer beats its words', () => assert.equal(gist([a('1', 'I love the presets a lot')], themes, [], { now, set: { 1: [] } }).points.length, 0));
test('20,000 answers are grouped within two seconds', () => { const l = Array.from({ length: 20000 }, (_, i) => a('' + i, 'It crashed when I opened song ' + i)), t = Date.now(); gist(l, themes, [], { now }); assert(Date.now() - t < 2000); });

const table = symbols('100 Mixer::draw()\n200 Song::save(int)\n300 crash::onSignal(int)\n400 View::paint()\n500 App::run()\n');
test('addresses become names; return addresses look one byte back', () => {
  const f = symbolise(['Fortuan+0x212', 'Fortuan+0x400', 'libc.so+0x10', 'Fortuan+0x50'], table);
  assert.deepEqual(f.map(x => x.text), ['Song::save(int) +0x12', 'crash::onSignal(int) +0x100', 'libc.so+0x10', 'Fortuan+0x50']);
  assert.equal(symbolise(['Fortuan+0x400'], table)[0].text, 'View::paint() +0x0');
  assert.equal(symbolise(['Fortuan+0x212'])[0].text, 'Fortuan+0x212');
});
test('the same crashes are one group', () => {
  const c = (at, stack, more = {}) => ({ at, kind: 'crash', what: 'SIGSEGV at 0x10', ver: '1.2', build: '7', plat: 'mac-arm64', os: '15', note: '', trail: [], stack, frames: symbolise(stack, table), ...more });
  const g = group([
    c(1, ['Fortuan+0x305', 'Fortuan+0x205', 'Fortuan+0x505'], { note: 'saving' }),
    c(2, ['libc.so+0x1', 'Fortuan+0x210', 'Fortuan+0x510'], { ver: '1.3', trail: Array.from({ length: 10 }, (_, i) => `-${10 - i}.0s step ${i}`) }),
    c(3, ['a.dll+0x1', 'b.dll+0x2']), c(4, ['a.dll+0x9', 'b.dll+0x8']),
    c(5, [], { kind: 'froze', trail: ['-3.0s open Mixer'] }), c(6, ['Fortuan+0x105'], { kind: 'froze', trail: ['-9.5s open Mixer'] })
  ]);
  assert.deepEqual(g.map(x => [x.name, x.count]), [['open Mixer', 2], ['a.dll < b.dll', 2], ['Song::save(int) < App::run()', 2]]);
  const s = g[2]; assert.deepEqual(s.versions, ['1.3 (7)', '1.2 (7)']); assert.equal(s.note, 'saving'); assert.equal(s.trail.length, 8); assert.equal(s.trail.at(-1), '-1.0s step 9');
});

// The worker itself, on a local D1.
process.env.CLOUDFLARE_CF_FETCH_ENABLED = 'false'; process.env.WRANGLER_SEND_METRICS = 'false';
const { getPlatformProxy } = await import('wrangler');
const proxy = await getPlatformProxy({ configPath: fileURLToPath(new URL('../wrangler.jsonc', import.meta.url)), persist: false, remoteBindings: false });
after(() => proxy.dispose());
const DB = proxy.env.DB, sql = (q, ...v) => DB.prepare(q).bind(...v), num = async q => (await sql(q).first()).n;
for (const f of readdirSync(new URL('../migrations/', import.meta.url)).sort())
  for (const q of readFileSync(new URL('../migrations/' + f, import.meta.url), 'utf8').replace(/--.*$/gm, '').split(';')) if (q.trim()) await sql(q).run();
let open = true;
const env = { DB, OWNER_KEY: 'k', WATCH_KEY: 'w', LIMIT: { limit: async () => ({ success: open }) } };
const call = (method, path, body, headers = {}) => worker.fetch(new Request('https://x' + path, { method, body, headers }), env);
const key = { authorization: 'Bearer k' }, none = '00000000-0000-0000-0000-000000000000';
const jpeg = (n = 100) => { const b = new Uint8Array(n).fill(7); b.set([0xff, 0xd8, 0xff]); return b; };
const answer = async () => (await (await call('POST', '/api/answers', JSON.stringify({ text: 'a bug' }))).json()).id;
const put = (id, data = jpeg(), h = {}) => call('PUT', `/api/answers/${id}/picture`, data, { 'content-type': 'image/jpeg', ...h });
const report = v => call('POST', '/api/crashes', typeof v === 'string' ? v : JSON.stringify(v));
const crashes = async (q = '') => (await (await call('GET', '/api/crashes' + q, undefined, key)).json()).crashes;
const refused = async (r, status) => { assert.equal(r.status, status); assert.equal(typeof (await r.json()).error, 'string'); };

test('a topic of one\'s own is kept, any other unknown one is not', async () => {
  for (const area of ['own:Drums', 'nonsense', 'mixer']) await call('POST', '/api/answers', JSON.stringify({ text: 'topic ' + area, area }));
  const rows = (await (await call('GET', '/api/answers', undefined, key)).json()).answers;
  const got = Object.fromEntries(rows.filter(r => r.text.startsWith('topic ')).map(r => [r.text.slice(6), r.area]));
  assert.deepEqual(got, { 'own:Drums': 'own:Drums', nonsense: '', mixer: 'mixer' });
});

test('a crash report is kept, cleaned and cut', async () => {
  const r = await report({ kind: 'crash', what: 'SIGSEGV\u001b at 0x10' + 'x'.repeat(200), up: 12, plat: 'mac-arm64', note: 'n'.repeat(3000),
    stack: ['Fortuan+0x1a', 'bad', 'a+b+0x1', 'Fortuan+0xZZ', 5, ...Array(100).fill('libc+0x2')], trail: Array(90).fill('-1.0s ' + 't'.repeat(120)) });
  const { id } = await r.json(), [c, ...rest] = await crashes();
  assert.equal(rest.length, 0); assert.equal(c.id, id); assert.equal(c.what.length, 80); assert(!c.what.includes('\u001b'));
  assert.equal(c.up, 12); assert.equal(c.note.length, 2000); assert.equal(c.thread, '');
  assert.equal(c.stack[0], 'Fortuan+0x1a'); assert.equal(c.stack.length, 60); assert(c.stack.slice(1).every(s => s === 'libc+0x2'));
  assert.equal(c.trail.length, 80); assert.equal(c.trail[0].length, 100);
  assert.deepEqual(await crashes(`?since=${c.at}&after=${c.id}`), []);
  assert.equal((await report({ kind: 'froze', up: -1, stack: [] })).status, 200);
  assert.equal((await crashes()).find(x => x.kind === 'froze').up, 0);
});
test('bad or too many crash reports are refused', async () => {
  await refused(await report({ kind: 'other' }), 400); await refused(await report('{'), 400); await refused(await report('null'), 400);
  await refused(await report({ kind: 'crash', note: 'x'.repeat(20000) }), 413);
  open = false; await refused(await report({ kind: 'crash' }), 429); open = true;
});
test('the bug watch reads crashes without people\'s words, and nothing else', async () => {
  await report({ kind: 'late', what: '9 sound gaps in 2 min', note: 'my secret', os: 'my os', trail: ['-1.0s play'] });
  const w = { authorization: 'Bearer w' }, t = await (await call('GET', '/api/watch', undefined, w)).text();
  assert(t.includes('9 sound gaps') && t.includes('-1.0s play') && !t.includes('my secret') && !t.includes('my os'));
  for (const p of ['/api/crashes', '/api/answers']) await refused(await call('GET', p, undefined, w), 404);
  await refused(await call('GET', '/api/watch', undefined, key), 404); await refused(await call('GET', '/api/watch'), 404);
});
test('a crash report can be taken back', async () => {
  const { id } = await (await report({ kind: 'crash' })).json();
  assert.deepEqual(await (await call('DELETE', '/api/crashes/' + id)).json(), { gone: true });
  assert.deepEqual(await (await call('DELETE', '/api/crashes/' + id)).json(), { gone: false });
});
test('one picture per fresh answer, read only by the owner', async () => {
  const id = await answer();
  assert.deepEqual(await (await put(id, jpeg(700000))).json(), { ok: true });
  await refused(await put(id), 409);
  const r = await call('GET', `/api/answers/${id}/picture`, undefined, key);
  assert.equal(r.headers.get('content-type'), 'image/jpeg'); assert.equal(r.headers.get('x-content-type-options'), 'nosniff');
  assert.equal(r.headers.get('cache-control'), 'no-store'); assert.match(r.headers.get('content-disposition'), /^attachment/);
  assert.deepEqual(new Uint8Array(await r.arrayBuffer()), jpeg(700000));
  const other = await answer(), rows = (await (await call('GET', '/api/answers', undefined, key)).json()).answers;
  assert.equal(rows.find(a => a.id === id).pic, 700000); assert.equal(rows.find(a => a.id === other).pic, 0);
  assert.equal((await call('GET', `/api/answers/${other}/picture`, undefined, key)).status, 404);
  assert.deepEqual(await (await call('DELETE', '/api/answers/' + id)).json(), { gone: true });
  assert.equal(await num(`SELECT COUNT(*) n FROM pictures WHERE id = '${id}'`), 0);
});
test('other pictures are refused', async () => {
  const id = await answer();
  await refused(await put(id, new TextEncoder().encode('GIF89a')), 400);
  await refused(await put(id, new Uint8Array(0)), 400);
  await refused(await put(id, jpeg(), { 'content-length': '700001' }), 413);
  await refused(await put(id, jpeg(700001)), 413);
  await refused(await put(none), 404);
  await sql('UPDATE answers SET at = ? WHERE id = ?', Date.now() - 16 * 60e3, id).run();
  await refused(await put(id), 403);
  open = false; await refused(await put(id), 429); open = true;
});
test('without the key there is nothing to read', async () => {
  const id = await answer(); await put(id);
  for (const p of ['/api/crashes', '/api/answers', `/api/answers/${id}/picture`]) for (const h of [{}, { authorization: 'Bearer wrong' }])
    assert.equal((await call('GET', p, undefined, h)).status, 404);
});
test('only the newest 450 pictures and 5,000 crashes are kept', async () => {
  const fill = (table, cols, vals, n) => sql(`WITH RECURSIVE i(i) AS (SELECT 1 UNION ALL SELECT i + 1 FROM i WHERE i < ${n}) INSERT INTO ${table} (${cols}) SELECT ${vals} FROM i`).run();
  await sql('DELETE FROM pictures').run(); await sql('DELETE FROM crashes').run();
  await fill('pictures', 'id,at,data', "'p' || i, i, x'ffd8ff'", 450);
  await fill('crashes', 'id,at,kind,what,thread,ver,build,plat,os,gpu,up,now,note,stack,trail', "'c' || i, i, 'crash','','','','','','','',0,'','','[]','[]'", 5000);
  const id = await answer(); await put(id); const { id: c } = await (await report({ kind: 'crash' })).json();
  for (const [t, max, newest, oldest] of [['pictures', 450, id, 'p1'], ['crashes', 5000, c, 'c1']]) {
    assert.equal(await num(`SELECT COUNT(*) n FROM ${t}`), max);
    assert.equal(await num(`SELECT COUNT(*) n FROM ${t} WHERE id = '${newest}'`), 1); assert.equal(await num(`SELECT COUNT(*) n FROM ${t} WHERE id = '${oldest}'`), 0);
  }
});
test('every night old contacts, pictures and crashes go', async () => {
  const day = 864e5, ago = d => Date.now() - d * day;
  await sql('DELETE FROM pictures').run(); await sql('DELETE FROM crashes').run();
  const id = await answer(); await sql("UPDATE answers SET contact = 'me', at = ? WHERE id = ?", ago(366), id).run();
  for (const [n, d] of [['old', 181], ['new', 179]]) await sql("INSERT INTO pictures (id,at,data) VALUES (?, ?, x'ffd8ff')", n, ago(d)).run();
  for (const [n, d] of [['old', 366], ['new', 364]]) await sql("INSERT INTO crashes VALUES (?, ?, 'crash','','','','','','','',0,'','','[]','[]')", n, ago(d)).run();
  await worker.scheduled({}, env);
  assert.equal((await sql('SELECT contact FROM answers WHERE id = ?', id).first()).contact, '');
  for (const t of ['pictures', 'crashes']) assert.deepEqual((await sql(`SELECT id FROM ${t}`).all()).results, [{ id: 'new' }]);
});

const vote = (voter, picks) => call('PUT', '/api/ballot', JSON.stringify({ voter, picks }));
const listed = async () => (await call('GET', '/api/wishes')).json();
const V = n => `00000000-0000-0000-0000-00000000000${n}`, seed = JSON.parse(readFileSync(new URL('../desk/wishes.json', import.meta.url)));
test('only the owner writes wishes, and the starter list is a good one', async () => {
  await refused(await call('PUT', '/api/wishes', JSON.stringify(seed)), 404);
  await refused(await call('PUT', '/api/wishes', '[{"id":"Bad id","title":"x","state":"open"}]', key), 400);
  assert.equal((await call('PUT', '/api/wishes', JSON.stringify(seed), key)).status, 200);
  assert.equal((await listed()).wishes.length, seed.length);
});
test('first counts 3, second 2, third 1, and a new top three replaces the old', async () => {
  await vote(V(1), ['asio', 'score', 'simple']); await vote(V(2), ['score']);
  let v = await listed();
  assert.equal(v.voters, 2);
  assert.deepEqual(v.wishes.slice(0, 3).map(w => [w.id, w.points, w.people]), [['score', 5, 2], ['asio', 3, 1], ['simple', 1, 1]]);
  await vote(V(1), ['simple']); v = await listed();
  assert.deepEqual(v.wishes.slice(0, 2).map(w => [w.id, w.points]), [['simple', 3], ['score', 3]]);  // a tie keeps the list's order
  await vote(V(1), []); assert.equal((await listed()).voters, 1);
});
test('a ballot cannot be padded', async () => {
  const r = await (await vote(V(3), ['asio', 'asio', 'nothing', 'cloud', 'packs', 'oneline'])).json();
  assert.deepEqual(r.picks, ['asio', 'cloud', 'packs']);
  await refused(await vote('me', ['asio']), 400);
  open = false; await refused(await vote(V(4), ['asio']), 429); open = true;
  await call('PUT', '/api/wishes', JSON.stringify([{ ...seed.find(w => w.id === 'asio'), state: 'hidden' }]), key);
  assert.ok(!(await listed()).wishes.some(w => w.id === 'asio'));
  assert.deepEqual((await (await vote(V(3), ['asio', 'cloud'])).json()).picks, ['cloud']);
});

const lessonOf = (more = {}) => ({ v: 1, ver: '1.872', plat: 'mac-arm64', notes: 100, step: Array(16).fill(4), late: Array(16).fill(-40), loud: Array(16).fill(400), len: Array(8).fill(10), move: Array(25).fill(2), ...more });
const share = v => call('POST', '/api/lessons', JSON.stringify(v));

test('what was learned is kept as counts and the day, and only the owner reads it', async () => {
  assert.equal((await share(lessonOf({ name: 'Someone', contact: 'a@b.c', song: 'x' }))).status, 200);
  await refused(await call('GET', '/api/lessons'), 404);
  const { lessons } = await (await call('GET', '/api/lessons', undefined, key)).json();
  assert.equal(lessons.length, 1);
  assert.equal(lessons[0].at % 864e5, 0);
  assert.deepEqual(Object.keys(lessons[0].data).sort(), ['late', 'len', 'loud', 'move', 'notes', 'step']);
  const sum = add([...lessons, ...lessons]);
  assert.equal(sum.notes, 200); assert.equal(sum.step[0], 8); assert.equal(sum.lateMs[0], -10); assert.equal(sum.velocity[0], 100);
});
test('parcels that cannot be true are refused', async () => {
  for (const bad of [{ v: 2 }, { notes: 10 }, { notes: 1e9 }, { step: [1] }, { late: Array(16).fill(-900) }, { loud: Array(16).fill(-1) }, { len: Array(8).fill(1.5) }, { move: 'x' }])
    await refused(await share(lessonOf(bad)), 400);
  assert.equal(await num('SELECT COUNT(*) AS n FROM lessons'), 1);
});
