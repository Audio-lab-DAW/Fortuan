// One way in for everything: the app asks, the person signs in in the browser, the app collects its key.
import { MIN, HOUR, DAY, address, allow, b64, bytes, esc, json, page, random, sha, sql, str } from './util.js';
import * as mail from './mail.js';
import { hooked, hook } from './hooks.js';
import { letter } from './letter.js';
import { SERVICES, keys, ready, identify } from './services.js';
import * as passkey from './passkey.js';

const LIFE = 15 * MIN, YEAR = 365 * DAY;
// Above this share of the day's mail, the page also points to the other ways in; above RESERVE,
// only addresses that already have an account get mail, so strangers cannot use up the rest.
const BUSY = 0.7, RESERVE = 0.8;

const gone = () => page('Link expired', '<p>Start again in Fortuan.</p>', { status: 410 });
const origin = (env, req) => env.ORIGIN || new URL(req.url).origin;
const open = (env, id) => id ? sha(id).then(h => sql(env, 'SELECT * FROM requests WHERE id = ? AND until > ? AND approved IS NULL', h, Date.now()).first()) : null;

async function input(req) {
  const raw = await req.text(); if (raw.length > 8000) return {};
  if (!(req.headers.get('content-type') || '').includes('json')) return Object.fromEntries(new URLSearchParams(raw));
  try { const v = JSON.parse(raw); return v && typeof v === 'object' ? v : {}; } catch { return {}; }
}

async function session(env, req) {
  const k = /^Bearer ([\w-]{43})$/.exec(req.headers.get('authorization') || '')?.[1]; if (!k) return null;
  const h = await sha(k), now = Date.now(), s = await sql(env, 'SELECT * FROM sessions WHERE key = ? AND seen > ?', h, now - YEAR).first();
  if (s && now - s.seen > DAY) await sql(env, 'UPDATE sessions SET seen = ? WHERE key = ?', now, h).run();
  return s;
}

async function ticket(env, request, kind, subject, email, life = LIFE) {
  const t = random();
  await sql(env, 'INSERT INTO tickets (key, request, kind, subject, email, until) VALUES (?,?,?,?,?,?)', await sha(t), request, kind, subject, email || null, Date.now() + life).run();
  return t;
}
const find = async (env, t, kind) => sql(env, `SELECT * FROM tickets WHERE key = ? AND until > ? AND kind ${kind ? '= ?' : "NOT IN ('state','challenge','enrol','out','code','open')"}`, ...[await sha(String(t)), Date.now(), ...(kind ? [kind] : [])]).first();
// Takes a ticket away; only the one who gets it back may use it.
const spend = async (env, key) => sql(env, 'DELETE FROM tickets WHERE key = ? RETURNING *', key).first();

// A signed pass Fortuan can check by itself, so a server that is away signs nobody out.
async function pass(env, account, email, computer) {
  if (!env.PASS_KEY) return undefined;
  const now = Math.floor(Date.now() / 1000), body = b64(bytes(JSON.stringify({ account, email, computer, from: now, until: now + YEAR / 1000 })));
  const key = await crypto.subtle.importKey('jwk', JSON.parse(env.PASS_KEY), { name: 'Ed25519' }, false, ['sign']);
  return body + '.' + b64(await crypto.subtle.sign('Ed25519', key, bytes(body)));
}

// Tells the person about a new computer, with a way to sign it out. Only while mail is plentiful.
async function tell(env, req, account, email, computer, session) {
  const others = await sql(env, 'SELECT 1 FROM sessions WHERE account = ? AND key != ?', account, session).first();
  if (!email || !others || mail.used(await mail.state(env)) >= BUSY) return;
  const link = `${origin(env, req)}/out/${await ticket(env, account, 'out', session, email, 7 * DAY)}`;
  await mail.send(env, {
    to: email, subject: 'New sign-in to Fortuan',
    text: `New sign-in: ${computer}\n\nNot you? Sign it out:\n${link}`,
    html: `<p>New sign-in: ${esc(computer)}</p><p><a href="${link}">Not you? Sign it out</a></p>`
  });
}

