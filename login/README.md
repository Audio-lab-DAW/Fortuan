# Fortuan sign-in server

An account is never needed to use Fortuan. It is for later: settings, presets and shared pages.
This version keeps the address, the ways in and the computers. Nothing else. No password.

A Cloudflare Worker with a D1 database, on the free plan. `npm install && npm test` runs it on a local database;
`npm run dev` serves it. Ways in and mail services show up only when their keys are set, so it runs with none.

## One way in for everything
1. App: `POST /api/start {computer}` gives `id`, `wait`, a six-digit `number`, and `open`, the page for the browser.
2. Browser: mailed link, a service or a passkey. Then one press, under the same number.
3. App: `GET /api/wait` with the wait key, about every 2 s while its window is open, gets the session key once.

A signed-in computer can let a new one in by its number (`POST /api/letin`), and add ways in (start with its key).
Also: `/api/me`, `/api/signout`, `/api/signout-all`, `DELETE /api/account`, `/api/ways`, `/api/health`.

## What keeps it working
- Mail goes to the first service that can: Resend, Mailjet, SMTP2GO, Brevo (100 + 200 + 200 + 300 a day free,
  checked 30 Dec 2026; SMTP2GO 1,000 a month). Error, full or 5 s silent: the next. Limits are counted here.
- Above 80 % of the day, mail goes only to addresses that already have an account, and OWNER_EMAIL is told.
- The four services, passkeys and letting in from another computer need no mail.
- A signed-in computer keeps its key for a year. Any server fault answers 503, never "signed out": the app
  must keep its key on anything but 401, and never make opening a song wait for this server.
- With `PASS_KEY` (an Ed25519 private key as JWK) the app gets a signed pass it can check by itself.
- A new computer on an account that has others: a mail with "sign it out".
- The same code runs on any machine with Node 22 and SQLite: `npm run node` (`src/sqlite.js`, `node.js`).
- Not built: copying accounts to a second server, a second address in the app, daily encrypted copies, a guard
  that tries a sign-in. A backup without a disk (Amazon Lambda) would need another store than SQLite.
  Until then, while Cloudflare is down, nobody new can sign in.

## Secrets (`wrangler secret put NAME`, on the Mac mini, never in a file or a chat)
`ORIGIN` (the server's own address), `PASS_KEY`, `MAIL_FROM`, `OWNER_EMAIL`, `OWNER_KEY`,
`RESEND_KEY`, `MAILJET_KEY`, `MAILJET_SECRET`, `SMTP2GO_KEY`, `BREVO_KEY`,
`GOOGLE_ID`, `GOOGLE_SECRET`, `MICROSOFT_ID`, `MICROSOFT_SECRET`, `DISCORD_ID`, `DISCORD_SECRET`, `GITHUB_ID`, `GITHUB_SECRET`.
Return address to register with each service: `ORIGIN/auth/google/back` (same for the others).

## Before it goes online
Set ORIGIN (passkeys are tied to it). SPF, DKIM and DMARC for each mail service before the first mail.
A privacy row in PRIVACY.md with the app's window. One real run of each way in.
