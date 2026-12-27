-- Sent only by the app, and only if the person leaves the tick on.
ALTER TABLE answers ADD COLUMN ver TEXT NOT NULL DEFAULT '';
ALTER TABLE answers ADD COLUMN os TEXT NOT NULL DEFAULT '';