async function out(env, t, press) {
  const k = await find(env, t, 'out'); if (!k) return gone();
  if (!press) return page('Sign it out?', '<form method="post"><button class="main">Sign out that computer</button></form>');
  await sql(env, 'DELETE FROM sessions WHERE key = ?', k.subject).run(); await spend(env, k.key);
  return page('Signed out', '<p>That computer is signed out.</p>');
}

// The network a call comes from: the IPv4 address, or an IPv6 /64.
function net(req) {
  const a = req.headers.get('cf-connecting-ip') || '';
  return a.includes(':') ? a.split('::')[0].split(':').slice(0, 4).join(':') : a;
}

// ---- the app ----

async function start(env, req) {
  const b = await input(req), computer = str(b.computer, 40) || 'Computer', s = await session(env, req);
  const id = random(), wait = random(), number = String(crypto.getRandomValues(new Uint32Array(1))[0] % 1e6).padStart(6, '0');
  const port = Number.isInteger(b.port) && b.port >= 1024 && b.port <= 65535 ? b.port : null;
  await sql(env, 'INSERT INTO requests (id, wait, number, computer, until, adding, port, ip, polled) VALUES (?,?,?,?,?,?,?,?,?)', await sha(id), await sha(wait), number, computer, Date.now() + LIFE, s?.account || null, port, net(req), Date.now()).run();
  return json({ id, wait, number, open: `${origin(env, req)}/in?r=${id}` });
}

async function waiting(env, req) {
  const k = /^Bearer ([\w-]{43})$/.exec(req.headers.get('authorization') || '')?.[1];
  const r = k && await sql(env, 'SELECT * FROM requests WHERE wait = ? AND until > ?', await sha(k), Date.now()).first();
  if (!r) return json({ state: 'gone' }, 410);
  // Written at most every 20 s, though the app asks every 2 s.
  await sql(env, 'UPDATE requests SET polled = ?1 WHERE id = ?2 AND polled < ?1 - 20000', Date.now(), r.id).run();
  if (!r.approved) return json({ state: 'waiting', mail: await chase(env, req, r) });
  // Handed out once.
  const took = await sql(env, 'DELETE FROM requests WHERE id = ? RETURNING approved', r.id).first();
  if (!took) return json({ state: 'gone' }, 410);
  if (r.adding) return json({ state: 'added' });
  const key = random(), now = Date.now();
  const hash = await sha(key), email = (await sql(env, 'SELECT email FROM accounts WHERE id = ?', took.approved).first())?.email || '';
  await sql(env, 'INSERT INTO sessions (key, account, computer, at, seen) VALUES (?,?,?,?,?)', hash, took.approved, r.computer, now, now).run();
  // A mail problem never stops a sign-in that is already proven.
  await tell(env, req, took.approved, email, r.computer, hash).catch(e => console.warn('tell', e.message));
  return json({ state: 'in', key, email, pass: await pass(env, took.approved, email, r.computer) });
}

// Always the same answer, whether the address has an account or not.
async function sendLink(env, req, id, to) {
  const r = await open(env, id); if (!r) return { error: 'Sign-in expired. Start again in Fortuan.', status: 410 };
  if (!to) return { error: 'The email address is not complete. It looks like name@example.com.', status: 400 };
  const ip = req.headers.get('cf-connecting-ip') || 'local';
  if (!await allow(env, 'to:' + to, 5, HOUR) || !await allow(env, 'from:' + ip, 15, HOUR)) return { error: 'Too many mails. Try again in an hour.', status: 429 };
  const list = await mail.state(env), share = mail.used(list);
  if (share >= 1) return { error: 'Mail is not available right now. Use another way in.', status: 503 };
  const answer = { ok: true, busy: share >= BUSY };
  if (share >= RESERVE && !await sql(env, 'SELECT 1 FROM accounts WHERE email = ?', to).first()) return answer;
  // "Send again" goes through another service than the last one.
  const by = await signInMail(env, req, r, to, { after: (await last(env, r.id))?.provider });
  if (!by) return { error: 'Mail did not go out. Try again or use another way in.', status: 503 };
  await warn(env);
  return answer;
}

