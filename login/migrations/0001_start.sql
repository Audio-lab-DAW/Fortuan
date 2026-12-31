-- Kept about a person: address, ways in, computers, times. Nothing else.
CREATE TABLE accounts (id TEXT PRIMARY KEY, email TEXT UNIQUE, at INTEGER NOT NULL);
CREATE TABLE ways (provider TEXT NOT NULL, subject TEXT NOT NULL, account TEXT NOT NULL, at INTEGER NOT NULL, PRIMARY KEY (provider, subject));
CREATE TABLE passkeys (id TEXT PRIMARY KEY, account TEXT NOT NULL, alg INTEGER NOT NULL, key TEXT NOT NULL, at INTEGER NOT NULL);
-- Every key and link is stored only as its SHA-256.
CREATE TABLE sessions (key TEXT PRIMARY KEY, account TEXT NOT NULL, computer TEXT NOT NULL, at INTEGER NOT NULL, seen INTEGER NOT NULL);
CREATE TABLE requests (id TEXT PRIMARY KEY, wait TEXT NOT NULL UNIQUE, number TEXT NOT NULL, computer TEXT NOT NULL, until INTEGER NOT NULL, adding TEXT, approved TEXT);
CREATE TABLE tickets (key TEXT PRIMARY KEY, request TEXT NOT NULL, kind TEXT NOT NULL, subject TEXT NOT NULL, email TEXT, until INTEGER NOT NULL);
CREATE TABLE hits (k TEXT NOT NULL, at INTEGER NOT NULL);
CREATE INDEX hits_k ON hits (k, at);
CREATE TABLE mail (day TEXT NOT NULL, provider TEXT NOT NULL, sent INTEGER NOT NULL DEFAULT 0, fails INTEGER NOT NULL DEFAULT 0, rest INTEGER NOT NULL DEFAULT 0, PRIMARY KEY (day, provider));
