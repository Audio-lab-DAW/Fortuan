-- Crash reports of the app, and one picture per answer.
CREATE TABLE crashes (
  id TEXT PRIMARY KEY,
  at INTEGER NOT NULL,          -- ms
  kind TEXT NOT NULL,           -- crash or froze
  what TEXT NOT NULL,
  thread TEXT NOT NULL,
  ver TEXT NOT NULL,
  build TEXT NOT NULL,
  plat TEXT NOT NULL,
  os TEXT NOT NULL,
  gpu TEXT NOT NULL,
  up INTEGER NOT NULL,          -- seconds the app ran
  now TEXT NOT NULL,            -- what it was doing
  note TEXT NOT NULL,
  stack TEXT NOT NULL,          -- ["module+0x1a"]
  trail TEXT NOT NULL           -- ["-12.3s text"]
);
CREATE INDEX crashes_at ON crashes(at);
CREATE TABLE pictures (
  id TEXT PRIMARY KEY,          -- the answer's id
  at INTEGER NOT NULL,          -- ms
  data BLOB NOT NULL            -- JPEG
);
CREATE INDEX pictures_at ON pictures(at);
