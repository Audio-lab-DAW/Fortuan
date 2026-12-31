// Sends one mail through the first service that can. No single mail service can stop sign-in.
import { sql, DAY } from './util.js';
import { signAws } from './aws.js';

const post = (url, headers, body) => ({ url, init: { method: 'POST', headers: { 'content-type': 'application/json', ...headers }, body: JSON.stringify(body) } });

// Free limits checked 30 Dec 2026. We count ourselves and never go over them: some services
// queue what is over and deliver it hours later, when the link is dead.
// Resend and Brevo stand behind Cloudflare, like this server, and can fail together. So the two groups take turns.
// Resend also sends partly through Amazon, so it is not the first behind SES.
export const SERVICES = [
  // The main one (Ilja, 31 Dec 2026). Paid per mail, so SES_DAY caps a day: 1,000 is about 10 to 16 cents.
  { name: 'ses', day: 1000, month: 30000, cap: 'SES_DAY', group: 'other', ref: j => j.MessageId, keys: ['SES_KEY_ID', 'SES_SECRET'],
    make: (e, m) => signAws(e, { FromEmailAddress: e.MAIL_FROM, Destination: { ToAddresses: [m.to] }, Content: { Simple: { Subject: { Data: m.subject }, Body: { Text: { Data: m.text }, Html: { Data: m.html } } } } }) },
  { name: 'brevo', day: 300, month: 9000, group: 'cloudflare', ref: j => j.messageId, keys: ['BREVO_KEY'],
    make: (e, m) => post('https://api.brevo.com/v3/smtp/email', { 'api-key': e.BREVO_KEY }, { sender: { email: from(e).Email, name: from(e).Name }, to: [{ email: m.to }], subject: m.subject, textContent: m.text, htmlContent: m.html }) },
  { name: 'mailjet', day: 200, month: 6000, group: 'other', ref: (j, sid) => sid, keys: ['MAILJET_KEY', 'MAILJET_SECRET'],
    make: (e, m) => post('https://api.mailjet.com/v3.1/send', { authorization: 'Basic ' + btoa(e.MAILJET_KEY + ':' + e.MAILJET_SECRET) }, { Messages: [{ From: from(e), To: [{ Email: m.to }], Subject: m.subject, TextPart: m.text, HTMLPart: m.html, CustomID: m.sid }] }) },
  { name: 'resend', day: 100, month: 3000, group: 'cloudflare', ref: j => j.id, keys: ['RESEND_KEY'],
    make: (e, m) => post('https://api.resend.com/emails', { authorization: 'Bearer ' + e.RESEND_KEY }, { from: e.MAIL_FROM, to: [m.to], subject: m.subject, text: m.text, html: m.html }) },
  { name: 'smtp2go', day: 200, month: 1000, group: 'other', ref: j => j.data?.email_id, refused: j => j.data?.succeeded === 0, keys: ['SMTP2GO_KEY'],
    make: (e, m) => post('https://api.smtp2go.com/v3/email/send', { 'x-smtp2go-api-key': e.SMTP2GO_KEY }, { sender: e.MAIL_FROM, to: [m.to], subject: m.subject, text_body: m.text, html_body: m.html }) },
  // Its daily limit is not published; 200 is our own.
  { name: 'ahasend', day: 200, month: 1000, group: 'other', ref: j => j.data?.[0]?.id, refused: j => j.data?.[0]?.status === 'error', keys: ['AHASEND_KEY', 'AHASEND_ACCOUNT'],
    make: (e, m) => post(`https://api.ahasend.com/v2/accounts/${e.AHASEND_ACCOUNT}/messages`, { authorization: 'Bearer ' + e.AHASEND_KEY }, { from: { email: from(e).Email, name: from(e).Name }, recipients: [{ email: m.to }], subject: m.subject, text_content: m.text, html_content: m.html, tracking: { open: false, click: false } }) }
];
// "Fortuan <signin@fortuan421.com>"
const from = e => { const m = /^(.*?)\s*<(.+)>$/.exec(e.MAIL_FROM || ''); return m ? { Name: m[1], Email: m[2] } : { Name: 'Fortuan', Email: e.MAIL_FROM }; };

const today = () => new Date().toISOString().slice(0, 10);
const set = env => SERVICES.filter(s => s.keys.every(k => env[k]));
const dayMax = (env, s) => +env[s.cap] || s.day;

