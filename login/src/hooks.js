// Delivery reports from the mail services: "accepted" is not "arrived".
import { bytes, sql } from './util.js';

// Without reports nothing is sent twice.
const SIGNED = { resend: ['svix', 'RESEND_HOOK'], ahasend: ['webhook', 'AHASEND_HOOK'] };
export const hooked = (env, name) => !!env[SIGNED[name]?.[1] || 'HOOK_KEY'];

async function equal(a, b) {
  const [x, y] = (await Promise.all([a, b].map(s => crypto.subtle.digest('SHA-256', bytes(s))))).map(v => new Uint8Array(v));
  let d = 0; for (let i = 0; i < x.length; i++) d |= x[i] ^ y[i];
  return d === 0;
}

// Resend and AhaSend sign what they send: HMAC over "id.time.body".
async function signed(env, req, name, raw) {
  const [head, secret] = SIGNED[name], h = k => req.headers.get(`${head}-${k}`);
  const id = h('id'), at = h('timestamp'), got = h('signature') || '';
  if (!env[secret] || !id || !(Math.abs(Date.now() / 1000 - at) < 300)) return false;
  // Resend's key is what follows "whsec_", decoded. AhaSend's is the whole text as it is.
  const k = name === 'resend' ? Uint8Array.from(atob(env[secret].replace(/^whsec_/, '')), c => c.charCodeAt(0)) : bytes(env[secret]);
  const key = await crypto.subtle.importKey('raw', k, { name: 'HMAC', hash: 'SHA-256' }, false, ['sign']);
  const want = 'v1,' + btoa(String.fromCharCode(...new Uint8Array(await crypto.subtle.sign('HMAC', key, bytes(`${id}.${at}.${raw}`)))));
  for (const s of got.split(' ')) if (await equal(s, want)) return true;
  return false;
}

// Each service's words for one event, as [its reference, 'delivered' or 'bounced'].
const READ = {
  resend: e => [e.data?.email_id, { 'email.delivered': 'delivered', 'email.bounced': 'bounced', 'email.failed': 'bounced' }[e.type]],
  mailjet: e => [e.CustomID, { sent: 'delivered', bounce: 'bounced', blocked: 'bounced' }[e.event]],
  smtp2go: e => [e.email_id, { delivered: 'delivered', bounce: e.bounce === 'soft' ? '' : 'bounced', reject: 'bounced' }[e.event]],
  brevo: e => [e['message-id'], { delivered: 'delivered', hard_bounce: 'bounced', blocked: 'bounced', invalid_email: 'bounced' }[e.event]],
  ses: e => [e.mail?.messageId, { Delivery: 'delivered', Bounce: e.bounce?.bounceType === 'Transient' ? '' : 'bounced', Reject: 'bounced' }[e.eventType || e.notificationType]],
  ahasend: e => [e.data?.id, { 'message.delivered': 'delivered', 'message.bounced': 'bounced', 'message.failed': 'bounced' }[e.type]]
};

async function unwrap(env, e) {
  if (e?.Type === 'SubscriptionConfirmation') {
    const u = URL.canParse(e.SubscribeURL) && new URL(e.SubscribeURL);
    if (u && u.protocol === 'https:' && /^sns\.[a-z0-9-]+\.amazonaws\.com$/.test(u.hostname)) await (env.FETCH || fetch)(u.href, { signal: AbortSignal.timeout(5000) });
    return null;
  }
  if (e?.Type !== 'Notification') return e;
  try { return JSON.parse(e.Message); } catch { return null; }
}

// null: not from the service. Otherwise whether anything changed.
export async function hook(env, req, name, secret) {
  const raw = await req.text(); if (raw.length > 200000) return null;
  // The others do not sign: their address holds a secret only they were given.
  if (SIGNED[name] ? !await signed(env, req, name, raw) : !env.HOOK_KEY || !await equal(secret || '', env.HOOK_KEY)) return null;
  let list; try { list = [JSON.parse(raw)].flat(); } catch { list = [Object.fromEntries(new URLSearchParams(raw))]; }
  // Amazon's reports come wrapped by its notice service (SNS), which first asks us to confirm the address.
  if (name === 'ses') list = (await Promise.all(list.map(e => unwrap(env, e)))).filter(Boolean);
  let changed = false;
  for (const e of list.slice(0, 500)) {
    const [ref, state] = READ[name](e || {});
    if (!ref || !state) continue;
    const r = await sql(env, "UPDATE sends SET state = ?, done = ? WHERE provider = ? AND ref = ? AND state = 'sent'", state, Date.now(), name, String(ref)).run();
    changed ||= r.meta.changes > 0;
  }
  return changed;
}
