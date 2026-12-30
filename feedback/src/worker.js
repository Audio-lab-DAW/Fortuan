import start from '../public/questions.json' with { type: 'json' };

const MAX = { text: 4000, more: 2000, contact: 200, daw: 60, ver: 20, os: 60 };
// So D1's free 500 MB cannot fill: only the newest are kept.
const KEEP = { pictures: 450, crashes: 5000, lessons: 50000 }, PIC = 700000, FRESH = 15 * 60e3, DAY = 864e5;
const FRAME = /^[^+\n]{1,90}\+0x[0-9a-f]{1,16}$/;
// A crash, a run ended from outside in a command, sound that came too late, pictures that came too late.
const KINDS = ['crash', 'froze', 'late', 'slow'];
const USED = ['', 'no', 'looked', 'made', 'often'];
const json = (v, status = 200) => new Response(JSON.stringify(v), { status, headers: { 'content-type': 'application/json', 'cache-control': 'no-store', 'x-content-type-options': 'nosniff' } });
const str = (v, max) => typeof v === 'string' ? v.replace(/[\u0000-\u0008\u000b-\u001f\u007f]/g, '').trim().slice(0, max) : '';

async function page(env) {
  const r = await env.DB.prepare('SELECT json FROM page WHERE id = 1').first();
  return r ? JSON.parse(r.json) : start;
}
async function same(a, b) {
  const h = s => crypto.subtle.digest('SHA-256', new TextEncoder().encode(s));
  const [x, y] = (await Promise.all([h(a), h(b)])).map(v => new Uint8Array(v));
  let d = 0; for (let i = 0; i < x.length; i++) d |= x[i] ^ y[i];
  return d === 0;
}
const has = async (req, key) => !!key && same(req.headers.get('authorization') || '', 'Bearer ' + key);
const owner = (req, env) => has(req, env.OWNER_KEY);

const count = (env, votes, by) => Object.entries(votes).map(([id, v]) =>
  env.DB.prepare(`INSERT INTO tally (id, ${v}) VALUES (?1, MAX(?2, 0)) ON CONFLICT(id) DO UPDATE SET ${v} = MAX(${v} + ?2, 0)`).bind(id, by));

async function busy(req, env) {
  const who = req.headers.get('cf-connecting-ip') || 'local';
  if (env.LIMIT && !(await env.LIMIT.limit({ key: who })).success) return json({ error: 'Too many at once. Wait a minute and send again.' }, 429);
}
// What a stranger sent, as an object, or the refusal.
async function body(req, env) {
  const no = await busy(req, env); if (no) return { no };
  const raw = await req.text();
  if (raw.length > 20000) return { no: json({ error: 'That is too long to send.' }, 413) };
  let b; try { b = JSON.parse(raw); } catch {}
  if (!b || typeof b !== 'object') return { no: json({ error: 'That could not be read.' }, 400) };
  return { b };
}
// Deletes all but the newest rows of a table.
const trim = (env, table) => env.DB.prepare(`DELETE FROM ${table} WHERE id IN (SELECT id FROM ${table} ORDER BY at DESC, rowid DESC LIMIT -1 OFFSET ?)`).bind(KEEP[table]);

async function send(req, env) {
  const { b, no } = await body(req, env); if (no) return no;
  // A field people never see. Only programs fill it in; they are told all is well.
  if (b.website) return json({ id: crypto.randomUUID() });
  const q = await page(env);
  const votes = {};
  for (const s of q.statements) { const v = b.votes?.[s.id]; if (v === 'y' || v === 'n' || v === 'm') votes[s.id] = v; }
  const a = {
    id: crypto.randomUUID(), at: Date.now(),
    src: str(b.src, 40).toLowerCase().replace(/[^a-z0-9-]/g, '') || 'direct',
    text: str(b.text, MAX.text), more: str(b.more, MAX.more), daw: str(b.daw, MAX.daw), contact: str(b.contact, MAX.contact), ver: str(b.ver, MAX.ver), os: str(b.os, MAX.os),
    // one of the page's topics, or one the person named in the app: "own:Drums"
    area: q.areas.some(x => x.id === b.area) ? b.area : /^own:\S/.test(str(b.area, 40)) ? str(b.area, 28) : '', used: USED.includes(b.used) ? b.used : ''
  };
  if (!a.text && !a.more && !a.area && !Object.keys(votes).length) return json({ error: 'There is nothing to send yet.' }, 400);
  await env.DB.batch([
    env.DB.prepare('INSERT INTO answers (id,at,src,text,area,more,used,daw,votes,contact,ver,os) VALUES (?,?,?,?,?,?,?,?,?,?,?,?)')
      .bind(a.id, a.at, a.src, a.text, a.area, a.more, a.used, a.daw, JSON.stringify(votes), a.contact, a.ver, a.os),
    ...count(env, votes, 1)
  ]);
  return json({ id: a.id });
}

