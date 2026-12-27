// Many answers in, the main points out. Used by the owner's page and by tools/learn.mjs.
import { known, settled } from '../public/choose.js';
const flat = s => (s || '').toLowerCase().replace(/[^\p{L}\p{N} ]+/gu, ' ').replace(/\s+/g, ' ').trim();
const words = a => [a.text, a.more].filter(Boolean).join(' ');
const tried = a => a.used === 'looked' || a.used === 'made' || a.used === 'often';

export function gist(answers, themes, statements, { now = Date.now(), days = 14, set = {} } = {}) {
  // The same words sent twice count once, so nobody gets louder by repeating.
  const seen = new Set(), list = [];
  for (const a of answers) {
    const f = flat(words(a));
    if (f.length > 12) { if (seen.has(f)) continue; seen.add(f); }
    list.push(a);
  }
  const rx = themes.map(t => ({ t, r: new RegExp(t.words, 'iu') }));
  const from = now - days * 864e5, before = from - days * 864e5;
  const by = new Map(themes.map(t => [t.id, []])), loose = [];
  for (const a of list) {
    const w = words(a); if (!w) continue;
    // set = what the reader decided by hand for one answer; it beats the words.
    const ids = set[a.id] || rx.filter(x => x.r.test(w)).map(x => x.t.id);
    for (const id of ids) by.get(id)?.push(a);
    if (!ids.length) loose.push(a);
  }
  const wrote = list.filter(a => words(a)).length;
  const points = themes.map(t => {
    const l = by.get(t.id), src = {};
    for (const a of l) src[a.src] = (src[a.src] || 0) + 1;
    return { id: t.id, name: t.name, claim: t.claim, people: l.length, share: wrote ? l.length / wrote : 0, tried: l.filter(tried).length,
      recent: l.filter(a => a.at >= from).length, prior: l.filter(a => a.at >= before && a.at < from).length, src,
      quotes: [...l].sort((a, b) => tried(b) - tried(a) || Math.abs(words(a).length - 110) - Math.abs(words(b).length - 110)).reduce((o, a) => { const f = flat(words(a)).slice(0, 30); if (o.length < 3 && !o.some(b => flat(words(b)).startsWith(f))) o.push(a); return o; }, []).map(a => ({ text: words(a), src: a.src, used: a.used })) };
  }).filter(p => p.people).sort((a, b) => b.people - a.people || b.tried - a.tried);
  const tally = {};
  for (const a of list) for (const [id, v] of Object.entries(a.votes || {})) { tally[id] ||= { y: 0, n: 0, m: 0 }; tally[id][v]++; }
  const src = {}; for (const a of list) src[a.src] = (src[a.src] || 0) + 1;
  const asked = statements.map(s => ({ ...s, ...known(tally[s.id]), settled: settled(tally[s.id]) }));
  // What the page could ask next: a point enough people made by themselves, not asked yet.
  const have = new Set(statements.map(s => s.from));
  const next = points.filter(p => p.claim && p.people >= 8 && !have.has(p.id)).slice(0, 3);
  return { total: list.length, repeats: answers.length - list.length, wrote, recent: list.filter(a => a.at >= from).length, points, loose, tally, asked, src, next };
}
