import test, { after, beforeEach } from 'node:test'; import assert from 'node:assert/strict'; import { readFileSync, readdirSync } from 'node:fs'; import { fileURLToPath } from 'node:url';
import { createHash, createHmac, generateKeyPairSync, sign } from 'node:crypto';
import worker from '../src/worker.js';
import { send, state, judge, SERVICES } from '../src/mail.js';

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
const HOSTS = { 'api.resend.com': 'resend', 'api.mailjet.com': 'mailjet', 'api.smtp2go.com': 'smtp2go', 'api.brevo.com': 'brevo', 'api.ahasend.com': 'ahasend', 'email.eu-central-1.amazonaws.com': 'ses' };
const FETCH = async (url, init) => {
  const h = new URL(url).hostname, mail = HOSTS[h];
  if (mail) {
    if (down[mail] === 'hang') return new Promise((_, no) => init.signal.addEventListener('abort', () => no(new Error('timeout'))));
    if (down[mail]) return new Response('', { status: down[mail] });
    const ref = 'ref-' + mails.length;
    mails.push({ by: mail, body: init.body, ref, sid: JSON.parse(init.body).Messages?.[0].CustomID });
    return Response.json({ id: ref, messageId: ref, MessageId: ref, data: mail === 'ahasend' ? [{ id: ref, status: 'queued' }] : { email_id: ref, succeeded: 1 } });
  }
  if (url.endsWith('/token') || url.endsWith('access_token')) return Response.json({ access_token: 'a', id_token: 'x.' + Buffer.from(JSON.stringify(jwt)).toString('base64url') + '.y' });
  if (url.endsWith('/user/emails')) return Response.json(people.emails);
  return Response.json(people.user);
};
const HOOK = 'whsec_' + Buffer.from('resend-secret').toString('base64');
const ENV = { DB, FETCH, SES_KEY_ID: 'AKID', SES_SECRET: 's', HOOK_KEY: 'hk', RESEND_HOOK: HOOK, AHASEND_HOOK: 'aha-whsec-s', AHASEND_KEY: 'k', AHASEND_ACCOUNT: 'acc', ORIGIN: 'https://id.test', MAIL_FROM: 'Fortuan <signin@id.test>', OWNER_KEY: 'o', RESEND_KEY: 'k', MAILJET_KEY: 'k', MAILJET_SECRET: 's', SMTP2GO_KEY: 'k', BREVO_KEY: 'k',
  ...Object.fromEntries(['GOOGLE', 'MICROSOFT', 'DISCORD', 'GITHUB'].flatMap(p => [[p + '_ID', 'cid'], [p + '_SECRET', 's']])) };
beforeEach(async () => { mails = []; down = {}; for (const t of ['accounts', 'ways', 'passkeys', 'sessions', 'requests', 'tickets', 'hits', 'mail', 'sends']) await q('DELETE FROM ' + t).run(); });

const call = (method, path, body, headers = {}) => worker.fetch(new Request('https://id.test' + path, { method, body: body && JSON.stringify(body), headers: { ...(body ? { 'content-type': 'application/json' } : {}), ...headers } }), ENV);
const bearer = k => ({ authorization: 'Bearer ' + k });
const start = async (key, computer = 'MacBook') => (await call('POST', '/api/start', { computer }, key ? bearer(key) : {})).json();
const wait = async r => (await call('GET', '/api/wait', null, bearer(r.wait))).json();
const codeIn = m => /ype this code(?: in Fortuan)?: (\d{3}) (\d{3})/.exec(m.body).slice(1).join('');
const enter = (r, code = codeIn(mails.at(-1))) => call('POST', '/api/code', { id: r.id, code });
const ask = (r, email) => call('POST', '/api/mail', { id: r.id, email });
const signIn = async (email = 'a@b.co', key) => { const r = await start(key); await ask(r, email); await enter(r); return wait(r); };
async function oauth(p, r) {
  const go = await call('GET', `/auth/${p}?r=${r.id}`), state = new URL(go.headers.get('location')).searchParams.get('state');
  const back = await call('GET', `/auth/${p}/back?code=c&state=${state}`, null, { cookie: go.headers.get('set-cookie').split(';')[0] });
  return back.status === 303 ? call('POST', back.headers.get('location')) : back;
}
const jwtFor = (sub, more) => jwt = { aud: 'cid', sub, exp: Date.now() / 1000 + 60, ...more };

