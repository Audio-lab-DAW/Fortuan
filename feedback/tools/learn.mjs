// The owner's side. FEEDBACK_URL and FEEDBACK_KEY come from the environment. Files land in data/ (never in the repository).
//   node tools/learn.mjs pull          get all answers, group them, write data/gist.json
//   node tools/learn.mjs ask <theme>   put the theme's claim on the page as a new question (only after Ilja said yes)
//   node tools/learn.mjs drop <id>     stop asking a question
import { readFileSync, writeFileSync, mkdirSync, existsSync } from 'node:fs';
import { gist } from '../desk/gist.js';
const at = f => new URL(f, import.meta.url), J = f => JSON.parse(readFileSync(at(f)));
const base = (process.env.FEEDBACK_URL || '').replace(/\/$/, ''), head = { authorization: 'Bearer ' + process.env.FEEDBACK_KEY, 'content-type': 'application/json' };
if (!base || !process.env.FEEDBACK_KEY) { console.error('Set FEEDBACK_URL and FEEDBACK_KEY first.'); process.exit(1); }
const get = async (p, o = {}) => { const r = await fetch(base + p, { headers: head, ...o }); if (!r.ok) throw new Error(`${p}: ${r.status} ${await r.text()}`); return r.json(); };
const themes = J('../desk/themes.json'), [cmd, id] = process.argv.slice(2);
if (cmd === 'pull') {
  // All of them each time, so an answer that somebody took back is gone here too.
  const all = [];
  for (let since = 0, after = ''; ;) {
    const { answers } = await get(`/api/answers?since=${since}&after=${after}`);
    if (!answers.length) break;
    all.push(...answers); since = answers.at(-1).at; after = answers.at(-1).id;
  }
  mkdirSync(at('../data/'), { recursive: true });
  const set = existsSync(at('../data/set.json')) ? J('../data/set.json') : {};
  // What was searched for in the app's ? menu and had no tutorial: counted by its words, apart from what people wrote.
  const searches = {};
  for (const a of all) if (a.src === 'search') searches[a.text] = (searches[a.text] || 0) + 1;
  const asked = Object.entries(searches).sort((x, y) => y[1] - x[1]);
  writeFileSync(at('../data/searches.json'), JSON.stringify(asked, null, 1));
  for (const [text, n] of asked.slice(0, 30)) console.log(`${String(n).padStart(5)}  ${text}`);
  const g = gist(all.filter(a => a.src !== 'search'), themes, (await get('/api/page')).statements, { set });
  writeFileSync(at('../data/gist.json'), JSON.stringify(g, null, 1));
  console.log(`${g.total} people, ${g.recent} in the last 14 days, ${g.repeats} repeats left out`);
  for (const p of g.points) console.log(`${String(p.people).padStart(5)}  ${p.name} (${p.tried} tried Fortuan, ${p.recent} new, ${p.prior} before)`);
  console.log(`${g.loose.length} not grouped: read them in data/gist.json under "loose"`);
  for (const s of g.asked) console.log(`${s.id}: ${s.y} agree, ${s.n} disagree${s.settled ? ', settled' : ''}  ${s.text}`);
} else if (cmd === 'ask' || cmd === 'drop') {
  const { tally, ...page } = await get('/api/page');
  if (cmd === 'ask') {
    const t = themes.find(x => x.id === id); if (!t?.claim) throw new Error('No claim for ' + id);
    if (page.statements.some(s => s.from === id)) throw new Error('Already asked');
    page.statements.push({ id: 'q-' + id, from: id, text: t.claim });
  } else { const s = page.statements.find(x => x.id === id); if (!s) throw new Error('No question ' + id); s.off = true; }
  page.version = (page.version || 1) + 1;
  await get('/api/page', { method: 'PUT', body: JSON.stringify(page) }); console.log('Done, version', page.version);
} else { console.error('pull, ask <theme> or drop <id>'); process.exit(1); }
