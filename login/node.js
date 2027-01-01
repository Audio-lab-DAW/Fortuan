// The same server on any machine with Node 22: DB=login.db ORIGIN=https://... node node.js
// Put it behind HTTPS. Secrets come from the environment, under the same names.
// It listens on this machine only (HOST names another address). A proxy elsewhere: PROXY=its address (commas for more).
import { createServer } from 'node:http';
import worker from './src/worker.js';
import { open } from './src/sqlite.js';

const env = { ...process.env, DB: open(process.env.DB || 'login.db') };
if (!env.ORIGIN) throw new Error('Set ORIGIN');

// The caller's address: the proxy's own entry at the end of X-Forwarded-For, and only from the proxy.
const proxies = new Set(['127.0.0.1', '::1', ...(process.env.PROXY || '').split(',').map(s => s.trim()).filter(Boolean)]);
const plain = a => (a || 'local').replace(/^::ffff:/, '');
function caller(q) {
  const from = plain(q.socket.remoteAddress);
  return proxies.has(from) && String(q.headers['x-forwarded-for'] || '').split(',').pop().trim() || from;
}

// What Cloudflare does for the Worker (wrangler.jsonc, "ratelimits"): 20 writes a minute for each address.
const counts = new Map();
setInterval(() => counts.clear(), 60000);
env.LIMIT = { limit: async ({ key }) => { counts.set(key, (counts.get(key) || 0) + 1); return { success: counts.get(key) <= 20 }; } };

createServer(async (q, r) => {
  try {
    const parts = []; let size = 0;
    for await (const c of q) { if ((size += c.length) > 200000) { r.writeHead(413).end(); return; } parts.push(c); }
    const headers = new Headers(Object.entries(q.headers).filter(([, v]) => typeof v === 'string'));
    // Never trust what a caller says its address is.
    headers.set('cf-connecting-ip', caller(q));
    const res = await worker.fetch(new Request(new URL(q.url, env.ORIGIN), { method: q.method, headers, body: size ? Buffer.concat(parts) : undefined }), env);
    const out = Object.fromEntries(res.headers); if (res.headers.has('set-cookie')) out['set-cookie'] = res.headers.getSetCookie();
    r.writeHead(res.status, out).end(Buffer.from(await res.arrayBuffer()));
  } catch (e) { console.error(e); r.writeHead(500).end(); }
}).listen(+(process.env.PORT || 8787), process.env.HOST || '127.0.0.1');
setInterval(() => worker.scheduled(null, env).catch(e => console.error(e)), 864e5);