// The mail's button signs in only the computer it is pressed on, and only if that computer asked:
// it leads to Fortuan on 127.0.0.1, which hands the button's key back with its own. The code is the backup.
async function signInMail(env, req, r, to, how) {
  const code = String(crypto.getRandomValues(new Uint32Array(1))[0] % 1e6).padStart(6, '0');
  await sql(env, "INSERT OR REPLACE INTO tickets (key, request, kind, subject, email, until) VALUES (?,?,'code',?,?,?)", await sha(`code:${r.id}:${code}`), r.id, to, to, Date.now() + LIFE).run();
  const link = r.port ? `${origin(env, req)}/o/${await ticket(env, r.id, 'open', to, to)}` : '';
  return mail.send(env, { to, request: r.id, ...letter(code, r.computer, link) }, how);
}

// Opening the button's page changes nothing, so a mail scanner cannot use it up.
async function openApp(env, req, t) {
  const k = await find(env, t, 'open'); if (!k) return gone();
  const r = await sql(env, 'SELECT port, computer, ip, polled FROM requests WHERE id = ? AND until > ? AND approved IS NULL', k.request, Date.now()).first(); if (!r?.port) return gone();
  const app = `http://127.0.0.1:${r.port}/signin?t=${t}`, on = esc(r.computer), say = `<p>Type the code from the mail in Fortuan on ${on}.</p>`;
  if (/Android|iPhone|iPad|Mobile/i.test(req.headers.get('user-agent') || '')) return page('Use the code', say);
  // Sent on blindly, another computer or a closed app would show the browser's own error page. Only the same kind of
  // address is compared, and the link stays: a wrong guess costs one press, never the way in.
  const here = net(req), elsewhere = here && r.ip && here.includes(':') === r.ip.includes(':') && here !== r.ip;
  if (elsewhere || Date.now() - r.polled > 60e3) return page('Use the code', `${say}<p class="q"><a class="b" href="${esc(app)}">On ${on}, Fortuan open? Sign in</a></p>`);
  return new Response(null, { status: 302, headers: { location: app, 'cache-control': 'no-store', 'referrer-policy': 'no-referrer' } });
}

// Fortuan, having received the button's key: both keys must belong to the same sign-in.
async function pressed(env, req) {
  const wait = /^Bearer ([\w-]{43})$/.exec(req.headers.get('authorization') || '')?.[1], b = await input(req), k = await find(env, b.t, 'open');
  const r = wait && k && await sql(env, 'SELECT * FROM requests WHERE wait = ? AND id = ? AND until > ? AND approved IS NULL', await sha(wait), k.request, Date.now()).first();
  if (!r || !await spend(env, k.key)) return json({ error: 'This button is for another sign-in. Type the code instead.' }, 410);
  const id = await account(env, { kind: 'mail', subject: k.email, email: k.email }, r.adding);
  if (!id) return json({ error: 'That address belongs to another account.' }, 409);
  await sql(env, 'UPDATE requests SET approved = ? WHERE id = ?', id, r.id).run();
  return json({ ok: true });
}

// The code, typed where the sign-in was started. It is enough on its own.
async function typed(env, id, code) {
  const r = await open(env, id); if (!r) return { error: 'Sign-in expired. Start again in Fortuan.', status: 410 };
  const sent = await sql(env, "SELECT email FROM tickets WHERE request = ? AND kind = 'code' AND until > ?", r.id, Date.now()).first();
  if (!sent) return { error: 'Ask for a code first.', status: 400 };
  // Six digits can be guessed, so: five tries a sign-in, twenty a day for one address.
  if (!await allow(env, 'code:' + r.id, 5, LIFE) || !await allow(env, 'try:' + sent.email, 20, DAY)) return { error: 'Too many tries. Use another way in.', status: 429 };
  const k = await spend(env, await sha(`code:${r.id}:${String(code || '').replace(/\D/g, '')}`));
  if (!k || k.until < Date.now()) return { error: 'Wrong code.', status: 400 };
  const account_ = await account(env, { kind: 'mail', subject: k.email, email: k.email }, r.adding);
  if (!account_) return { error: 'That address belongs to another account.', status: 409 };
  await sql(env, 'UPDATE requests SET approved = ? WHERE id = ?', account_, r.id).run();
  return { ok: true, account: account_, request: r.id };
}

