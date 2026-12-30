-- The public wish list. Only the owner writes wishes; strangers' words never appear here by themselves.
CREATE TABLE wishes (
  id TEXT PRIMARY KEY,
  at INTEGER NOT NULL,          -- ms, first published
  title TEXT NOT NULL,
  about TEXT NOT NULL,
  icon TEXT NOT NULL,
  state TEXT NOT NULL           -- open, building, done or hidden
);
-- One top three per browser: a is first choice, b second, c third. '' = none.
CREATE TABLE ballots (
  voter TEXT PRIMARY KEY,       -- a random id the page makes up
  at INTEGER NOT NULL,          -- ms
  a TEXT NOT NULL,
  b TEXT NOT NULL,
  c TEXT NOT NULL
);