async function takeBack(id, env) {
  const r = await env.DB.prepare('DELETE FROM answers WHERE id = ? RETURNING votes').bind(id).first();
  if (r) await env.DB.prepare('DELETE FROM pictures WHERE id = ?').bind(id).run();
  if (r) { const c = count(env, JSON.parse(r.votes), -1); if (c.length) await env.DB.batch(c); }
  return json({ gone: !!r });
}

async function crash(req, env) {
  const { b, no } = await body(req, env); if (no) return no;
  if (!KINDS.includes(b.kind)) return json({ error: 'That could not be read.' }, 400);
  const list = (v, n, len) => (Array.isArray(v) ? v.slice(0, n) : []).map(s => str(s, len)).filter(Boolean);
  const id = crypto.randomUUID();
  await env.DB.batch([
    env.DB.prepare('INSERT INTO crashes (id,at,kind,what,thread,ver,build,plat,os,gpu,up,now,note,stack,trail) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)')
      .bind(id, Date.now(), b.kind, str(b.what, 80), str(b.thread, 40), str(b.ver, MAX.ver), str(b.build, 20), str(b.plat, 20), str(b.os, MAX.os), str(b.gpu, 80),
        Number.isSafeInteger(b.up) && b.up >= 0 ? b.up : 0, str(b.now, 200), str(b.note, MAX.more),
        JSON.stringify(list(b.stack, 64, 120).filter(s => FRAME.test(s))), JSON.stringify(list(b.trail, 80, 100))),
    trim(env, 'crashes')
  ]);
  return json({ id });
}

// What copies of the app learned from playing (docs/native-ui/sharing.md): counts only, from people who said yes. Nothing
// that says who: no name, no id, no address, and only the day.
const LISTS = { step: 16, late: 16, loud: 16, len: 8, move: 25 }, MOST = 1e6, FEWEST = 50;
function counts(b) {
  const int = (v, lo, hi) => Number.isInteger(v) && v >= lo && v <= hi;
  if (b.v !== 1 || !int(b.notes, FEWEST, MOST)) return null;
  const out = { notes: b.notes };
  for (const [k, n] of Object.entries(LISTS)) {
    if (!Array.isArray(b[k]) || b[k].length !== n) return null;
    out[k] = b[k];
  }
  const total = a => a.reduce((s, v) => s + v, 0);
  if (![out.step, out.len, out.move].every(a => a.every(v => int(v, 0, MOST)) && total(a) <= MOST)) return null;
  // on each sixteenth: never later or harder than its own number of notes allows
  if (!out.step.every((n, i) => int(out.late[i], -200 * n, 200 * n) && int(out.loud[i], 0, 127 * n))) return null;
  return total(out.step) <= out.notes ? out : null;
}
async function lesson(req, env) {
  const { b, no } = await body(req, env); if (no) return no;
  const c = counts(b);
  if (!c) return json({ error: 'That could not be read.' }, 400);
  await env.DB.batch([
    env.DB.prepare('INSERT INTO lessons (id,at,ver,plat,data) VALUES (?,?,?,?,?)')
      .bind(crypto.randomUUID(), Math.floor(Date.now() / DAY) * DAY, str(b.ver, MAX.ver), str(b.plat, 20), JSON.stringify(c)),
    trim(env, 'lessons')
  ]);
  return json({ ok: true });
}