const last = (env, request) => sql(env, 'SELECT * FROM sends WHERE request = ? ORDER BY at DESC, rowid DESC LIMIT 1', request).first();

// Where the mail stands. Called while the app or the page waits: not delivered after 30 s,
// the same sign-in goes once more, through the other group.
async function chase(env, req, r) {
  const s = await last(env, r.id); if (!s) return 'none';
  if (s.state !== 'sent') return s.state;
  if (s.retried || !hooked(env, s.provider) || Date.now() - s.at < 30e3) return 'sent';
  // Only one asker gets to do it.
  const claim = await sql(env, "UPDATE sends SET retried = 1 WHERE id = ?1 AND NOT EXISTS (SELECT 1 FROM sends WHERE request = ?2 AND retried = 1)", s.id, r.id).run();
  const k = claim.meta.changes && await sql(env, "SELECT email FROM tickets WHERE request = ? AND kind = 'code' AND until > ?", r.id, Date.now()).first();
  if (k) {
    await signInMail(env, req, r, k.email, { after: s.provider, extra: true });
    if (await mail.judge(env, s.provider)) await alarm(env, 'late:' + s.provider, `${s.provider} brings sign-in mail late. It rests for 30 minutes.`);
  }
  return 'sent';
}

// The owner hears of it, at most once a day each.
async function alarm(env, key, text) {
  if (!env.OWNER_EMAIL || !await allow(env, key, 1, DAY)) return;
  await mail.send(env, { to: env.OWNER_EMAIL, subject: 'Fortuan sign-in mail', text, html: `<p>${esc(text)}</p>` });
}

// Tells the owner once a day when 80 % of the day's mail is used.
async function warn(env) {
  if (mail.used(await mail.state(env)) >= RESERVE) await alarm(env, 'warn', "80 % of today's sign-in mail is used.");
}

// ---- the browser ----

// Six digits send themselves. The page also asks how the mail is doing, so a refused address shows at once.
const WATCH = id => `const said=document.getElementById('said'),c=document.getElementById('c');let sent=0;
c.oninput=()=>{if(!sent&&c.value.replace(/\\D/g,'').length===6){sent=1;c.form.requestSubmit()}};
const t=setInterval(async()=>{try{const s=await(await fetch('/api/sent?r=${encodeURIComponent(id)}')).json();
if(s.mail==='bounced')said.textContent='That address refused the mail. Check it or use another way.';if(s.mail==='gone')clearInterval(t)}catch{}},5000);`;

async function chooser(env, id, typed = '') {
  const r = await open(env, id); if (!r) return gone();
  const q = encodeURIComponent(id);
  const email = `<form method="post" action="/in"><input type="hidden" name="r" value="${esc(id)}"><input type="email" name="email" placeholder="Email" aria-label="Email" autocomplete="email" value="${esc(typed)}" required><button class="main">Email me a sign-in mail</button></form>`;
  const other = ready(env).map(p => `<a class="b" href="/auth/${p}?r=${q}">${SERVICES[p].name}</a>`).join('') + (r.adding ? '' : `<button id="pk" data-t="${esc(id)}">Passkey</button>`);
  // After two mails, the ways that need none come first.
  const { n } = await sql(env, 'SELECT COUNT(*) AS n FROM sends WHERE request = ?', r.id).first();
  const body = `<p class="q">${r.adding ? 'Add a way in' : 'On ' + esc(r.computer)}</p>${n >= 2 ? other + email : email + other}<p id="said" class="q"></p>`;
  return page('Sign in', body, { script: r.adding ? '' : passkey.SCRIPT });
}