test('the code signs in once, with nothing to press in the mail', async () => {
  const r = await start(); await ask(r, 'A@B.co');
  const m = mails.at(-1), code = codeIn(m);
  // No port given: no button to press, only the code.
  assert(!m.body.includes('https://'));
  assert.equal((await wait(r)).state, 'waiting');
  assert.equal((await enter(r, `${code.slice(0, 3)} ${code.slice(3)}`)).status, 200);
  assert.equal((await enter(r)).status, 410);
  const s = await wait(r);
  assert.equal(s.state, 'in'); assert.equal(s.email, 'a@b.co');
  assert.equal((await wait(r)).state, 'gone');
  assert.equal((await call('GET', '/api/me', null, bearer(s.key))).status, 200);
});
test('wrong, late and guessed codes get nothing', async () => {
  const r = await start(); await ask(r, 'a@b.co');
  const wrong = String((+codeIn(mails[0]) + 1) % 1e6).padStart(6, '0');
  // Another sign-in's code is no use here.
  const other = await start(); await ask(other, 'c@d.co');
  assert.equal((await enter(r, codeIn(mails[1]) === codeIn(mails[0]) ? wrong : codeIn(mails[1]))).status, 400);
  for (let i = 0; i < 4; i++) assert.equal((await enter(r, wrong)).status, 400);
  assert.equal((await enter(r, codeIn(mails[0]))).status, 429);
  await q('UPDATE tickets SET until = 0').run();
  assert.notEqual((await enter(other, codeIn(mails[1]))).status, 200);
  await q('UPDATE requests SET until = 0').run();
  assert.equal((await wait(r)).state, 'gone');
  assert.equal((await wait({ wait: 'x'.repeat(43) })).state, 'gone');
});
test('the browser page takes the code and offers a passkey without asking for one', async () => {
  const r = await start(), form = body => worker.fetch(new Request('https://id.test' + body[0], { method: 'POST', body: new URLSearchParams(body[1]) }), ENV);
  const asked = await (await form(['/in', { r: r.id, email: 'a@b.co' }])).text();
  assert(asked.includes('autocomplete="one-time-code"'));
  const done = await (await form(['/in/code', { r: r.id, code: codeIn(mails.at(-1)) }])).text();
  assert(done.includes('Go back to Fortuan') && done.includes('(optional)'));
  assert.equal((await wait(r)).state, 'in');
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
  down = { ses: 'hang' };
  assert.equal(await send(ENV, { to: 'a@b.co', subject: 's', text: 't', html: 'h' }, { wait: 50 }), 'brevo');
  down = { ses: 429 }; await q('DELETE FROM mail').run(); await send(ENV, { to: 'a@b.co' });
  assert((await state(ENV))[0].resting);
  down = { ses: 500 }; await q('DELETE FROM mail').run();
  for (let i = 0; i < 3; i++) await send(ENV, { to: 'a@b.co' });
  assert((await state(ENV))[0].resting);
});
test('the day\'s limit is never passed, and the last part is kept for people with an account', async () => {
  const day = new Date().toISOString().slice(0, 10); await q('DELETE FROM mail').run();
  const fill = async (name, n) => q('INSERT OR REPLACE INTO mail (day, provider, sent) VALUES (?,?,?)', day, name, n).run();
  await signIn('old@b.co');
  await fill('ses', 1000); await fill('resend', 100); await fill('mailjet', 200); await fill('smtp2go', 200); await fill('brevo', 300); await fill('ahasend', 0);
  const before = mails.length;
  const stranger = await (await ask(await start(), 'new@b.co')).json(), known = await (await ask(await start(), 'old@b.co')).json();
  assert.deepEqual(stranger, known); assert.equal(mails.length, before + 1);
  await fill('ahasend', 200);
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
    const done = await (await worker.fetch(new Request('https://id.test/in/code', { method: 'POST', body: new URLSearchParams({ r: r.id, code: codeIn(mails.at(-1)) }) }), ENV)).text(), t = /data-t="([\w-]+)"/.exec(done)[1];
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
test('a computer\'s name cannot put code on the page or in the mail', async () => {
  const r = await start(null, '<script>x</script>'); await ask(r, 'a@b.co');
  assert(!JSON.parse(mails.at(-1).body).Content.Simple.Body.Html.Data.includes('<script>x'));
  assert(!(await (await call('GET', '/in?r=' + r.id)).text()).includes('<script>x'));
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

// What a service reports about a mail it took.
async function report(m, kind) {
  if (m.by === 'resend') {
    const body = JSON.stringify({ type: 'email.' + kind, data: { email_id: m.ref } }), at = String(Math.floor(Date.now() / 1000));
    const sig = createHmac('sha256', 'resend-secret').update(`i.${at}.${body}`).digest('base64');
    return worker.fetch(new Request('https://id.test/hook/resend', { method: 'POST', body, headers: { 'svix-id': 'i', 'svix-timestamp': at, 'svix-signature': 'v1,' + sig } }), ENV);
  }
  if (m.by === 'ahasend') {
    const body = JSON.stringify({ type: 'message.' + (kind === 'delivered' ? 'delivered' : 'bounced'), data: { id: m.ref } }), at = String(Math.floor(Date.now() / 1000));
    const sig = createHmac('sha256', 'aha-whsec-s').update(`i.${at}.${body}`).digest('base64');
    return worker.fetch(new Request('https://id.test/hook/ahasend', { method: 'POST', body, headers: { 'webhook-id': 'i', 'webhook-timestamp': at, 'webhook-signature': 'v1,' + sig } }), ENV);
  }
  const events = { ses: { Type: 'Notification', Message: JSON.stringify({ eventType: kind === 'delivered' ? 'Delivery' : 'Bounce', mail: { messageId: m.ref } }) }, mailjet: [{ event: kind === 'delivered' ? 'sent' : 'bounce', CustomID: m.sid }], smtp2go: { event: kind === 'delivered' ? 'delivered' : 'bounce', email_id: m.ref }, brevo: { event: kind === 'delivered' ? 'delivered' : 'hard_bounce', 'message-id': m.ref } };
  return call('POST', `/hook/${m.by}/hk`, events[m.by]);
}
const age = ms => q('UPDATE sends SET at = at - ?', ms).run();

test('the two groups take turns, and a whole group may fail', async () => {
  assert.deepEqual(SERVICES.map(s => s.group), ['other', 'cloudflare', 'other', 'cloudflare', 'other', 'other']);
  for (const group of ['cloudflare', 'other']) {
    await q('DELETE FROM mail').run(); await q('DELETE FROM hits').run();
    down = Object.fromEntries(SERVICES.filter(s => s.group === group).map(s => [s.name, 500]));
    const r = await start();
    for (let i = 0; i < 2; i++) { assert.equal((await ask(r, 'a@b.co')).status, 200); assert.notEqual(SERVICES.find(s => s.name === mails.at(-1).by).group, group); }
  }
});
test('accepted but late: the same sign-in goes once more through the other group', async () => {
  const r = await start(); await ask(r, 'a@b.co'); assert.equal(mails[0].by, 'ses');
  await wait(r); assert.equal(mails.length, 1);
  await age(31e3);
  await wait(r); await wait(r); await call('GET', '/api/sent?r=' + r.id);
  assert.equal(mails.length, 2); assert.equal(mails[1].by, 'brevo');
  await age(60e3); await wait(r); assert.equal(mails.length, 2);
  // Either code works, once.
  assert.equal((await enter(r, codeIn(mails[0]))).status, 200); assert.equal((await enter(r, codeIn(mails[1]))).status, 410);
});
test('a delivered mail is not sent twice, a refused address shows at once', async () => {
  let r = await start(); await ask(r, 'a@b.co'); assert.equal((await report(mails.at(-1), 'delivered')).status, 200);
  await age(31e3); assert.equal((await wait(r)).mail, 'delivered'); assert.equal(mails.length, 1);
  for (const s of SERVICES) {
    await q('DELETE FROM mail').run(); await q('DELETE FROM hits').run();
    down = Object.fromEntries(SERVICES.filter(x => x !== s).map(x => [x.name, 500]));
    r = await start(); await ask(r, 'b@b.co'); await report(mails.at(-1), 'bounced');
    assert.equal((await wait(r)).mail, 'bounced', s.name);
  }
});
test('a report nobody signed changes nothing', async () => {
  const r = await start(); await ask(r, 'a@b.co');
  assert.equal((await call('POST', '/hook/mailjet/wrong', [{ event: 'sent', CustomID: mails[0].sid }])).status, 404);
  assert.equal((await call('POST', '/hook/resend', { type: 'email.delivered' })).status, 404);
  assert.equal((await wait(r)).mail, 'sent');
});
test('send again takes another service, and then the ways without mail come first', async () => {
  const r = await start(), page = async () => (await call('GET', '/in?r=' + r.id)).text(), first = h => h.indexOf('>Google<') < h.indexOf('<form');
  await ask(r, 'a@b.co'); assert(!first(await page()));
  await ask(r, 'a@b.co'); assert.notEqual(mails[0].by, mails[1].by); assert(first(await page()));
});
test('a service that keeps bringing mail late rests', async () => {
  for (let i = 0; i < 5; i++) await q("INSERT INTO sends (id, request, provider, ref, at) VALUES (?, 'x', 'ses', ?, ?)", 'i' + i, 'i' + i, Date.now() - 120e3).run();
  assert(await judge(ENV, 'ses')); assert((await state(ENV))[0].resting);
  await ask(await start(), 'a@b.co'); assert.equal(mails.at(-1).by, 'brevo');
});
test('a refused sender falls back to the second address', async () => {
  let n = 0; const fetcher = async (u, init) => new Response('{}', { status: n++ ? 200 : 403 });
  assert.equal(await send({ ...ENV, SES_KEY_ID: '', BREVO_KEY: '', MAIL_FROM2: 'login@other.test' }, { to: 'a@b.co' }, { fetcher }), 'mailjet'); assert.equal(n, 2);
});
test('any subset of services works, one alone too', async () => {
  for (const s of SERVICES) {
    await q('DELETE FROM mail').run();
    const only = { DB, FETCH, MAIL_FROM: ENV.MAIL_FROM, ...Object.fromEntries(s.keys.map(k => [k, 'k'])) };
    assert.equal(await send(only, { to: 'a@b.co', subject: 's', text: 't', html: 'h' }), s.name);
  }
});
test('Amazon asks to confirm its reports, and only Amazon is visited', async () => {
  const seen = [], env = { ...ENV, FETCH: async u => { seen.push(u); return new Response(''); } };
  for (const SubscribeURL of ['https://sns.eu-central-1.amazonaws.com/?Action=ConfirmSubscription', 'https://evil.test/x'])
    await worker.fetch(new Request('https://id.test/hook/ses/hk', { method: 'POST', body: JSON.stringify({ Type: 'SubscriptionConfirmation', SubscribeURL }) }), env);
  assert.deepEqual(seen, ['https://sns.eu-central-1.amazonaws.com/?Action=ConfirmSubscription']);
});
// The mail's button, for an app that listens on its own computer.
const startAt = async port => (await call('POST', '/api/start', { computer: 'MacBook', port })).json();
const button = () => /https:\/\/id\.test\/o\/([\w-]+)/.exec(mails.at(-1).body)[1];
const press = (r, t) => call('POST', '/api/open', { t }, bearer(r.wait));
test('the button leads to the app on the same computer and signs it in, once', async () => {
  const r = await startAt(51234); await ask(r, 'a@b.co');
  const t = button(), body = mails.at(-1).body;
  const html = JSON.parse(body).Content.Simple.Body.Html.Data;
  assert(html.indexOf('Sign in to Fortuan</a>') < html.indexOf('Button not working? Type this code in Fortuan'));
  // A scanner may open it as often as it likes.
  for (let i = 0; i < 3; i++) assert.equal((await call('GET', '/o/' + t)).headers.get('location'), 'http://127.0.0.1:51234/signin?t=' + t);
  assert.equal((await wait(r)).state, 'waiting');
  assert.equal((await press(r, t)).status, 200);
  assert.equal((await press(r, t)).status, 410);
  assert.equal((await wait(r)).email, 'a@b.co');
});
test('a tricked press lets nobody else in', async () => {
  const attacker = await startAt(51234); await ask(attacker, 'victim@b.co');
  const t = button(), victim = await startAt(51234);
  // The victim's app gets the key, but it is not for their sign-in; without the asker's key it is useless.
  assert.equal((await press(victim, t)).status, 410);
  assert.equal((await call('POST', '/api/open', { t })).status, 410);
  // Nor does the older press-to-approve page take it.
  assert.equal((await call('POST', '/l/' + t)).status, 410);
  assert.equal((await wait(attacker)).state, 'waiting');
  assert.equal((await press(attacker, t)).status, 200);
});
test('pressed elsewhere, or with Fortuan closed, the button shows our page', async () => {
  const from = ip => ({ 'cf-connecting-ip': ip });
  const r = await (await call('POST', '/api/start', { computer: 'MacBook', port: 51234 }, from('203.0.113.5'))).json(); await ask(r, 'a@b.co');
  const t = button(), open = headers => call('GET', '/o/' + t, null, headers);
  const other = await open(from('198.51.100.9')), text = await other.text();
  assert.equal(other.status, 200); assert(text.includes('in Fortuan on MacBook')); assert(text.includes('http://127.0.0.1:51234/signin?t=' + t));
  // The same address, or one of the other kind, goes straight on.
  assert.equal((await open(from('203.0.113.5'))).status, 302);
  assert.equal((await open(from('2001:db8::1'))).status, 302);
  await ENV.DB.prepare('UPDATE requests SET polled = ?').bind(Date.now() - 120e3).run();
  assert.equal((await open(from('203.0.113.5'))).status, 200);
  await wait(r);
  assert.equal((await open(from('203.0.113.5'))).status, 302);
});
test('on a phone the button says to use the code, and a bad port gives no button', async () => {
  const r = await startAt(51234); await ask(r, 'a@b.co');
  const phone = await call('GET', '/o/' + button(), null, { 'user-agent': 'iPhone' });
  assert.equal(phone.status, 200); assert((await phone.text()).includes('Type the code'));
  for (const port of [80, '51234', 70000]) { await ask(await startAt(port), 'b@b.co'); assert(!mails.at(-1).body.includes('/o/')); }
});
