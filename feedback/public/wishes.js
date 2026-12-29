const $ = id => document.getElementById(id);
const el = (tag, props = {}, ...kids) => { const e = Object.assign(document.createElement(tag), props); e.append(...kids); return e; };
// Flat line pictures, 24 by 24.
const ICONS = {
  learn: 'M3 5h18v12H3zM10 8.5v5l4.5-2.5zM8 21h8', bolt: 'M13 2 4 14h7l-1 8 9-12h-7z', wave: 'M2 12h3l2-6 3 13 3-16 3 13 2-4h4',
  eye: 'M2 12s4-7 10-7 10 7 10 7-4 7-10 7S2 12 2 12zM12 9a3 3 0 1 0 .01 0', note: 'M9 18V5l11-2v13M6 15.5a3 2.5 0 1 0 .01 0M17 13.500a3 2.5 0 1 0 .01 0',
  globe: 'M12 3a9 9 0 1 0 .01 0M3 12h18M12 3c3 3 3 15 0 18M12 3c-3 3-3 15 0 18', phone: 'M7 2h10v20H7zM11 18.500h2',
  box: 'M3 4h18v16H3zM7 9l3 3-3 3M12.500 15H17', cloud: 'M7 19h10a4 4 0 0 0 .5-8 6 6 0 0 0-11.500 1.500A3.3 3.3 0 0 0 7 19z',
  grid: 'M4 4h7v7H4zM13 4h7v7h-7zM4 13h7v7H4zM13 13h7v7h-7z', star: 'm12 3 2.700 5.700 6.300.800-4.600 4.300 1.200 6.200-5.600-3.100L6.400 20l1.200-6.200L3 9.500l6.300-.8z'
};
const framed = parent !== window;            // shown inside our own preview: nothing is sent anywhere
const PICKS = 'fortuan-wish-picks', VOTER = 'fortuan-wish-voter';
const load = k => { try { return JSON.parse(localStorage.getItem(k)); } catch { return null; } };
const keep = (k, v) => { if (!framed) try { localStorage.setItem(k, JSON.stringify(v)); } catch {} };
const voter = load(VOTER) || crypto.randomUUID(); keep(VOTER, voter);
let wishes = [], voters = 0, picks = load(PICKS) || [], sending = Promise.resolve();

const medal = i => el('span', { className: 'medal m' + (i + 1), textContent: i + 1 });
function icon(name) {
  const ns = 'http://www.w3.org/2000/svg', s = document.createElementNS(ns, 'svg'), p = document.createElementNS(ns, 'path');
  s.setAttribute('viewBox', '0 0 24 24'); s.setAttribute('aria-hidden', 'true'); p.setAttribute('d', ICONS[name] || ICONS.star); s.append(p);
  return s;
}
function card(w, top) {
  const at = picks.indexOf(w.id), done = w.state === 'done';
  const name = el('b', { textContent: w.title });
  if (w.state !== 'open') name.append(el('span', { className: 'tag' + (done ? ' done' : ''), textContent: done ? '✓ Done' : 'Being built' }));
  const bar = el('s'); bar.style.width = 100 * w.points / top + '%';
  const b = el('button', { type: 'button', className: 'wish' + (at < 0 ? '' : ' on'), disabled: done }, icon(w.icon),
    el('span', {}, name, el('small', { textContent: w.about })),
    done ? el('span') : at < 0 ? el('span', { className: 'ring' }) : medal(at),
    el('span', { className: 'score' }, el('i', {}, bar), el('span', { textContent: `${w.points} points · ${w.people} ${w.people === 1 ? 'vote' : 'votes'}` })));
  b.dataset.id = w.id;
  if (!done) { b.setAttribute('aria-pressed', at >= 0); b.addEventListener('click', () => tap(w.id)); }
  return el('li', {}, b);
}
function draw() {
  const top = Math.max(1, ...wishes.map(w => w.points)), done = wishes.filter(w => w.state === 'done');
  const focus = document.activeElement?.dataset?.id;
  $('list').replaceChildren(...wishes.filter(w => w.state !== 'done').map(w => card(w, top)));
  $('doneList').replaceChildren(...done.map(w => card(w, top))); $('doneBox').hidden = !done.length;
  $('slots').replaceChildren(...[0, 1, 2].map(i => {
    const w = wishes.find(x => x.id === picks[i]);
    const b = el('button', { type: 'button', disabled: !w }, medal(i), el('span', { textContent: w ? w.title : 'Empty' }));
    if (w) { b.title = 'Remove'; b.addEventListener('click', () => tap(w.id)); }
    return el('li', {}, b);
  }));
  $('voters').textContent = voters ? `${voters} ${voters === 1 ? 'person has' : 'people have'} voted` : 'Be the first to vote';
  if (focus) document.querySelector(`[data-id="${focus}"]`)?.focus({ preventScroll: true });
}
async function get() {
  const r = await fetch('api/wishes'); if (!r.ok) throw new Error();
  return r.json();
}
// Counts are refreshed, the order is not: a list that jumps under the finger gets the wrong tap.
function take(v) {
  const order = wishes.map(w => w.id), at = id => { const i = order.indexOf(id); return i < 0 ? order.length : i; };
  wishes = v.wishes.sort((a, b) => at(a.id) - at(b.id)); voters = v.voters;
  picks = picks.filter(id => wishes.some(w => w.id === id && w.state !== 'done'));
}
function tap(id) {
  if (picks.includes(id)) picks = picks.filter(x => x !== id);
  else if (picks.length < 3) picks = [...picks, id];
  else { $('note').textContent = 'Three picked. Remove one first.'; return; }
  keep(PICKS, picks); draw();
  if (framed) return;
  const mine = [...picks];
  // One after the other, so an older top three never arrives last.
  sending = sending.then(async () => {
    try {
      const r = await fetch('api/ballot', { method: 'PUT', headers: { 'content-type': 'application/json' }, body: JSON.stringify({ voter, picks: mine }) });
      const v = await r.json().catch(() => ({}));
      if (!r.ok) throw new Error(v.error);
      $('note').textContent = mine.length ? 'Saved' : 'Vote removed';
      take(await get()); draw();
    } catch (e) { $('note').textContent = e.message && !(e instanceof TypeError) ? e.message : 'Not saved. Tap again in a moment.'; }
  });
}
if (framed) addEventListener('message', e => { if (e.source === parent && e.data?.fortuanWishes) { take(e.data.fortuanWishes); draw(); } });
else try { take(await get()); draw(); } catch { $('note').textContent = 'The list did not load. Try again in a moment.'; }
if (framed) parent.postMessage({ fortuan: 'ready' }, '*');