// The answer's random id is the permission.
async function addPicture(id, req, env) {
  const no = await busy(req, env); if (no) return no;
  const big = () => json({ error: 'That picture is too big.' }, 413);
  if (+req.headers.get('content-length') > PIC) return big();
  const data = await req.arrayBuffer();
  if (data.byteLength > PIC) return big();
  const h = new Uint8Array(data);
  if (h[0] !== 0xff || h[1] !== 0xd8 || h[2] !== 0xff) return json({ error: 'That is not a JPEG picture.' }, 400);
  const a = await env.DB.prepare('SELECT at FROM answers WHERE id = ?').bind(id).first();
  if (!a) return json({ error: 'There is no such answer.' }, 404);
  if (a.at < Date.now() - FRESH) return json({ error: 'It is too late to add a picture.' }, 403);
  // Only while the answer is still there: it may have been taken back just now.
  const [r] = await env.DB.batch([
    env.DB.prepare('INSERT INTO pictures (id,at,data) SELECT ?1,?2,?3 WHERE EXISTS (SELECT 1 FROM answers WHERE id = ?1) ON CONFLICT(id) DO NOTHING').bind(id, Date.now(), data),
    trim(env, 'pictures')
  ]);
  if (!r.meta.changes) return json({ error: 'There is already a picture.' }, 409);
  return json({ ok: true });
}

async function picture(id, env) {
  const r = await env.DB.prepare('SELECT data FROM pictures WHERE id = ?').bind(id).first();
  if (!r) return json({ error: 'Not found' }, 404);
  return new Response(new Uint8Array(r.data), { headers: { 'content-type': 'image/jpeg', 'content-disposition': `attachment; filename="${id}.jpg"`, 'cache-control': 'no-store', 'x-content-type-options': 'nosniff' } });
}

// One page of a table, oldest first.
async function since(table, pick, url, env) {
  const u = new URL(url), at = +u.searchParams.get('since') || 0, after = u.searchParams.get('after') || '';
  const { results } = await env.DB.prepare(`${pick} WHERE ${table}.at > ?1 OR (${table}.at = ?1 AND ${table}.id > ?2) ORDER BY ${table}.at, ${table}.id LIMIT 500`).bind(at, after).all();
  return results;
}

// The wish list with each wish's points: a first choice counts 3, a second 2, a third 1.
async function wishes(env) {
  const [list, all] = await env.DB.batch([
    env.DB.prepare(`SELECT w.id, w.title, w.about, w.icon, w.state, COALESCE(SUM(v.pts), 0) AS points, COUNT(v.id) AS people FROM wishes w
      LEFT JOIN (SELECT a AS id, 3 AS pts FROM ballots UNION ALL SELECT b, 2 FROM ballots UNION ALL SELECT c, 1 FROM ballots) v ON v.id = w.id
      WHERE w.state != 'hidden' GROUP BY w.id ORDER BY points DESC, people DESC, w.at, w.rowid`),
    env.DB.prepare('SELECT COUNT(*) AS n FROM ballots')
  ]);
  return json({ wishes: list.results, voters: all.results[0].n });
}

// A new top three replaces the one this browser sent before; an empty one takes it away.
async function ballot(req, env) {
  const { b, no } = await body(req, env); if (no) return no;
  const voter = str(b.voter, 36);
  if (!/^[0-9a-f-]{36}$/.test(voter) || !Array.isArray(b.picks)) return json({ error: 'That could not be read.' }, 400);
  const { results } = await env.DB.prepare("SELECT id FROM wishes WHERE state IN ('open','building')").all();
  const open = new Set(results.map(r => r.id)), picks = [...new Set(b.picks)].filter(id => open.has(id)).slice(0, 3);
  if (!picks.length) await env.DB.prepare('DELETE FROM ballots WHERE voter = ?').bind(voter).run();
  else await env.DB.prepare('INSERT INTO ballots (voter,at,a,b,c) VALUES (?1,?2,?3,?4,?5) ON CONFLICT(voter) DO UPDATE SET at=?2, a=?3, b=?4, c=?5')
    .bind(voter, Date.now(), picks[0], picks[1] || '', picks[2] || '').run();
  return json({ picks });
}

// The owner's: add or change wishes. One that is left out stays as it is; 'hidden' takes it off the page.
async function putWishes(req, env) {
  const list = await req.json().catch(() => null);
  const ok = w => /^[a-z0-9-]{1,40}$/.test(w?.id) && str(w.title, 60) && ['open', 'building', 'done', 'hidden'].includes(w.state);
  if (!Array.isArray(list) || !list.length || !list.every(ok)) return json({ error: 'Not a wish list' }, 400);
  await env.DB.batch(list.map(w => env.DB.prepare('INSERT INTO wishes (id,at,title,about,icon,state) VALUES (?1,?2,?3,?4,?5,?6) ON CONFLICT(id) DO UPDATE SET title=?3, about=?4, icon=?5, state=?6')
    .bind(w.id, Date.now(), str(w.title, 60), str(w.about, 140), str(w.icon, 20), w.state)));
  return json({ ok: true });
}

