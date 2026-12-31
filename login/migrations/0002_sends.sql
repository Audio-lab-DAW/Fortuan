-- What happened to each sign-in mail. No address is kept here.
CREATE TABLE sends (id TEXT PRIMARY KEY, request TEXT NOT NULL, provider TEXT NOT NULL, ref TEXT NOT NULL, at INTEGER NOT NULL, state TEXT NOT NULL DEFAULT 'sent', done INTEGER, retried INTEGER NOT NULL DEFAULT 0);
CREATE INDEX sends_request ON sends (request, at);
CREATE INDEX sends_ref ON sends (provider, ref);
