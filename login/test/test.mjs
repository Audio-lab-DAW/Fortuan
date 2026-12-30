import test, { after, beforeEach } from 'node:test'; import assert from 'node:assert/strict'; import { readFileSync, readdirSync } from 'node:fs'; import { fileURLToPath } from 'node:url';
import { createHash, generateKeyPairSync, sign } from 'node:crypto';
import worker from '../src/worker.js';
import { send, state, SERVICES } from '../src/mail.js';

// The same tests run on a local D1 and, with STORE=sqlite, on the other host's store.
let DB;
// AbortSignal.timeout alone does not keep Node running; the local D1 does, plain SQLite does not.
const alive = setInterval(() => {}, 1000); after(() => clearInterval(alive));
if (process.env.STORE === 'sqlite') DB = (await import('../src/sqlite.js')).open(':memory:');
else {
  process.env.CLOUDFLARE_CF_FETCH_ENABLED = 'false'; process.env.WRANGLER_SEND_METRICS = 'false';
  const { getPlatformProxy } = await import('wrangler');
  const proxy = await getPlatformProxy({ configPath: fileURLToPath(new URL('../wrangler.jsonc', import.meta.url)), persist: false, remoteBindings: false });
  after(() => proxy.dispose());
  DB = proxy.env.DB;
  for (const f of readdirSync(new URL('../migrations/', import.meta.url)).sort())
    for (const s of readFileSync(new URL('../migrations/' + f, import.meta.url), 'utf8').replace(/--.*$/gm, '').split(';')) if (s.trim()) await DB.prepare(s).run();
}
const q = (s, ...v) => DB.prepare(s).bind(...v);

// Stand-ins for every outside service.
let mails = [], down = {}, people = {}, jwt = {};
const HOSTS = { 'api.resend.com': 'resend', 'api.mailjet.com': 'mailjet', 'api.smtp2go.com': 'smtp2go', 'api.brevo.com': 'brevo' };
const FETCH = async (url, init) => {
  const h = new URL(url).hostname, mail = HOSTS[h];
  if (mail) {
    if (down[mail] === 'hang') return new Promise((_, no) => init.signal.addEventListener('abort', () => no(new Error('timeout'))));
    if (down[mail]) return new Response('', { status: down[mail] });
    mails.push({ by: mail, body: init.body }); return new Response('{}');
  }
  if (url.endsWith('/token') || url.endsWith('access_token')) return Response.json({ access_token: 'a', id_token: 'x.' + Buffer.from(JSON.stringify(jwt)).toString('base64url') + '.y' });
  if (url.endsWith('/user/emails')) return Response.json(people.emails);
  return Response.json(people.user);
};
const ENV = { DB, FETCH, ORIGIN: 'https://id.test', MAIL_FROM: 'Fortuan <signin@id.test>', OWNER_KEY: 'o', RESEND_KEY: 'k', MAILJET_KEY: 'k', MAILJET_SECRET: 's', SMTP2GO_KEY: 'k', BREVO_KEY: 'k',
  ...Object.fromEntries(['GOOGLE', 'MICROSOFT', 'DISCORD', 'GITHUB'].flatMap(p => [[p + '_ID', 'cid'], [p + '_SECRET', 's']])) };
beforeEach(async () => { mails = []; down = {}; for (const t of ['accounts', 'ways', 'passkeys', 'sessions', 'requests', 'tickets', 'hits', 'mail']) await q('DELETE FROM ' + t).run(); });

