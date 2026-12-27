import test from 'node:test'; import assert from 'node:assert/strict'; import { readFileSync } from 'node:fs';
import { choose, settled } from '../public/choose.js'; import { gist } from '../desk/gist.js';
const themes = JSON.parse(readFileSync(new URL('../desk/themes.json', import.meta.url))), now = 1e12;
const a = (id, text, more = {}) => ({ id, at: now - 1000, src: 'x', text, more: '', used: '', votes: {}, ...more });
test('a clear question is settled, a split or young one is not', () => { assert(settled({ y: 90, n: 10 })); assert(!settled({ y: 50, n: 50 })); assert(!settled({ y: 9, n: 0 })); });
test('settled questions are never shown', () => { for (let i = 0; i < 200; i++) assert.equal(choose([{ id: 'a' }, { id: 'b' }], { a: { y: 90, n: 10 } }, 1)[0].id, 'b'); });
test('repeats count once, the rest waits for a reader', () => {
  const g = gist([a('1', 'My VST3 folder is not found'), a('2', 'my vst3 folder is NOT found!'), a('3', 'Pre-fader sends please')], themes, [], { now });
  assert.equal(g.repeats, 1); assert.equal(g.points[0].id, 'plug'); assert.deepEqual(g.loose.map(x => x.id), ['3']);
});
test('a hand-set answer beats its words', () => assert.equal(gist([a('1', 'I love the presets a lot')], themes, [], { now, set: { 1: [] } }).points.length, 0));
test('20,000 answers are grouped within two seconds', () => { const l = Array.from({ length: 20000 }, (_, i) => a('' + i, 'It crashed when I opened song ' + i)), t = Date.now(); gist(l, themes, [], { now }); assert(Date.now() - t < 2000); });
