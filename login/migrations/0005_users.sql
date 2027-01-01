-- Account support and owner access. Raw network addresses are not kept.
-- From now on a hash tied to the sign-in, never the address.
UPDATE requests SET ip = NULL;
ALTER TABLE requests ADD COLUMN country TEXT;
ALTER TABLE requests ADD COLUMN version TEXT;
ALTER TABLE requests ADD COLUMN system TEXT;
ALTER TABLE requests ADD COLUMN method TEXT;
ALTER TABLE accounts ADD COLUMN name TEXT;
ALTER TABLE accounts ADD COLUMN country TEXT;
ALTER TABLE accounts ADD COLUMN version TEXT;
ALTER TABLE accounts ADD COLUMN system TEXT;
ALTER TABLE accounts ADD COLUMN last_seen INTEGER;
ALTER TABLE accounts ADD COLUMN details_at INTEGER;
ALTER TABLE accounts ADD COLUMN news_at INTEGER;
ALTER TABLE accounts ADD COLUMN news_notice TEXT;

CREATE INDEX sessions_account ON sessions(account);
UPDATE accounts SET last_seen = (SELECT MAX(seen) FROM sessions WHERE account = accounts.id);
CREATE TABLE signins (account TEXT NOT NULL, at INTEGER NOT NULL, method TEXT, computer TEXT NOT NULL);
CREATE INDEX signins_recent ON signins(at DESC);
CREATE INDEX signins_account ON signins(account);
INSERT INTO signins (account, at, computer)
SELECT account, at, computer FROM sessions WHERE at >= CAST(strftime('%s','now') AS INTEGER)*1000 - 2592000000;

CREATE TABLE signin_mail (request TEXT PRIMARY KEY, email TEXT NOT NULL, at INTEGER NOT NULL);
CREATE INDEX signin_mail_email ON signin_mail(email, at DESC);
-- Keep the latest code's recipient for sign-ins already waiting when the service updates.
INSERT INTO signin_mail (request, email, at)
SELECT r.id, t.email, t.until - 900000 FROM requests r JOIN tickets t ON t.key = (
  SELECT key FROM tickets WHERE request = r.id AND kind = 'code' AND email IS NOT NULL
  AND until > CAST(strftime('%s','now') AS INTEGER)*1000 ORDER BY until DESC, rowid DESC LIMIT 1
)
WHERE r.approved IS NULL AND r.until > CAST(strftime('%s','now') AS INTEGER)*1000;

CREATE TABLE owner_proofs (key TEXT PRIMARY KEY, email TEXT NOT NULL, challenge TEXT, code TEXT, tries INTEGER NOT NULL DEFAULT 0, until INTEGER NOT NULL);
CREATE TABLE owner_sessions (key TEXT PRIMARY KEY, email TEXT NOT NULL, until INTEGER NOT NULL);
CREATE TABLE owner_actions (at INTEGER NOT NULL, action TEXT NOT NULL, target TEXT, result TEXT NOT NULL);
CREATE INDEX owner_actions_at ON owner_actions(at DESC);

CREATE TABLE daily_runs (day TEXT PRIMARY KEY, total INTEGER NOT NULL);
ALTER TABLE tickets ADD COLUMN name TEXT;
ALTER TABLE accounts ADD COLUMN joined_by TEXT;
ALTER TABLE accounts ADD COLUMN joined_on TEXT;