async function away(env, req, p, id) {
  const r = await open(env, id); if (!r) return gone();
  const state = random(), verifier = random(), redirect = `${origin(env, req)}/auth/${p}/back`;
  await sql(env, 'INSERT INTO tickets (key, request, kind, subject, email, until) VALUES (?,?,?,?,?,?)', await sha(state), r.id, 'state', p, verifier, Date.now() + LIFE).run();
  const u = new URL(SERVICES[p].auth);
  u.search = new URLSearchParams({ response_type: 'code', client_id: keys(env, p)[0], redirect_uri: redirect, scope: SERVICES[p].scope, state, code_challenge: await sha(verifier), code_challenge_method: 'S256' });
  return new Response(null, { status: 302, headers: { location: u.href, 'set-cookie': `__Host-s=${state}; Path=/; Secure; HttpOnly; SameSite=Lax; Max-Age=900`, 'cache-control': 'no-store' } });
}

async function back(env, req, p, url) {
  const state = url.searchParams.get('state') || '', code = url.searchParams.get('code');
  // Only the browser that left may come back.
  if (!code || !(req.headers.get('cookie') || '').split(/;\s*/).includes('__Host-s=' + state)) return gone();
  const s = await find(env, state, 'state'); if (!s || s.subject !== p || !await spend(env, s.key)) return gone();
  let who; try { who = await identify(env, p, code, s.email, `${origin(env, req)}/auth/${p}/back`); }
  catch (e) { console.warn(e.message); return page('Not signed in', `<p>${SERVICES[p].name} did not answer. Start again in Fortuan or use another way.</p>`, { status: 502 }); }
  const t = await ticket(env, s.request, p, who.subject, who.email);
  return new Response(null, { status: 303, headers: { location: '/l/' + t, 'cache-control': 'no-store' } });
}

// Opening the link only shows this page: mail scanners open links by themselves.
async function confirm(env, t) {
  const k = await find(env, t); if (!k) return gone();
  const r = await sql(env, 'SELECT * FROM requests WHERE id = ? AND until > ? AND approved IS NULL', k.request, Date.now()).first(); if (!r) return gone();
  const into = r.adding && (await sql(env, 'SELECT email FROM accounts WHERE id = ?', r.adding).first())?.email;
  return page(r.adding ? 'Add way in?' : 'Sign in?', `<p>${r.adding ? `To account ${esc(into || 'of ' + r.computer)}` : 'On ' + esc(r.computer)}</p>
<p class="n">${r.number.slice(0, 3)} ${r.number.slice(3)}</p><p class="q">Press only if Fortuan shows this number.</p>
<form method="post"><button class="main">${r.adding ? 'Add' : 'Sign in on ' + esc(r.computer)}</button></form>`);
}

// The account a proven way belongs to. Joined only by an address the service says is verified.
async function account(env, k, adding) {
  const now = Date.now(), way = await sql(env, 'SELECT account FROM ways WHERE provider = ? AND subject = ?', k.kind, k.subject).first();
  if (adding && way && way.account !== adding) return null;
  if (way) return way.account;
  let id = adding;
  if (!id && k.email) {
    await sql(env, 'INSERT INTO accounts (id, email, at) VALUES (?,?,?) ON CONFLICT(email) DO NOTHING', crypto.randomUUID(), k.email, now).run();
    id = (await sql(env, 'SELECT id FROM accounts WHERE email = ?', k.email).first()).id;
  }
  if (!id) { id = crypto.randomUUID(); await sql(env, 'INSERT INTO accounts (id, at) VALUES (?,?)', id, now).run(); }
  await sql(env, 'INSERT INTO ways (provider, subject, account, at) VALUES (?,?,?,?)', k.kind, k.subject, id, now).run();
  return id;
}

