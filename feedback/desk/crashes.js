// Crash reports in: names for the addresses, the same crashes together. Used by tools/crashes.mjs.
// Everything in a report was sent by a stranger.
const APP = 'Fortuan';
// Frames of the crash handler and of the way down to it: they say nothing about the fault.
const SKIP = /(^|::| )(abort|raise|gsignal|terminate|__terminate|__cxa_throw|__cxa_rethrow|_sigtramp|(__)?pthread_kill)\b|(signal|terminate|abort|crash|exception)_?(handler|filter)|crash(es)?::/i;

// A symbol file's lines "<hex offset> <name>".
export const symbols = text => text.split('\n').map(l => /^([0-9a-f]+) (.+?)\r?$/i.exec(l)).filter(Boolean)
  .map(m => [parseInt(m[1], 16), m[2]]).sort((a, b) => a[0] - b[0]);

function find(table, at) {
  let lo = 0, hi = table.length;
  while (lo < hi) { const mid = (lo + hi) >> 1; if (table[mid][0] <= at) lo = mid + 1; else hi = mid; }
  return table[lo - 1];
}

// "module+0xHEX" entries to {mod, name, text}. Only the app's own frames get a name.
export const symbolise = (stack, table) => stack.map((raw, i) => {
  const [, mod = raw, hex] = /^(.*)\+0x([0-9a-f]+)$/.exec(raw) || [];
  const at = parseInt(hex, 16);
  // All but the first are return addresses: the call is the byte before.
  const s = mod === APP && table ? find(table, i ? at - 1 : at) : undefined;
  return s ? { mod, name: s[1], text: `${s[1]} +0x${(at - s[0]).toString(16)}` } : { mod, name: null, text: raw };
});

const step = t => (t || '').replace(/^-[0-9.]+s /, '');
function parts(c) {
  if (c.kind === 'late' || c.kind === 'slow') return [(c.now || '').replace(/\d+ /g, '')];
  if (c.kind === 'froze') return [step(c.trail.at(-1))];
  const own = c.frames.filter(f => f.mod === APP && f.name && !SKIP.test(f.name)).slice(0, 3).map(f => f.name);
  if (own.length) return own;
  // No stack at all: what happened, without the address.
  return c.frames.length ? c.frames.slice(0, 3).map(f => f.mod) : [c.what.replace(/0x[0-9a-f]+/gi, '?')];
}

// Crashes with `frames` in, groups out: the most frequent first, the newest report first in each.
export function group(crashes) {
  const by = new Map();
  for (const c of [...crashes].sort((a, b) => b.at - a.at)) {
    const p = parts(c), key = JSON.stringify([c.kind, ...p]);
    if (!by.has(key)) by.set(key, { key, kind: c.kind, name: p.join(' < ') || '(nothing known)', crashes: [] });
    by.get(key).crashes.push(c);
  }
  return [...by.values()].map(g => ({ ...g, count: g.crashes.length,
    versions: [...new Set(g.crashes.map(c => c.build ? `${c.ver} (${c.build})` : c.ver))],
    systems: [...new Set(g.crashes.map(c => `${c.plat} ${c.os}`.trim()))],
    note: g.crashes.find(c => c.note)?.note || '', trail: g.crashes[0].trail.slice(-8)
  })).sort((a, b) => b.count - a.count || b.crashes[0].at - a.crashes[0].at);
}
