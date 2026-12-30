// Sends one mail through the first service that can. No single mail service can stop sign-in.
import { sql, DAY } from './util.js';

const post = (url, headers, body) => ({ url, init: { method: 'POST', headers: { 'content-type': 'application/json', ...headers }, body: JSON.stringify(body) } });

// Free limits checked 30 Dec 2026. We count ourselves and never go over them: some services
// queue what is over and deliver it hours later, when the link is dead.
export const SERVICES = [
  { name: 'resend', day: 100, month: 3000, keys: ['RESEND_KEY'],
    make: (e, m) => post('https://api.resend.com/emails', { authorization: 'Bearer ' + e.RESEND_KEY }, { from: e.MAIL_FROM, to: [m.to], subject: m.subject, text: m.text, html: m.html }) },
  { name: 'mailjet', day: 200, month: 6000, keys: ['MAILJET_KEY', 'MAILJET_SECRET'],
    make: (e, m) => post('https://api.mailjet.com/v3.1/send', { authorization: 'Basic ' + btoa(e.MAILJET_KEY + ':' + e.MAILJET_SECRET) }, { Messages: [{ From: from(e), To: [{ Email: m.to }], Subject: m.subject, TextPart: m.text, HTMLPart: m.html }] }) },
  { name: 'smtp2go', day: 200, month: 1000, keys: ['SMTP2GO_KEY'],
    make: (e, m) => post('https://api.smtp2go.com/v3/email/send', { 'x-smtp2go-api-key': e.SMTP2GO_KEY }, { sender: e.MAIL_FROM, to: [m.to], subject: m.subject, text_body: m.text, html_body: m.html }) },
  { name: 'brevo', day: 300, month: 9000, keys: ['BREVO_KEY'],
    make: (e, m) => post('https://api.brevo.com/v3/smtp/email', { 'api-key': e.BREVO_KEY }, { sender: { email: from(e).Email, name: from(e).Name }, to: [{ email: m.to }], subject: m.subject, textContent: m.text, htmlContent: m.html }) }
];
// "Fortuan <signin@fortuan421.com>"
const from = e => { const m = /^(.*?)\s*<(.+)>$/.exec(e.MAIL_FROM || ''); return m ? { Name: m[1], Email: m[2] } : { Name: 'Fortuan', Email: e.MAIL_FROM }; };

const today = () => new Date().toISOString().slice(0, 10);
const set = env => SERVICES.filter(s => s.keys.every(k => env[k]));

export async function state(env) {
  const day = today(), { results } = await sql(env, 'SELECT provider, SUM(sent) AS month, SUM(CASE WHEN day = ?1 THEN sent ELSE 0 END) AS sent, SUM(CASE WHEN day = ?1 THEN fails ELSE 0 END) AS fails, MAX(rest) AS rest FROM mail WHERE day >= ?2 GROUP BY provider', day, day.slice(0, 8) + '01').all();
  return set(env).map(s => {
    const r = results.find(x => x.provider === s.name) || { sent: 0, month: 0, fails: 0, rest: 0 };
    return { name: s.name, sent: r.sent, day: s.day, month: r.month, monthMax: s.month, fails: r.fails, resting: r.rest > Date.now(), left: Math.max(0, Math.min(s.day - r.sent, s.month - r.month)) };
  });
}
// How much of today's total is used, 0 to 1.
export const used = list => { const all = list.reduce((n, s) => n + s.day, 0); return all ? 1 - list.reduce((n, s) => n + s.left, 0) / all : 1; };

const count = (env, name, col, n = 1) => sql(env, `INSERT INTO mail (day, provider, ${col}) VALUES (?1, ?2, ?3) ON CONFLICT(day, provider) DO UPDATE SET ${col} = ${col} + ?3`, today(), name, n).run();
const rest = (env, name, until) => sql(env, 'INSERT INTO mail (day, provider, rest) VALUES (?1, ?2, ?3) ON CONFLICT(day, provider) DO UPDATE SET rest = ?3', today(), name, until).run();

export async function send(env, message, { fetcher = env.FETCH || fetch, wait = 5000 } = {}) {
  const all = await state(env);
  // Healthy ones in order; the resting ones only if nothing else is left.
  const order = [...all.filter(s => !s.resting), ...all.filter(s => s.resting)].filter(s => s.left > 0);
  for (const s of order) {
    const service = SERVICES.find(x => x.name === s.name);
    // Take a place first, so many sign-ins at once cannot go over the limit.
    const took = await sql(env, 'INSERT INTO mail (day, provider, sent) VALUES (?1, ?2, 1) ON CONFLICT(day, provider) DO UPDATE SET sent = sent + 1 WHERE sent < ?3', today(), s.name, service.day).run();
    if (!took.meta.changes) continue;
    let status = 0;
    try {
      const { url, init } = service.make(env, message);
      const r = await fetcher(url, { ...init, signal: AbortSignal.timeout(wait) });
      status = r.status;
      if (r.ok) { if (s.fails) await sql(env, 'UPDATE mail SET fails = 0, rest = 0 WHERE day = ?1 AND provider = ?2', today(), s.name).run(); return s.name; }
    } catch {}
    await count(env, s.name, 'sent', -1);
    await count(env, s.name, 'fails');
    // Full: leave it until tomorrow. Broken three times: leave it for five minutes.
    if (status === 429) await rest(env, s.name, Date.parse(today()) + DAY);
    else if (s.fails >= 2) await rest(env, s.name, Date.now() + 5 * 60e3);
    console.warn('mail', s.name, 'failed', status);
  }
  return null;
}