async function approve(env, t) {
  const seen = await find(env, t), k = seen && await spend(env, seen.key); if (!k) return gone();
  const r = await sql(env, 'SELECT * FROM requests WHERE id = ? AND until > ? AND approved IS NULL', k.request, Date.now()).first(); if (!r) return gone();
  const id = await account(env, k, r.adding);
  if (!id) return page('Already in use', '<p>That way in belongs to another account.</p>', { status: 409 });
  await sql(env, 'UPDATE requests SET approved = ? WHERE id = ?', id, r.id).run();
  return done(env, r.id, id);
}

// Signed in. A passkey is an extra, offered and never needed.
async function done(env, request, account_) {
  const e = await ticket(env, request, 'enrol', account_, null);
  return page('Signed in', `<p>Go back to Fortuan.</p><button id="pk" data-make="1" data-t="${e}">Add a passkey (optional)</button><p class="q">Fingerprint, face or computer password.</p><p id="said" class="q"></p>`, { script: passkey.SCRIPT });
}

// Where the code is typed in the browser. Six digits send themselves.
function codePage(id, note, status = 200) {
  return page('Enter code', `<p id="said" class="q">${esc(note)}</p>
<form method="post" action="/in/code"><input type="hidden" name="r" value="${esc(id)}"><input id="c" class="n" name="code" inputmode="numeric" autocomplete="one-time-code" maxlength="7" aria-label="Six-digit code" required autofocus><button class="main">Sign in</button></form>
<a class="b" href="/in?r=${encodeURIComponent(id)}">Send again or use another way</a>`, { status, script: WATCH(id) });
}

// ---- passkeys ----

async function challenge(env, req) {
  const b = await input(req), e = await find(env, b.t, 'enrol'), r = e ? null : await open(env, str(b.t, 60));
  if (!e && !r) return json({ error: 'Sign-in expired' }, 410);
  const c = random(), request = e ? e.request : r.id;
  await sql(env, "DELETE FROM tickets WHERE request = ? AND kind = 'challenge'", request).run();
  await sql(env, "INSERT INTO tickets (key, request, kind, subject, until) VALUES (?,?,'challenge',?,?)", await sha('c:' + request), request, c, Date.now() + LIFE).run();
  if (!e) return json({ challenge: c });
  const a = await sql(env, 'SELECT email FROM accounts WHERE id = ?', e.subject).first();
  return json({ challenge: c, user: b64(bytes(e.subject)), name: a?.email || 'Fortuan' });
}

async function addPasskey(env, req) {
  const b = await input(req), e = await find(env, b.t, 'enrol'); if (!e) return json({ error: 'Sign-in expired' }, 410);
  const c = await spend(env, await sha('c:' + e.request)); if (!c) return json({ error: 'Try again' }, 400);
  let k; try { k = await passkey.created(b, c.subject, origin(env, req)); } catch { return json({ error: 'Passkey not saved' }, 400); }
  if (!await spend(env, e.key)) return json({ error: 'Sign-in expired' }, 410);
  await sql(env, 'INSERT INTO passkeys (id, account, alg, key, at) VALUES (?,?,?,?,?) ON CONFLICT(id) DO NOTHING', k.id, e.subject, k.alg, k.key, Date.now()).run();
  return json({ ok: true });
}

async function usePasskey(env, req) {
  const b = await input(req), r = await open(env, str(b.t, 60)); if (!r || r.adding) return json({ error: 'Sign-in expired' }, 410);
  const c = await spend(env, await sha('c:' + r.id)), k = await sql(env, 'SELECT * FROM passkeys WHERE id = ?', str(b.id, 400)).first();
  try { if (!c || !k) throw 0; await passkey.used(b, k, c.subject, origin(env, req)); } catch { return json({ error: 'Passkey not known' }, 400); }
  await sql(env, 'INSERT INTO ways (provider, subject, account, at) VALUES (?,?,?,?) ON CONFLICT DO NOTHING', 'passkey', k.id, k.account, Date.now()).run();
  return json({ next: '/l/' + await ticket(env, r.id, 'passkey', k.id, null) });
}

// ---- a signed-in computer ----

