// The post office between a phone and Fortuan. It passes locked parcels on and can't open them; it keeps nothing.
//   Fortuan: GET  /api/pull/<room>?after=N   waits up to 20 s; [N for next time u32][1 while a phone is here u32], then a row of [length u32][parcel]
//            POST /api/push/<room>           one parcel for the phone
//   phone:   WebSocket /api/phone/<room>
// A room is there as long as Fortuan asks for it. Its name comes from the secret in the code, so only the two know it.
const HERE = 45000, WAIT = 20000, MOST = 8 << 20, BIG = 64 << 10;

export default {
  async fetch(req, env) {
    const [, what, room] = new URL(req.url).pathname.match(/^\/api\/(pull|push|phone)\/([\w-]{22})$/) || [];
    if (!what) return new Response('Not found', { status: 404 });
    if (env.LIMIT && !(await env.LIMIT.limit({ key: req.headers.get('cf-connecting-ip') || 'local' })).success) return new Response('Too many at once', { status: 429 });
    return env.ROOM.get(env.ROOM.idFromName(room)).fetch(req);
  }
};

export class Room {
  constructor() { this.seen = 0; this.queue = []; this.next = 0; this.size = 0; this.phone = null; this.waiting = new Set(); }
  wake() { for (const f of this.waiting) f(); }
  leave(ws) { if (this.phone === ws) { this.phone = null; this.wake(); } }

  async fetch(req) {
    const url = new URL(req.url), what = url.pathname.split('/')[2], now = Date.now();
    if (what === 'phone') {
      if (req.headers.get('upgrade') !== 'websocket') return new Response('Not found', { status: 404 });
      const [there, ws] = Object.values(new WebSocketPair());
      ws.accept();
      ws.binaryType = 'arraybuffer';
      if (now - this.seen > HERE) { ws.close(4404, 'This code is not in use'); return new Response(null, { status: 101, webSocket: there }); }
      const was = this.phone;
      this.phone = ws;
      was?.close(4409, 'Another phone took over');
      ws.addEventListener('message', e => {
        if (this.phone !== ws || typeof e.data === 'string') return;
        const n = e.data.byteLength;
        if (n > BIG || this.size + n > MOST) return ws.close(1009, 'Too much at once');
        this.queue.push(e.data); this.size += n; this.next++;
        this.wake();
      });
      ws.addEventListener('close', () => this.leave(ws));
      ws.addEventListener('error', () => this.leave(ws));
      this.wake();
      return new Response(null, { status: 101, webSocket: there });
    }
    this.seen = now;
    if (what === 'push') {
      if (req.method !== 'POST') return new Response('Not found', { status: 404 });
      const b = await req.arrayBuffer();
      if (b.byteLength > BIG) return new Response('Too much at once', { status: 413 });
      if (!this.phone) return new Response('No phone', { status: 409 });
      try { this.phone.send(b); } catch { this.leave(this.phone); return new Response('No phone', { status: 409 }); }
      return new Response(null, { status: 204 });
    }
    const said = Math.max(0, Math.floor(+url.searchParams.get('after')) || 0), after = said > this.next ? 0 : said, knew = url.searchParams.get('phone') === '1';
    // what Fortuan has got is thrown away
    while (this.queue.length && this.next - this.queue.length < after) this.size -= this.queue.shift().byteLength;
    if (!this.queue.length && !!this.phone === knew) await new Promise(done => {
      const f = () => { clearTimeout(t); this.waiting.delete(f); done(); }, t = setTimeout(f, WAIT);
      this.waiting.add(f);
    });
    if (this.queue[0]?.byteLength > 1000) await new Promise(done => setTimeout(done, 150));   // sound comes in many small parcels: fewer trips
    this.seen = Date.now();
    const all = this.queue, out = new Uint8Array(all.reduce((s, b) => s + 4 + b.byteLength, 8)), v = new DataView(out.buffer);
    v.setUint32(0, this.next, true); v.setUint32(4, this.phone ? 1 : 0, true);
    let at = 8;
    for (const b of all) { v.setUint32(at, b.byteLength, true); out.set(new Uint8Array(b), at + 4); at += 4 + b.byteLength; }
    return new Response(out, { headers: { 'content-type': 'application/octet-stream', 'cache-control': 'no-store' } });
  }
}
