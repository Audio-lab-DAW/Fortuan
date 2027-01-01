// node.js on a server of our own, behind a proxy: every caller is counted by its own address, not the proxy's.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { createServer } from 'node:net';

const free = () => new Promise(ok => { const s = createServer(); s.listen(0, '127.0.0.1', () => { const { port } = s.address(); s.close(() => ok(port)); }); });

test('behind a proxy each caller has its own limit', async () => {
  const port = await free(), url = `http://127.0.0.1:${port}`;
  const server = spawn(process.execPath, ['node.js'], { env: { PATH: process.env.PATH, PORT: port, ORIGIN: url, DB: ':memory:' }, stdio: ['ignore', 'ignore', 'inherit'] });
  try {
    for (let i = 0; i < 100; i++) { try { await fetch(url + '/api/health'); break; } catch { await new Promise(ok => setTimeout(ok, 50)); } }
    const start = async forwarded => (await fetch(url + '/api/start', { method: 'POST', headers: { 'content-type': 'application/json', 'x-forwarded-for': forwarded, 'cf-connecting-ip': '192.0.2.99' }, body: '{"computer":"MacBook"}' })).status;
    for (let i = 0; i < 20; i++) assert.equal(await start('203.0.113.5'), 200);
    assert.equal(await start('203.0.113.5'), 429);
    assert.equal(await start('198.51.100.7'), 200, 'another caller is not held back');
    // what a caller writes in front of the proxy's own entry does not count
    assert.equal(await start('198.51.100.8, 203.0.113.5'), 429);
  } finally { server.kill(); }
});