export default {
  async fetch(req, env) {
    const path = new URL(req.url).pathname, m = req.method;
    try {
      if (path === '/api/page' && m === 'GET') {
        const { results } = await env.DB.prepare('SELECT * FROM tally').all();
        return json({ ...await page(env), tally: Object.fromEntries(results.map(({ id, ...t }) => [id, t])) });
      }
      if (path === '/api/wishes' && m === 'GET') return await wishes(env);
      if (path === '/api/ballot' && m === 'PUT') return await ballot(req, env);
      if (path === '/api/answers' && m === 'POST') return await send(req, env);
      if (path === '/api/crashes' && m === 'POST') return await crash(req, env);
      if (path === '/api/lessons' && m === 'POST') return await lesson(req, env);
      const one = path.match(/^\/api\/answers\/([0-9a-f-]{36})$/);
      if (one && m === 'DELETE') return await takeBack(one[1], env);
      const pic = path.match(/^\/api\/answers\/([0-9a-f-]{36})\/picture$/);
      if (pic && m === 'PUT') return await addPicture(pic[1], req, env);
      const rep = path.match(/^\/api\/crashes\/([0-9a-f-]{36})$/);
      if (rep && m === 'DELETE') return json({ gone: !!(await env.DB.prepare('DELETE FROM crashes WHERE id = ?').bind(rep[1]).run()).meta.changes });
      // The bug watch's (tools/bugs/watch.mjs): crash reports without what people wrote, and nothing else. A key of its own.
      if (path === '/api/watch' && m === 'GET' && await has(req, env.WATCH_KEY)) {
        const results = await since('crashes', 'SELECT id,at,kind,what,thread,ver,build,plat,up,now,stack,trail FROM crashes', req.url, env);
        return json({ crashes: results.map(r => ({ ...r, stack: JSON.parse(r.stack), trail: JSON.parse(r.trail) })) });
      }
      // The owner's: read answers, pictures and crashes, change the questions.
      if (path.startsWith('/api/')) {
        if (!await owner(req, env)) return json({ error: 'Not found' }, 404);
        if (path === '/api/answers' && m === 'GET') {
          const results = await since('answers', 'SELECT answers.*, COALESCE(LENGTH(pictures.data), 0) AS pic FROM answers LEFT JOIN pictures ON pictures.id = answers.id', req.url, env);
          return json({ answers: results.map(r => ({ ...r, votes: JSON.parse(r.votes) })) });
        }
        if (pic && m === 'GET') return await picture(pic[1], env);
        if (path === '/api/crashes' && m === 'GET') {
          const results = await since('crashes', 'SELECT * FROM crashes', req.url, env);
          return json({ crashes: results.map(r => ({ ...r, stack: JSON.parse(r.stack), trail: JSON.parse(r.trail) })) });
        }
        if (path === '/api/lessons' && m === 'GET') {
          const results = await since('lessons', 'SELECT * FROM lessons', req.url, env);
          return json({ lessons: results.map(r => ({ ...r, data: JSON.parse(r.data) })) });
        }
        if (path === '/api/wishes' && m === 'PUT') return await putWishes(req, env);
        if (path === '/api/page' && m === 'PUT') {
          const q = await req.json();
          if (!Array.isArray(q?.areas) || !Array.isArray(q?.statements) || !q.statements.every(s => /^[a-z0-9-]{1,40}$/.test(s.id) && typeof s.text === 'string')) return json({ error: 'Not a page' }, 400);
          await env.DB.prepare('INSERT INTO page (id, json) VALUES (1, ?1) ON CONFLICT(id) DO UPDATE SET json = ?1').bind(JSON.stringify(q)).run();
          return json({ ok: true });
        }
      }
      return json({ error: 'Not found' }, 404);
    } catch (e) { console.error(e); return json({ error: 'It did not arrive. Your words are still here: send again in a moment.' }, 500); }
  },
  async scheduled(_, env) {
    const old = days => Date.now() - days * DAY;
    await env.DB.batch([
      env.DB.prepare("UPDATE answers SET contact = '' WHERE contact != '' AND at < ?").bind(old(365)),
      env.DB.prepare('DELETE FROM pictures WHERE at < ?').bind(old(180)),
      env.DB.prepare('DELETE FROM crashes WHERE at < ?').bind(old(365))
    ]);
  }
};
