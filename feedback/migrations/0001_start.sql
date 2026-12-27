CREATE TABLE answers (
  id TEXT PRIMARY KEY,
  at INTEGER NOT NULL,          -- ms
  src TEXT NOT NULL,            -- which post or place the link was in
  text TEXT NOT NULL,
  area TEXT NOT NULL,
  more TEXT NOT NULL,
  used TEXT NOT NULL,           -- how far they got with Fortuan
  daw TEXT NOT NULL,
  votes TEXT NOT NULL,          -- {"s1":"y"}
  contact TEXT NOT NULL
);
CREATE INDEX answers_at ON answers(at);
CREATE TABLE tally (id TEXT PRIMARY KEY, y INTEGER NOT NULL DEFAULT 0, n INTEGER NOT NULL DEFAULT 0, m INTEGER NOT NULL DEFAULT 0);
CREATE TABLE page (id INTEGER PRIMARY KEY CHECK (id = 1), json TEXT NOT NULL);
