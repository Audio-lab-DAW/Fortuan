# Fortuan's feedback page

A page where people say what they would change in Fortuan. `public/` is the page, `src/worker.js` the small server that keeps the answers. Both run on Cloudflare's free plan.

- No account, no cookies, no tracking. The IP address is not kept. Contact details are deleted after a year. Everybody can take back an answer right after sending it.
- `public/choose.js` picks the questions: the ones we know least about come up most, and one with a clear answer is not asked any more.
- `?from=` in a link says which post somebody came from.
- The desktop app also sends crash reports (`/api/crashes`) and one picture per answer (JPEG, within 15 minutes of the answer). Taking an answer back deletes its picture. Kept: the newest 5,000 reports for a year, the newest 450 pictures for 180 days. Only the owner can read them.

`/wishes` is the public wish list: a visitor taps a top three (3, 2 and 1 points), everybody sees the counts. The wishes are written by the owner (`desk/wishes.json`, `node tools/wish.mjs put`), never by strangers directly; ideas sent through the page or the app are merged into them. No account is needed, so somebody determined could vote more than once (Cloudflare limits how fast).

Try it here: `npm i`, `npm run dev`.
Put it online: `npx wrangler login`, `npm run deploy`, then once `npx wrangler secret put OWNER_KEY`.

A search of the app's ? menu that found no tutorial arrives as an answer with `src` = `search` (the words and the version only); `npm run pull` counts them in `data/searches.json`.

The app also shares what it learned from playing, when a person says yes (`/api/lessons`: counts only, no name, id or address, only the day). `node tools/lessons.mjs` adds it all up into `data/lessons.json`. See docs/native-ui/sharing.md.

`desk/` and `tools/learn.mjs` group many answers into the main points (`npm run pull`); how that goes is in LEARN.md. `node tools/crashes.mjs pull` and `pictures` fetch crash reports and pictures. All of it lands in `data/`, which never goes into the repository. Tests: `npm test`.

The font is Schibsted Grotesk (SIL Open Font License 1.1).