// Let in a new computer by its number: no mail needed. First shows its name, then `yes`.
async function letIn(env, req, s) {
  const b = await input(req), number = String(b.number || '').replace(/\s/g, '');
  if (!await allow(env, 'letin:' + s.account, 10, HOUR)) return json({ error: 'Too many tries. Wait an hour.' }, 429);
  const { results } = await sql(env, 'SELECT * FROM requests WHERE number = ? AND until > ? AND approved IS NULL AND adding IS NULL LIMIT 2', number, Date.now()).all();
  if (results.length !== 1) return json({ error: 'No computer shows that number.' }, 404);
  if (b.yes !== true) return json({ computer: results[0].computer });
  await sql(env, 'UPDATE requests SET approved = ? WHERE id = ?', s.account, results[0].id).run();
  return json({ ok: true });
}

async function me(env, s) {
  const [a, w, c, p] = await env.DB.batch([
    sql(env, 'SELECT email, at FROM accounts WHERE id = ?', s.account),
    sql(env, 'SELECT provider, at FROM ways WHERE account = ?', s.account),
    sql(env, 'SELECT computer, at, seen FROM sessions WHERE account = ? ORDER BY seen DESC', s.account),
    sql(env, 'SELECT at FROM passkeys WHERE account = ?', s.account)
  ]);
  return json({ pass: await pass(env, s.account, a.results[0]?.email || '', s.computer), email: a.results[0]?.email || '', since: a.results[0]?.at, ways: w.results, computers: c.results, passkeys: p.results });
}

async function remove(env, id) {
  await env.DB.batch([
    sql(env, 'DELETE FROM tickets WHERE request IN (SELECT id FROM requests WHERE adding = ?1 OR approved = ?1) OR (kind = \'enrol\' AND subject = ?1)', id),
    sql(env, 'DELETE FROM requests WHERE adding = ?1 OR approved = ?1', id),
    sql(env, "DELETE FROM tickets WHERE kind = 'out' AND request = ?", id),
    ...['ways', 'passkeys', 'sessions'].map(t => sql(env, `DELETE FROM ${t} WHERE account = ?`, id)),
    sql(env, 'DELETE FROM accounts WHERE id = ?', id)
  ]);
  return json({ gone: true });
}

