// The owner's side of crash reports and pictures. FEEDBACK_URL and FEEDBACK_KEY come from the environment. Files land in data/.
//   node tools/crashes.mjs pull       get all crash reports, name and group them, write data/crashes.json
//   node tools/crashes.mjs pictures   get the pictures of answers into data/pictures/
// Symbol files are read from SYMBOLS (or data/symbols) and downloaded there if missing.
import { writeFileSync, mkdirSync, existsSync } from 'node:fs';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { symbolise, group } from '../desk/crashes.js';
import { names } from './names.mjs';
const data = fileURLToPath(new URL('../data/', import.meta.url));
const base = (process.env.FEEDBACK_URL || '').replace(/\/$/, ''), head = { authorization: 'Bearer ' + process.env.FEEDBACK_KEY };
if (!base || !process.env.FEEDBACK_KEY) { console.error('Set FEEDBACK_URL and FEEDBACK_KEY first.'); process.exit(1); }
const get = async p => { const r = await fetch(base + p, { headers: head }); if (!r.ok) throw new Error(`${p}: ${r.status} ${await r.text()}`); return r; };
// All of them each time, so one that somebody took back is gone here too.
const all = async what => {
  const list = [];
  for (let since = 0, after = ''; ;) {
    const page = (await (await get(`/api/${what}?since=${since}&after=${after}`)).json())[what];
    if (!page.length) return list;
    list.push(...page); since = list.at(-1).at; after = list.at(-1).id;
  }
};

const table = names(process.env.SYMBOLS || join(data, 'symbols'));
// One line, without anything a terminal would act on.
const line = s => String(s).replace(/[\u0000-\u001f\u007f-\u009f\s]+/g, ' ');

const cmd = process.argv[2];
if (cmd === 'pull') {
  const list = await all('crashes');
  for (const c of list) c.frames = symbolise(c.stack, c.stack.length ? await table(c) : undefined);
  const groups = group(list);
  mkdirSync(data, { recursive: true });
  writeFileSync(join(data, 'crashes.json'), JSON.stringify({ total: list.length, groups }, null, 1));
  console.log(`${list.length} reports, ${groups.length} groups`);
  for (const g of groups) {
    console.log(`\n${String(g.count).padStart(5)}  ${g.kind}: ${line(g.name)}`);
    console.log(`       versions: ${line(g.versions.join(', '))}; systems: ${line(g.systems.join(', '))}`);
    if (g.note) console.log(`       note: ${line(g.note)}`);
    for (const t of g.trail) console.log(`         ${line(t)}`);
  }
} else if (cmd === 'pictures') {
  const dir = join(data, 'pictures'); mkdirSync(dir, { recursive: true });
  let got = 0;
  for (const a of await all('answers')) {
    if (!(a.pic > 0) || !/^[0-9a-f]{8}(-[0-9a-f]{4}){3}-[0-9a-f]{12}$/.test(a.id)) continue;
    const path = join(dir, a.id + '.jpg'); if (existsSync(path)) continue;
    try { writeFileSync(path, Buffer.from(await (await get(`/api/answers/${a.id}/picture`)).arrayBuffer())); got++; }
    catch (e) { console.error(e.message); }
  }
  console.log(`${got} new pictures in data/pictures/`);
} else { console.error('pull or pictures'); process.exit(1); }
