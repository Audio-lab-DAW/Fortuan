import { DAY, esc, json, page, random, sha, sql, str } from './util.js';

export const NEWS_NOTICE = 'fortuan-news-v1';
const NEWS_LABEL = 'Email me Fortuan news';
export const UTC_DAY = () => new Date().toISOString().slice(0, 10);
const systems = ['macOS', 'Windows', 'Linux', 'Fortuan OS'];
export const versionParts = value => /^\d{1,5}(?:\.\d{1,5}){1,3}$/.test(value || '') ? value.split('.').map(Number) : null;

export function details(body) {
  const country = str(body.country, 12).toUpperCase();
  const version = str(body.version, 32);
  return [
    /^[A-Z]{2}$/.test(country) && country !== 'ZZ' ? country : null,
    versionParts(version) ? version : null,
    systems.includes(body.system) ? body.system : null
  ];
}

export function noteDetails(env, session, now, [country, version, system], signIn = false) {
  return sql(env, `UPDATE accounts SET
    last_seen = CASE WHEN ?6 OR COALESCE(last_seen, 0) <= ?2 - ?7 THEN ?2 ELSE last_seen END,
    country = CASE WHEN ?6 OR COALESCE(details_at, 0) <= ?2 - ?7 THEN COALESCE(?3, country) ELSE country END,
    version = CASE WHEN ?6 OR COALESCE(details_at, 0) <= ?2 - ?7 THEN COALESCE(?4, version) ELSE version END,
    system = CASE WHEN ?6 OR COALESCE(details_at, 0) <= ?2 - ?7 THEN COALESCE(?5, system) ELSE system END,
    details_at = CASE WHEN COALESCE(?3, ?4, ?5) IS NOT NULL AND (?6 OR COALESCE(details_at, 0) <= ?2 - ?7)
      THEN ?2 ELSE details_at END
    WHERE id = ?1 AND (?6 OR COALESCE(last_seen, 0) <= ?2 - ?7
      OR (COALESCE(?3, ?4, ?5) IS NOT NULL AND COALESCE(details_at, 0) <= ?2 - ?7))
    AND EXISTS (SELECT 1 FROM sessions WHERE key = ?8 AND account = ?1)`,
    session.account, now, country, version, system, +signIn, DAY, session.key);
}

export async function saveNews(env, id, on) {
  const update = on
    ? sql(env, 'UPDATE accounts SET news_at = COALESCE(news_at, ?2), news_notice = ?3 WHERE id = ?1 AND email IS NOT NULL', id, Date.now(), NEWS_NOTICE)
    : sql(env, 'UPDATE accounts SET news_at = NULL, news_notice = NULL WHERE id = ?', id);
  const batch = [update];
  if (!on) batch.push(sql(env, "DELETE FROM tickets WHERE kind = 'news-out' AND subject = ?", id));
  return !!(await env.DB.batch(batch))[0].meta.changes;
}

export async function unsubscribeLink(env, account) {
  const token = random();
  const added = await sql(env, `INSERT INTO tickets (key, request, kind, subject, until)
    SELECT ?1, id, 'news-out', id, ?2 FROM accounts
    WHERE id = ?3 AND email = ?4 AND news_at = ?5 AND news_notice = ?6`,
    await sha(token), Date.now() + 365 * DAY, account.id, account.email, account.news_at, NEWS_NOTICE).run();
  return added.meta.changes ? '/news/out/' + token : '';
}

export async function newsOut(env, token, post, headers) {
  const key = await sha(token);
  const ticket = await sql(env, "SELECT subject FROM tickets WHERE key = ? AND kind = 'news-out' AND until > ?", key, Date.now()).first();
  if (!ticket) return page('Link expired', '<p>Change your choice in your Fortuan account.</p>', { status: 410, headers });
  if (!post) return page('Stop Fortuan News?', '<form method="post"><button>Unsubscribe</button></form>', { headers });
  // Recheck the token when writing. An old link cannot undo a later opt-in.
  await env.DB.batch([
    sql(env, `UPDATE accounts SET news_at = NULL, news_notice = NULL WHERE id = ?1
      AND EXISTS (SELECT 1 FROM tickets WHERE key = ?2 AND kind = 'news-out' AND until > ?3)`, ticket.subject, key, Date.now()),
    sql(env, `DELETE FROM tickets WHERE kind = 'news-out' AND subject = ?1
      AND EXISTS (SELECT 1 FROM tickets WHERE key = ?2 AND kind = 'news-out' AND until > ?3)`, ticket.subject, key, Date.now())
  ]);
  return page('Unsubscribed', '<p>Fortuan news mail is off.</p>', { headers });
}

export const newsToggle = (checked, token = '') => `<form method="post" action="/news/choice">
  <input type="hidden" name="t" value="${esc(token)}"><label><input type="checkbox" name="news" value="yes"${checked ? ' checked' : ''}> ${NEWS_LABEL}</label>
  <p class="q">Optional. Unsubscribe from any news email.</p><button>Save choice</button></form>`;

async function dailyFlag(req) {
  const reader = req.body?.getReader();
  if (!reader) return false;
  let received = false;
  for (;;) {
    const { done, value } = await reader.read();
    if (done) return received;
    if (!value.length) continue;
    if (received || value.length !== 1 || value[0] !== 49) {
      await reader.cancel();
      return false;
    }
    received = true;
  }
}

export async function countRun(env, req) {
  // Off until the host is set up without request logs. No credentials, day supplied by server.
  if (env.DAILY_COUNT !== '1') return json({ error: 'Daily count is off' }, 404);
  if (req.headers.has('authorization') || req.headers.has('cookie') || new URL(req.url).search
      || req.headers.get('content-type') !== 'text/plain' || req.headers.get('content-length') > 1 || !await dailyFlag(req))
    return json({ error: 'Send only the daily count flag' }, 400);
  await sql(env, 'INSERT INTO daily_runs (day, total) VALUES (?, 1) ON CONFLICT(day) DO UPDATE SET total = total + 1', UTC_DAY()).run();
  return new Response(null, { status: 204, headers: { 'cache-control': 'no-store' } });
}
