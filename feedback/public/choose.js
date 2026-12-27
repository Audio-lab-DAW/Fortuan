// Which statements a visitor gets, from what is known so far. Shared by the page, the server's owner tools and the tests.
export const known = (t = {}) => {
  const y = t.y || 0, n = t.n || 0, p = (y + 1) / (y + n + 2);
  return { y, n, count: y + n, p, unsure: Math.sqrt(p * (1 - p) / (y + n + 3)) };
};
// Settled: enough votes, and clearly to one side. It is not asked any more.
export const settled = t => { const k = known(t); return k.count >= 40 && Math.abs(k.p - .5) > 3 * k.unsure; };
// The less we know about a statement, the likelier it is shown.
export function choose(statements, tally = {}, count = 4, rand = Math.random) {
  const open = statements.filter(s => !s.off && !settled(tally[s.id]));
  return open.map(s => ({ s, k: Math.pow(rand(), 1 / known(tally[s.id]).unsure ** 2) }))
    .sort((a, b) => b.k - a.k).slice(0, count).map(x => x.s);
}
