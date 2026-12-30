// The same server on any machine with Node 22: DB=login.db ORIGIN=https://... node node.js
// Put it behind HTTPS. Secrets come from the environment, under the same names.
import { createServer } from 'node:http';
import worker from './src/worker.js';
import { open } from './src/sqlite.js';

const env = { ...process.env, DB: open(process.env.DB || 'login.db') };
if (!env.ORIGIN) throw new Error('Set ORIGIN');

createServer(async (q, r) => {
  try {
    const parts = []; let size = 0;
    for await (const c of q) { if ((size += c.length) > 200000) { r.writeHead(413).end(); return; } parts.push(c); }
    const headers = new Headers(Object.entries(q.headers).filter(([, v]) => typeof v === 'string'));
    // Never trust what a caller says its address is.
    headers.set('cf-connecting-ip', q.socket.remoteAddress || 'local');
    const res = await worker.fetch(new Request(new URL(q.url, env.ORIGIN), { method: q.method, headers, body: size ? Buffer.concat(parts) : undefined }), env);
    const out = Object.fromEntries(res.headers); if (res.headers.has('set-cookie')) out['set-cookie'] = res.headers.getSetCookie();
    r.writeHead(res.status, out).end(Buffer.from(await res.arrayBuffer()));
  } catch (e) { console.error(e); r.writeHead(500).end(); }
}).listen(+(process.env.PORT || 8787));
setInterval(() => worker.scheduled(null, env).catch(e => console.error(e)), 864e5);
