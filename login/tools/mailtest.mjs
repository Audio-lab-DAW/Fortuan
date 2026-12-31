// Real mails through the real services, no server needed. Keys stand in login/.dev.vars (NAME=value per line,
// never committed): MAIL_FROM and those of each service. Needs Node 22.
//   node tools/mailtest.mjs you@example.com            one mail through each service
//   node tools/mailtest.mjs you@example.com --takeover the real chain, with the services before each one broken
import { readFileSync } from 'node:fs';
import { SERVICES, send } from '../src/mail.js';
import { open } from '../src/sqlite.js';

const [to, mode] = process.argv.slice(2);
if (!to?.includes('@')) throw new Error('Give an address: node tools/mailtest.mjs you@example.com');
const env = { ...process.env };
for (const line of readFileSync(new URL('../.dev.vars', import.meta.url), 'utf8').split('\n')) {
  const m = /^\s*([A-Z0-9_]+)\s*=\s*"?(.*?)"?\s*$/.exec(line);
  if (m) env[m[1]] = m[2];
}
const have = SERVICES.filter(s => s.keys.every(k => env[k]));
console.log('No keys, not tested:', SERVICES.filter(s => !have.includes(s)).map(s => s.name).join(', ') || 'none');

const message = subject => ({ to, subject, text: `${subject}. A test from Fortuan.`, html: `<p>${subject}. A test from Fortuan.</p>` });
let failed = 0;
for (const [i, s] of have.entries()) {
  let said = '';
  // Shows what the service answered, so a refusal says why.
  const fetcher = async (url, init) => { const r = await fetch(url, init); if (!r.ok) said = `${r.status} ${(await r.clone().text()).slice(0, 300)}`; return r; };
  let by;
  if (mode === '--takeover') {
    if (!i) continue;
    const broken = Object.fromEntries(have.slice(0, i).flatMap(x => x.keys.map(k => [k, 'broken-on-purpose'])));
    by = await send({ ...env, ...broken, DB: open(':memory:') }, message(`Takeover by ${s.name}`), { fetcher, wait: 15000 });
  } else {
    const only = Object.fromEntries(SERVICES.filter(x => x !== s).flatMap(x => x.keys.map(k => [k, ''])));
    by = await send({ ...env, ...only, DB: open(':memory:') }, message(`Fortuan mail test: ${s.name}`), { fetcher, wait: 15000 });
  }
  if (by !== s.name) failed++;
  console.log(by === s.name ? 'taken  ' : 'FAILED ', s.name, by === s.name ? '' : said || (by ? `${by} took it` : 'no answer'));
}
console.log('"Taken" is not "arrived": look for each mail in Gmail, Outlook and iCloud, spam folder too.');
process.exitCode = failed || !have.length ? 1 : 0;
