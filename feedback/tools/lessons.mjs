// Adds up what people shared from playing: FEEDBACK_URL and FEEDBACK_KEY set, `node tools/lessons.mjs`.
// Every time all of it is read again (it is small), so nothing is counted twice. Writes data/lessons.json.
import { mkdirSync, writeFileSync } from 'node:fs'; import { fileURLToPath } from 'node:url';

export function add(list) {
  const out = { parcels: list.length, notes: 0 };
  for (const { data } of list)
    for (const [k, v] of Object.entries(data))
      if (Array.isArray(v)) out[k] = v.map((x, i) => x + (out[k]?.[i] || 0)); else out[k] += v;
  // what a player does on average, on each sixteenth of a bar
  if (out.step) {
    out.lateMs = out.step.map((n, i) => n ? Math.round(out.late[i] / n) : 0);
    out.velocity = out.step.map((n, i) => n ? Math.round(out.loud[i] / n) : 0);
  }
  return out;
}

async function pull() {
  const url = process.env.FEEDBACK_URL, key = process.env.FEEDBACK_KEY;
  if (!url || !key) throw new Error('Set FEEDBACK_URL and FEEDBACK_KEY');
  const all = []; let since = 0, after = '';
  for (;;) {
    const r = await fetch(`${url}/api/lessons?since=${since}&after=${after}`, { headers: { authorization: 'Bearer ' + key } });
    if (!r.ok) throw new Error('The server said ' + r.status);
    const { lessons } = await r.json();
    all.push(...lessons);
    if (lessons.length < 500) break;
    since = lessons.at(-1).at; after = lessons.at(-1).id;
  }
  const sum = add(all), dir = fileURLToPath(new URL('../data/', import.meta.url));
  mkdirSync(dir, { recursive: true });
  writeFileSync(dir + 'lessons.json', JSON.stringify(sum, null, 1) + '\n');
  console.log(`${sum.parcels} shared, ${sum.notes} notes, in data/lessons.json`);
}
if (process.argv[1] === fileURLToPath(import.meta.url)) await pull();