export async function state(env) {
  const day = today(), { results } = await sql(env, 'SELECT provider, SUM(sent) AS month, SUM(CASE WHEN day = ?1 THEN sent ELSE 0 END) AS sent, SUM(CASE WHEN day = ?1 THEN fails ELSE 0 END) AS fails, MAX(rest) AS rest FROM mail WHERE day >= ?2 GROUP BY provider', day, day.slice(0, 8) + '01').all();
  return set(env).map(s => {
    const r = results.find(x => x.provider === s.name) || { sent: 0, month: 0, fails: 0, rest: 0 };
    const day = dayMax(env, s);
    return { name: s.name, sent: r.sent, day, month: r.month, monthMax: s.month, fails: r.fails, resting: r.rest > Date.now(), left: Math.max(0, Math.min(day - r.sent, s.month - r.month)) };
  });
}
// How much of today's total is used, 0 to 1.
export const used = list => { const all = list.reduce((n, s) => n + s.day, 0); return all ? 1 - list.reduce((n, s) => n + s.left, 0) / all : 1; };

const count = (env, name, col, n = 1) => sql(env, `INSERT INTO mail (day, provider, ${col}) VALUES (?1, ?2, ?3) ON CONFLICT(day, provider) DO UPDATE SET ${col} = ${col} + ?3`, today(), name, n).run();
const rest = (env, name, until) => sql(env, 'INSERT INTO mail (day, provider, rest) VALUES (?1, ?2, ?3) ON CONFLICT(day, provider) DO UPDATE SET rest = ?3', today(), name, until).run();

// The other group first, the service used last at the very end.
function turn(list, last) {
  const group = SERVICES.find(s => s.name === last)?.group;
  const rank = s => (s.resting ? 4 : 0) + (s.name === last ? 2 : SERVICES.find(x => x.name === s.name).group === group ? 1 : 0);
  return list.filter(s => s.left > 0).sort((a, b) => rank(a) - rank(b));
}

export async function send(env, message, { fetcher = env.FETCH || fetch, wait = 5000, after, extra = false } = {}) {
  const sid = crypto.randomUUID();
  for (const s of turn(await state(env), after)) {
    const service = SERVICES.find(x => x.name === s.name);
    // Take a place first, so many sign-ins at once cannot go over the limit.
    const took = await sql(env, 'INSERT INTO mail (day, provider, sent) VALUES (?1, ?2, 1) ON CONFLICT(day, provider) DO UPDATE SET sent = sent + 1 WHERE sent < ?3', today(), s.name, s.day).run();
    if (!took.meta.changes) continue;
    // A second sender address, for when the first domain is refused.
    const senders = [env.MAIL_FROM, ...(env.MAIL_FROM2 && service.group === 'other' ? [env.MAIL_FROM2] : [])];
    let status = 0;
    for (const sender of senders) {
      try {
        const { url, init } = await service.make({ ...env, MAIL_FROM: sender }, { ...message, sid });
        const r = await fetcher(url, { ...init, signal: AbortSignal.timeout(wait) });
        status = r.status;
        const j = r.ok ? await r.json().catch(() => ({})) : {};
        if (r.ok && !service.refused?.(j)) {
          if (s.fails) await sql(env, 'UPDATE mail SET fails = 0, rest = 0 WHERE day = ?1 AND provider = ?2', today(), s.name).run();
          if (message.request) await sql(env, 'INSERT INTO sends (id, request, provider, ref, at, retried) VALUES (?,?,?,?,?,?)', sid, message.request, s.name, String(service.ref(j, sid) || sid), Date.now(), extra ? 1 : 0).run();
          return s.name;
        }
      } catch { status = 0; }
      if (status !== 400 && status !== 403) break;
    }
    await count(env, s.name, 'sent', -1);
    await count(env, s.name, 'fails');
    // Full: leave it until tomorrow. Broken three times: leave it for five minutes.
    if (status === 429) await rest(env, s.name, Date.parse(today()) + DAY);
    else if (s.fails >= 2) await rest(env, s.name, Date.now() + 5 * 60e3);
    console.warn('mail', s.name, 'failed', status);
  }
  return null;
}

// A service that takes mail but brings it late, or not at all, rests for half an hour.
export async function judge(env, name) {
  const now = Date.now(), { results } = await sql(env, "SELECT at, state, done FROM sends WHERE provider = ?1 AND at > ?2 AND at < ?3 AND state != 'bounced' ORDER BY at DESC LIMIT 20", name, now - 36e5, now - 60e3).all();
  if (results.length < 5) return false;
  const times = results.filter(r => r.state === 'delivered').map(r => r.done - r.at).sort((a, b) => a - b);
  if (times.length >= 0.9 * results.length && times[times.length >> 1] <= 60e3) return false;
  const was = (await state(env)).find(s => s.name === name)?.resting;
  await rest(env, name, now + 30 * 60e3);
  return !was;
}
