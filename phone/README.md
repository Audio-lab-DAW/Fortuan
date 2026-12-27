# Your phone as Fortuan's microphone

Room correction shows a code; a phone scans it, opens this page, and is the microphone. Nothing to install, no account.
`public/` is the page, `src/worker.js` the small server between the phone and Fortuan. Both run on Cloudflare's free plan.

- **Nobody else hears it.** The sound is locked on the phone (AES-256-GCM) and opened in Fortuan. The key is only in the code, behind the `#`, a part of an address that browsers never send. The server passes on what it can't read and keeps nothing.
- **Only while you measure.** Between two measurements the phone sends no sound.
- **Fortuan's side:** `native/app/core/phone_mic.*` (the line), `phone_lock.h` (the lock), `room_window.cpp` (the code). How it is measured: docs/native-ui/room-correction.md.

Try it here: `npm i`, `npm run dev`. A phone allows its microphone only on an https page, so for a real phone the page has to be online.
Put it online: `npx wrangler login`, `npm run deploy`. The address stands in `PhoneMic::server`; installed copies know only that one.

Tests: `npm test` (server and page), `node tools/together.mjs PATH/fortuan_native_room_test` (Fortuan, server and page together).
Both need `npm i --no-save puppeteer-core` and Chrome (`CHROME=path`).

The font is Schibsted Grotesk (SIL Open Font License 1.1).
