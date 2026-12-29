// The owner's side of the wish list. FEEDBACK_URL and FEEDBACK_KEY come from the environment.
//   node tools/wish.mjs list    the list as it stands, most wanted first
//   node tools/wish.mjs put     publish desk/wishes.json (new or changed wishes only after Ilja said yes)
import { readFileSync } from 'node:fs';
const base = (process.env.FEEDBACK_URL || '').replace(/\/$/, ''), cmd = process.argv[2];
if (!base || !['list', 'put'].includes(cmd)) { console.error('Set FEEDBACK_URL and FEEDBACK_KEY, then: list or put'); process.exit(1); }
const get = async (o = {}) => { const r = await fetch(base + '/api/wishes', o); if (!r.ok) throw new Error(`${r.status} ${await r.text()}`); return r.json(); };
if (cmd === 'put') await get({ method: 'PUT', headers: { authorization: 'Bearer ' + process.env.FEEDBACK_KEY, 'content-type': 'application/json' }, body: readFileSync(new URL('../desk/wishes.json', import.meta.url), 'utf8') });
const { wishes, voters } = await get();
console.log(`${voters} people voted`);
for (const w of wishes) console.log(`${String(w.points).padStart(5)}  ${w.title} (${w.people} votes, ${w.state})`);
