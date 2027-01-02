// The server's store on plain SQLite, shaped like Cloudflare's D1, so the same code runs on another host.
import { DatabaseSync } from 'node:sqlite';
import { readFileSync, readdirSync } from 'node:fs';

export function open(file) {
  const db = new DatabaseSync(file);
  const dir = new URL('../migrations/', import.meta.url);
  db.exec('CREATE TABLE IF NOT EXISTS done (name TEXT PRIMARY KEY)');
  const migrated = db.prepare('SELECT 1 FROM done WHERE name = ?');
  const record = db.prepare('INSERT INTO done VALUES (?)');
  for (const f of readdirSync(dir).sort()) {
    if (migrated.get(f)) continue;
    db.exec('BEGIN IMMEDIATE');
    try {
      if (!migrated.get(f)) {
        db.exec(readFileSync(new URL(f, dir), 'utf8'));
        record.run(f);
      }
      db.exec('COMMIT');
    } catch (e) {
      db.exec('ROLLBACK');
      db.close();
      throw e;
    }
  }
  const statement = (q, values) => {
    // D1 allows ?1 to be used twice; give every place its own value.
    const list = [], text = q.replace(/\?(\d*)/g, (_, n) => { list.push(n ? values[n - 1] : values[list.length]); return '?'; });
    const run = () => ({ meta: { changes: Number(db.prepare(text).run(...list).changes) } });
    const all = () => ({ results: db.prepare(text).all(...list) });
    return { bind: (...v) => statement(q, v), run: async () => run(), all: async () => all(), first: async () => db.prepare(text).get(...list) ?? null, now: () => /^\s*SELECT|RETURNING/i.test(q) ? all() : run() };
  };
  return {
    prepare: q => statement(q, []),
    async batch(list) {
      db.exec('BEGIN');
      try { const r = list.map(s => s.now()); db.exec('COMMIT'); return r; } catch (e) { db.exec('ROLLBACK'); throw e; }
    }
  };
}
