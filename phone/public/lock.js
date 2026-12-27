// What phone and Fortuan say to each other, locked with AES-256-GCM. The secret stands in the code behind the #, which a browser
// never sends to a server. native/app/core/phone_lock.h is the other side.
// parcel: 12 random bytes, then locked: [who u8: 1 phone, 2 Fortuan][visit u32][number u32][kind u8: 0 words (JSON), 1 sound][...], little end first
const text = new TextEncoder();
const bytes = s => Uint8Array.from(atob(s.replace(/-/g, '+').replace(/_/g, '/')), c => c.charCodeAt(0));
export const b64url = b => btoa(String.fromCharCode(...b)).replace(/\+/g, '-').replace(/\//g, '_').replace(/=+$/, '');
const hash = async (word, secret) => new Uint8Array(await crypto.subtle.digest('SHA-256', new Uint8Array([...text.encode(word), ...secret])));

export async function lock(code, me = 1) {
  if (!/^[\w-]{22}$/.test(code)) return null;
  const secret = bytes(code), key = await crypto.subtle.importKey('raw', await hash('fortuan phone key', secret), 'AES-GCM', false, ['encrypt', 'decrypt']);
  const visit = crypto.getRandomValues(new Uint32Array(1))[0];
  let sent = 0, got = -1, from = null;
  return {
    room: b64url((await hash('fortuan phone room', secret)).subarray(0, 16)),
    async close(kind, body) {
      const p = new Uint8Array(10 + body.byteLength), v = new DataView(p.buffer), iv = crypto.getRandomValues(new Uint8Array(12));
      v.setUint8(0, me); v.setUint32(1, visit, true); v.setUint32(5, sent++, true); v.setUint8(9, kind); p.set(new Uint8Array(body.buffer ?? body, body.byteOffset ?? 0, body.byteLength), 10);
      const c = new Uint8Array(await crypto.subtle.encrypt({ name: 'AES-GCM', iv }, key, p)), out = new Uint8Array(12 + c.length);
      out.set(iv); out.set(c, 12);
      return out;
    },
    async open(b) {   // null = not from the other side, or an old one played again
      try {
        const p = await crypto.subtle.decrypt({ name: 'AES-GCM', iv: new Uint8Array(b, 0, 12) }, key, new Uint8Array(b, 12)), v = new DataView(p), n = v.getUint32(5, true), who = v.getUint32(1, true);
        if (v.getUint8(0) === me || (from !== null && who !== from) || n <= got) return null;
        got = n; from = who;
        return { kind: v.getUint8(9), body: new Uint8Array(p, 10) };
      } catch { return null; }
    }
  };
}