const call = (method, path, body, headers = {}) => worker.fetch(new Request('https://id.test' + path, { method, body: body && JSON.stringify(body), headers: { ...(body ? { 'content-type': 'application/json' } : {}), ...headers } }), ENV);
const bearer = k => ({ authorization: 'Bearer ' + k });
const start = async (key, computer = 'MacBook') => (await call('POST', '/api/start', { computer }, key ? bearer(key) : {})).json();
const wait = async r => (await call('GET', '/api/wait', null, bearer(r.wait))).json();
const link = () => /https:\/\/id\.test(\/l\/[\w-]+)/.exec(mails.at(-1).body)[1];
const ask = (r, email) => call('POST', '/api/mail', { id: r.id, email });
const signIn = async (email = 'a@b.co', key) => { const r = await start(key); await ask(r, email); await call('POST', link()); return wait(r); };
async function oauth(p, r) {
  const go = await call('GET', `/auth/${p}?r=${r.id}`), state = new URL(go.headers.get('location')).searchParams.get('state');
  const back = await call('GET', `/auth/${p}/back?code=c&state=${state}`, null, { cookie: go.headers.get('set-cookie').split(';')[0] });
  return back.status === 303 ? call('POST', back.headers.get('location')) : back;
}
const jwtFor = (sub, more) => jwt = { aud: 'cid', sub, exp: Date.now() / 1000 + 60, ...more };

