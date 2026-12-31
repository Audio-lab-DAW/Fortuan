-- What copies of the app learned from playing (docs/native-ui/sharing.md). Counts only; `at` is the day, not the moment.
CREATE TABLE lessons (
  id TEXT PRIMARY KEY,
  at INTEGER NOT NULL,          -- ms, start of the day
  ver TEXT NOT NULL,
  plat TEXT NOT NULL,
  data TEXT NOT NULL            -- {notes, step[16], late[16], loud[16], len[8], move[25]}
);
CREATE INDEX lessons_at ON lessons(at);
