import start from '../public/questions.json';

const MAX = { text: 4000, more: 2000, contact: 200, daw: 60, ver: 20, os: 60 };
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
const owner = async (req, env) => !!env.OWNER_KEY && same(req.headers.get('authorization') || '', 'Bearer ' + env.OWNER_KEY);

const count = (env, votes, by) => Object.entries(votes).map(([id, v]) =>
  env.DB.prepare(`INSERT INTO tally (id, ${v}) VALUES (?1, MAX(?2, 0)) ON CONFLICT(id) DO UPDATE SET ${v} = MAX(${v} + ?2, 0)`).bind(id, by));

async function send(req, env) {
  const who = req.headers.get('cf-connecting-ip') || 'local';
  if (env.LIMIT && !(await env.LIMIT.limit({ key: who })).success) return json({ error: 'Too many at once. Wait a minute and send again.' }, 429);
  const raw = await req.text();
  if (raw.length > 20000) return json({ error: 'That is too long to send.' }, 413);
  let b; try { b = JSON.parse(raw); } catch { return json({ error: 'That could not be read.' }, 400); }
  if (!b || typeof b !== 'object') return json({ error: 'That could not be read.' }, 400);
  // A field people never see. Only programs fill it in; they are told all is well.
  if (b.website) return json({ id: crypto.randomUUID() });
  const q = await page(env);
  const votes = {};
  for (const s of q.statements) { const v = b.votes?.[s.id]; if (v === 'y' || v === 'n' || v === 'm') votes[s.id] = v; }
  const a = {
    id: crypto.randomUUID(), at: Date.now(),
    src: str(b.src, 40).toLowerCase().replace(/[^a-z0-9-]/g, '') || 'direct',
    text: str(b.text, MAX.text), more: str(b.more, MAX.more), daw: str(b.daw, MAX.daw), contact: str(b.contact, MAX.contact), ver: str(b.ver, MAX.ver), os: str(b.os, MAX.os),
    area: q.areas.some(x => x.id === b.area) ? b.area : '', used: USED.includes(b.used) ? b.used : ''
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
  if (r) { const c = count(env, JSON.parse(r.votes), -1); if (c.length) await env.DB.batch(c); }
  return json({ gone: !!r });
}

export default {
  async fetch(req, env) {
    const path = new URL(req.url).pathname, m = req.method;
    try {
      if (path === '/api/page' && m === 'GET') {
        const { results } = await env.DB.prepare('SELECT * FROM tally').all();
        return json({ ...await page(env), tally: Object.fromEntries(results.map(({ id, ...t }) => [id, t])) });
      }
      if (path === '/api/answers' && m === 'POST') return send(req, env);
      const one = path.match(/^\/api\/answers\/([0-9a-f-]{36})$/);
      if (one && m === 'DELETE') return takeBack(one[1], env);
      // The owner's two: read the answers, change the questions.
      if (path.startsWith('/api/')) {
        if (!await owner(req, env)) return json({ error: 'Not found' }, 404);
        if (path === '/api/answers' && m === 'GET') {
          const u = new URL(req.url), since = +u.searchParams.get('since') || 0, after = u.searchParams.get('after') || '';
          const { results } = await env.DB.prepare('SELECT * FROM answers WHERE at > ?1 OR (at = ?1 AND id > ?2) ORDER BY at, id LIMIT 500').bind(since, after).all();
          return json({ answers: results.map(r => ({ ...r, votes: JSON.parse(r.votes) })) });
        }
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
    await env.DB.prepare("UPDATE answers SET contact = '' WHERE contact != '' AND at < ?").bind(Date.now() - 365 * 864e5).run();
  }
};