async function route(req, env) {
  const url = new URL(req.url), path = url.pathname, m = req.method;
  // Delivery reports come first: a service sends many from one address.
  const report = /^\/hook\/(ses|resend|mailjet|smtp2go|brevo|ahasend)(?:\/([\w-]+))?$/.exec(path);
  if (report && m === 'POST') {
    const changed = await hook(env, req, report[1], report[2]);
    if (changed === null) return json({ error: 'Not found' }, 404);
    if (changed && await mail.judge(env, report[1])) await alarm(env, 'late:' + report[1], `${report[1]} brings sign-in mail late. It rests for 30 minutes.`);
    return json({ ok: true });
  }
  if (path === '/api/sent' && m === 'GET') { const r = await open(env, url.searchParams.get('r') || ''); return json({ mail: r ? await chase(env, req, r) : 'gone' }); }
  if (env.LIMIT && m !== 'GET' && !(await env.LIMIT.limit({ key: req.headers.get('cf-connecting-ip') || 'local' })).success) return json({ error: 'Too many at once. Wait a minute.' }, 429);
  if (path === '/api/start' && m === 'POST') return start(env, req);
  if (path === '/api/wait' && m === 'GET') return waiting(env, req);
  if (path === '/api/mail' && m === 'POST') { const b = await input(req), a = await sendLink(env, req, str(b.id, 60), address(b.email)); return json(a.error ? { error: a.error } : a, a.status || 200); }
  if (path === '/api/ways' && m === 'GET') return json({ services: ready(env), mail: mail.used(await mail.state(env)) < 1 });
  if (path === '/in' && m === 'GET') return chooser(env, url.searchParams.get('r') || '', str(url.searchParams.get('e'), 255));
  if (path === '/in' && m === 'POST') {
    const b = await input(req), a = await sendLink(env, req, str(b.r, 60), address(b.email));
    if (a.error) return page('Not sent', `<p>${a.error}</p><a class="b" href="/in?r=${encodeURIComponent(str(b.r, 60))}&e=${encodeURIComponent(str(b.email, 255))}">Back</a>`, { status: a.status });
    return codePage(str(b.r, 60), a.busy ? 'Mail is busy today. Nothing after 2 minutes? Use another way in.' : 'Mail sent. Press its button on your computer, or type its code here.');
  }
  if (path === '/in/code' && m === 'POST') {
    const b = await input(req), id = str(b.r, 60), a = await typed(env, id, b.code);
    if (a.ok) return done(env, a.request, a.account);
    return a.status === 410 ? gone() : codePage(id, a.error, a.status);
  }
  if (path === '/api/open' && m === 'POST') return pressed(env, req);
  const button = /^\/o\/([\w-]{43})$/.exec(path);
  if (button && m === 'GET') return openApp(env, req, button[1]);
  if (path === '/api/code' && m === 'POST') {
    const b = await input(req), a = await typed(env, str(b.id, 60), b.code);
    return json(a.ok ? { ok: true } : { error: a.error }, a.status || 200);
  }
  const auth = /^\/auth\/(google|microsoft|discord|github)(\/back)?$/.exec(path);
  if (auth && m === 'GET' && ready(env).includes(auth[1])) return auth[2] ? back(env, req, auth[1], url) : away(env, req, auth[1], url.searchParams.get('r') || '');
  const link = /^\/l\/([\w-]{43})$/.exec(path);
  if (link && m === 'GET') return confirm(env, link[1]);
  if (link && m === 'POST') return approve(env, link[1]);
  const bye = /^\/out\/([\w-]{43})$/.exec(path);
  if (bye && (m === 'GET' || m === 'POST')) return out(env, bye[1], m === 'POST');
  if (path === '/passkey/challenge' && m === 'POST') return challenge(env, req);
  if (path === '/passkey/add' && m === 'POST') return addPasskey(env, req);
  if (path === '/passkey/use' && m === 'POST') return usePasskey(env, req);
  // For watching from outside: is the server and its database up, and can mail still go out?
  if (path === '/api/health' && m === 'GET') {
    const list = await mail.state(env), full = env.OWNER_KEY && req.headers.get('authorization') === 'Bearer ' + env.OWNER_KEY;
    return json({ ok: true, mail: mail.used(list) < 1, ...(full ? { services: list } : {}) });
  }
  if (path.startsWith('/api/')) {
    const s = await session(env, req);
    if (!s) return json({ error: 'Not signed in' }, 401);
    if (path === '/api/me' && m === 'GET') return me(env, s);
    if (path === '/api/letin' && m === 'POST') return letIn(env, req, s);
    if (path === '/api/signout' && m === 'POST') { await sql(env, 'DELETE FROM sessions WHERE key = ?', s.key).run(); return json({ ok: true }); }
    if (path === '/api/signout-all' && m === 'POST') { await sql(env, 'DELETE FROM sessions WHERE account = ?', s.account).run(); return json({ ok: true }); }
    if (path === '/api/account' && m === 'DELETE') return remove(env, s.account);
  }
  return json({ error: 'Not found' }, 404);
}

export default {
  async fetch(req, env) {
    // A server fault is never "signed out": the app keeps its key and tries again later.
    try { return await route(req, env); } catch (e) { console.error(e); return json({ error: 'Sign-in is not available right now.' }, 503); }
  },
  async scheduled(_, env) {
    const now = Date.now();
    await env.DB.batch([
      sql(env, 'DELETE FROM requests WHERE until < ?', now), sql(env, 'DELETE FROM tickets WHERE until < ?', now),
      sql(env, 'DELETE FROM hits WHERE at < ?', now - DAY), sql(env, 'DELETE FROM sessions WHERE seen < ?', now - YEAR),
      sql(env, 'DELETE FROM sends WHERE at < ?', now - DAY), sql(env, 'DELETE FROM mail WHERE day < ?', new Date(now - 62 * DAY).toISOString().slice(0, 10))
    ]);
  }
};