test('a mailed link signs in once, and only after the press', async () => {
  const r = await start(); await ask(r, 'A@B.co');
  const l = link();
  for (let i = 0; i < 3; i++) assert.equal((await call('GET', l)).status, 200);
  assert.equal((await wait(r)).state, 'waiting');
  const page = await (await call('GET', l)).text();
  assert(page.includes(r.number.slice(0, 3) + ' ' + r.number.slice(3)) && page.includes('Sign in on MacBook'));
  assert.equal((await call('POST', l)).status, 200);
  assert.equal((await call('POST', l)).status, 410);
  const s = await wait(r);
  assert.equal(s.state, 'in'); assert.equal(s.email, 'a@b.co');
  assert.equal((await wait(r)).state, 'gone');
  assert.equal((await call('GET', '/api/me', null, bearer(s.key))).status, 200);
});
test('late links, late requests and somebody else\'s wait key get nothing', async () => {
  const r = await start(); await ask(r, 'a@b.co');
  await q('UPDATE tickets SET until = 0').run();
  assert.equal((await call('POST', link())).status, 410);
  await q('UPDATE requests SET until = 0').run();
  assert.equal((await wait(r)).state, 'gone');
  assert.equal((await wait({ wait: 'x'.repeat(43) })).state, 'gone');
});
test('every mail service failing, one by one and all', async () => {
  const names = SERVICES.map(s => s.name);
  for (let i = 0; i < names.length; i++) {
    down = Object.fromEntries(names.slice(0, i).map(n => [n, 500])); await q('DELETE FROM mail').run(); await q('DELETE FROM hits').run();
    assert.equal((await ask(await start(), 'a@b.co')).status, 200); assert.equal(mails.at(-1).by, names[i]);
  }
  down = Object.fromEntries(names.map(n => [n, 500]));
  const a = await ask(await start(), 'c@d.co');
  assert.equal(a.status, 503); assert((await a.json()).error);
});
test('a silent service is passed over, a full one rests, a broken one rests', async () => {
  down = { resend: 'hang' };
  assert.equal(await send(ENV, { to: 'a@b.co', subject: 's', text: 't', html: 'h' }, { wait: 50 }), 'mailjet');
  down = { resend: 429 }; await q('DELETE FROM mail').run(); await send(ENV, { to: 'a@b.co' });
  assert((await state(ENV))[0].resting);
  down = { resend: 500 }; await q('DELETE FROM mail').run();
  for (let i = 0; i < 3; i++) await send(ENV, { to: 'a@b.co' });
  assert((await state(ENV))[0].resting);
});
test('the day\'s limit is never passed, and the last part is kept for people with an account', async () => {
  const day = new Date().toISOString().slice(0, 10), fill = async (name, n) => q('INSERT OR REPLACE INTO mail (day, provider, sent) VALUES (?,?,?)', day, name, n).run();
  await signIn('old@b.co');
  await fill('resend', 100); await fill('mailjet', 200); await fill('smtp2go', 200); await fill('brevo', 150);
  const before = mails.length;
  const stranger = await (await ask(await start(), 'new@b.co')).json(), known = await (await ask(await start(), 'old@b.co')).json();
  assert.deepEqual(stranger, known); assert.equal(mails.length, before + 1);
  await fill('brevo', 300);
  assert.equal((await ask(await start(), 'old@b.co')).status, 503); assert.equal(mails.length, before + 1);
});
test('a few links per address an hour', async () => {
  for (let i = 0; i < 5; i++) assert.equal((await ask(await start(), 'a@b.co')).status, 200);
  assert.equal((await ask(await start(), 'a@b.co')).status, 429);
});
test('a service\'s verified address joins the same account; unverified and Microsoft ones never do', async () => {
  const mine = await signIn('victim@b.co'), accounts = async () => (await q('SELECT COUNT(*) AS n FROM accounts').first()).n;
  jwtFor('g1', { iss: 'https://accounts.google.com', email: 'victim@b.co', email_verified: true });
  let r = await start(); await oauth('google', r); assert.equal((await wait(r)).email, 'victim@b.co'); assert.equal(await accounts(), 1);
  jwtFor('m1', { iss: 'https://login.microsoftonline.com/x/v2.0', email: 'victim@b.co', email_verified: true });
  r = await start(); await oauth('microsoft', r); assert.equal((await wait(r)).email, ''); assert.equal(await accounts(), 2);
  people = { user: { id: 7, verified: false, email: 'victim@b.co' }, emails: [{ email: 'victim@b.co', primary: true, verified: false }] };
  for (const p of ['discord', 'github']) { r = await start(); await oauth(p, r); assert.equal((await wait(r)).email, ''); }
  assert.equal(await accounts(), 4);
  // From a signed-in computer a way can be added, but not one that belongs to somebody else.
  people = { user: { id: 8 } };
  r = await start(mine.key); await oauth('discord', r); assert.equal((await wait(r)).state, 'added'); assert.equal(await accounts(), 4);
  r = await start(mine.key); assert.equal((await oauth('microsoft', r)).status, 409);
});
test('a service sign-in cannot be finished in another browser', async () => {
  const r = await start(), go = await call('GET', `/auth/google?r=${r.id}`), s = new URL(go.headers.get('location')).searchParams.get('state');
  assert.equal((await call('GET', `/auth/google/back?code=c&state=${s}`)).status, 410);
});
test('a signed-in computer lets a new one in, without mail', async () => {
  const a = await signIn(), r = await start(null, 'Studio PC'), sent = mails.length;
  assert.equal((await call('POST', '/api/letin', { number: '000000x' }, bearer(a.key))).status, 404);
  assert.deepEqual(await (await call('POST', '/api/letin', { number: r.number }, bearer(a.key))).json(), { computer: 'Studio PC' });
  assert.equal((await wait(r)).state, 'waiting');
  await call('POST', '/api/letin', { number: r.number, yes: true }, bearer(a.key));
  assert.equal((await wait(r)).state, 'in');
  // No link was mailed; only the notice of a new computer.
  assert.equal(mails.length, sent + 1); assert(mails.at(-1).body.includes('New sign-in'));
});
test('a passkey is made after a link and then signs in without mail', async () => {
  for (const [type, alg, options] of [['ec', -7, { namedCurve: 'P-256' }], ['rsa', -257, { modulusLength: 2048 }]]) {
    const pair = generateKeyPairSync(type, options), hash = v => createHash('sha256').update(v).digest(), id = Buffer.from('credential-' + type + '-0123456789').toString('base64url');
    const data = Buffer.concat([hash('id.test'), Buffer.from([1, 0, 0, 0, 0])]), client = (t, challenge, origin = 'https://id.test') => Buffer.from(JSON.stringify({ type: t, challenge, origin }));
    let r = await start(); await ask(r, type + '@b.co');
    const done = await (await call('POST', link())).text(), t = /data-t="([\w-]+)"/.exec(done)[1];
    let c = (await (await call('POST', '/passkey/challenge', { t })).json()).challenge;
    assert.equal((await call('POST', '/passkey/add', { t, id, alg, client: client('webauthn.create', c).toString('base64url'), data: data.toString('base64url'), key: pair.publicKey.export({ type: 'spki', format: 'der' }).toString('base64url') })).status, 200);
    const use = async (origin) => {
      r = await start(); c = (await (await call('POST', '/passkey/challenge', { t: r.id })).json()).challenge;
      const cd = client('webauthn.get', c, origin), signature = sign('sha256', Buffer.concat([data, hash(cd)]), pair.privateKey);
      return call('POST', '/passkey/use', { t: r.id, id, client: cd.toString('base64url'), data: data.toString('base64url'), signature: signature.toString('base64url') });
    };
    for (let i = 0; i < 4; i++) { const ok = await use(); assert.equal(ok.status, 200); await call('POST', (await ok.json()).next); assert.equal((await wait(r)).email, type + '@b.co'); }
    assert.equal((await use('https://evil.test')).status, 400);
  }
});
test('sign out here, everywhere, and delete the account', async () => {
  const a = await signIn(), b = await signIn(), me = k => call('GET', '/api/me', null, bearer(k)).then(r => r.status);
  await call('POST', '/api/signout', null, bearer(a.key)); assert.equal(await me(a.key), 401); assert.equal(await me(b.key), 200);
  const c = await signIn(); await call('POST', '/api/signout-all', null, bearer(c.key)); assert.equal(await me(b.key), 401);
  const d = await signIn(); await call('DELETE', '/api/account', null, bearer(d.key));
  for (const t of ['accounts', 'ways', 'sessions']) assert.equal((await q('SELECT COUNT(*) AS n FROM ' + t).first()).n, 0);
});
test('a mail problem or a broken server never signs anyone out', async () => {
  const a = await signIn();
  down = Object.fromEntries(SERVICES.map(s => [s.name, 500]));
  assert.equal((await call('GET', '/api/me', null, bearer(a.key))).status, 200);
  const broken = await worker.fetch(new Request('https://id.test/api/me', { headers: bearer(a.key) }), { DB: { prepare() { throw new Error('down'); } } });
  assert.equal(broken.status, 503);
});
test('a computer\'s name cannot put code on the page', async () => {
  const r = await start(null, '<script>x</script>'); await ask(r, 'a@b.co');
  assert(!(await (await call('GET', link())).text()).includes('<script>x'));
});
test('the pass can be checked without the server', async () => {
  const pair = await crypto.subtle.generateKey('Ed25519', true, ['sign', 'verify']);
  ENV.PASS_KEY = JSON.stringify(await crypto.subtle.exportKey('jwk', pair.privateKey));
  const [body, sig] = (await signIn()).pass.split('.');
  delete ENV.PASS_KEY;
  assert(await crypto.subtle.verify('Ed25519', pair.publicKey, Buffer.from(sig, 'base64url'), Buffer.from(body)));
  assert.equal(JSON.parse(Buffer.from(body, 'base64url')).email, 'a@b.co');
});
test('a new computer is told by mail and can be signed out from it', async () => {
  const first = await signIn(); assert.equal(mails.length, 1);
  const second = await signIn(); assert.equal(mails.length, 3);
  const l = /https:\/\/id\.test(\/out\/[\w-]+)/.exec(mails.at(-1).body)[1], me = k => call('GET', '/api/me', null, bearer(k)).then(r => r.status);
  await call('GET', l); assert.equal(await me(second.key), 200);
  await call('POST', l); assert.equal(await me(second.key), 401); assert.equal(await me(first.key), 200);
  assert.equal((await call('POST', l)).status, 410);
});
