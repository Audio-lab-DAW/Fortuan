import { choose, known } from './choose.js';
const $ = id => document.getElementById(id);
const el = (tag, props = {}, ...kids) => { const e = Object.assign(document.createElement(tag), props); e.append(...kids); return e; };
const USED = [['no', 'Not tried it'], ['looked', 'Looked around'], ['made', 'Made something'], ['often', 'I use it often']];
const VOTE = [['y', 'Agree'], ['n', 'Disagree'], ['m', "Don't mind"]];
const DRAFT = 'fortuan-feedback-draft';
const framed = parent !== window;            // shown inside our own preview: nothing is sent anywhere
let page = { areas: [], statements: [], tally: {} }, shown = [], lastId = '', src = '';

const chip = (name, value, text) => el('label', { className: 'chip' }, el('input', { type: 'radio', name, value }), el('span', { textContent: text }));
const picked = name => document.querySelector(`input[name="${name}"]:checked`)?.value || '';
const pick = (name, value) => { const e = [...document.getElementsByName(name)].find(x => x.value === value); if (e) e.checked = true; };

const read = () => ({
  text: $('text').value, more: $('more').value, area: picked('area'), used: picked('used'), daw: $('daw').value,
  contact: $('contact').value, website: $('website').value, src,
  votes: Object.fromEntries(shown.map(s => [s.id, picked('v-' + s.id)]).filter(x => x[1]))
});
function ask() {
  const a = page.areas.find(x => x.id === picked('area'));
  $('moreBox').hidden = !a?.ask; if (a) $('ask').textContent = a.ask || '';
}
function save() { if (!framed) try { localStorage.setItem(DRAFT, JSON.stringify({ ...read(), contact: '', shown: shown.map(s => s.id) })); } catch {} }
function restore() {
  if (framed) return;
  try {
    const d = JSON.parse(localStorage.getItem(DRAFT)); if (!d) return;
    for (const k of ['text', 'more', 'daw']) $(k).value ||= d[k] || '';
    pick('area', d.area); pick('used', d.used);
    for (const [id, v] of Object.entries(d.votes || {})) pick('v-' + id, v);
  } catch {}
}
function draw() {
  const was = read();
  $('areas').replaceChildren(...page.areas.map(a => chip('area', a.id, a.name)));
  $('used').replaceChildren(...USED.map(u => chip('used', ...u)));
  shown = choose(page.statements, page.tally);
  // Somebody who comes back to a half-written answer gets the same questions again.
  if (!framed) try { const d = JSON.parse(localStorage.getItem(DRAFT))?.shown?.map(id => page.statements.find(s => s.id === id && !s.off)).filter(Boolean); if (d?.length) shown = d; } catch {}
  $('said').replaceChildren(...shown.map(s => {
    const c = el('div', { className: 'chips' }, ...VOTE.map(v => chip('v-' + s.id, ...v)));
    c.setAttribute('role', 'radiogroup'); c.setAttribute('aria-label', s.text);
    return el('li', {}, el('p', { textContent: s.text }), c);
  }));
  $('saidBox').hidden = !shown.length;
  pick('area', was.area); pick('used', was.used); restore(); ask();
}
// How others voted: only after sending, so it does not sway anyone, and only once enough people did.
function others() {
  const rows = shown.map(s => ({ s, k: known(page.tally[s.id]) })).filter(x => x.k.count >= 20);
  $('others').replaceChildren(...rows.map(({ s, k }) => {
    const pc = Math.round(100 * k.y / k.count), b = el('b'); b.style.width = pc + '%';
    return el('div', {}, el('span', { textContent: s.text }), el('div', { className: 'bar' }, b), el('span', { textContent: `${pc} % of ${k.count} people agree` }));
  }));
}
const show = done => { $('form').hidden = done; $('done').hidden = !done; scrollTo(0, 0); };

async function call(path, method, body) {
  if (framed) { parent.postMessage({ fortuan: method, body }, '*'); return { id: 'preview' }; }
  const r = await fetch(path, { method, headers: { 'content-type': 'application/json' }, body: body && JSON.stringify(body) });
  const v = await r.json().catch(() => ({}));
  if (!r.ok) throw new Error(v.error || 'It did not arrive. Your words are still here: send again in a moment.');
  return v;
}
$('form').addEventListener('input', () => { ask(); save(); $('note').textContent = ''; });
$('form').addEventListener('submit', async e => {
  e.preventDefault();
  const a = read();
  if (!a.text.trim() && !a.more.trim() && !a.area && !Object.keys(a.votes).length) { $('note').textContent = 'Write something or answer a question first.'; $('text').focus(); return; }
  $('go').disabled = true; $('note').textContent = 'Sending';
  try {
    lastId = (await call('api/answers', 'POST', a)).id;
    try { localStorage.removeItem(DRAFT); } catch {}
    others(); $('note').textContent = $('backNote').textContent = ''; $('back').hidden = false; show(true); $('thanks').textContent = 'Thank you. It arrived.'; $('thanks').focus();
  } catch (err) { $('note').textContent = err instanceof TypeError ? 'No connection. Your words are still here: send again in a moment.' : err.message; }
  $('go').disabled = false;
});
$('again').addEventListener('click', () => { $('form').reset(); draw(); show(false); $('text').focus(); });
$('back').addEventListener('click', async () => {
  $('back').disabled = true;
  try { await call('api/answers/' + lastId, 'DELETE'); $('back').hidden = true; $('thanks').textContent = 'Taken back.'; $('backNote').textContent = 'Your answer is deleted.'; }
  catch (err) { $('backNote').textContent = 'Your answer is not deleted yet. Try again in a moment.'; }
  $('back').disabled = false;
});

src = (new URLSearchParams(location.search).get('from') || '').slice(0, 40);
if (framed) {
  addEventListener('message', e => { if (e.source === parent && e.data?.fortuanPage) { page = e.data.fortuanPage; draw(); } });
  parent.postMessage({ fortuan: 'ready' }, '*');
} else {
  try { page = await call('api/page', 'GET'); }
  catch { try { page = { tally: {}, ...await (await fetch('questions.json')).json() }; } catch {} }
  draw();
}
