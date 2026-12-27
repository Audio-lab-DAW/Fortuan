# Fortuan's feedback page

A page where people say what they would change in Fortuan. `public/` is the page, `src/worker.js` the small server that keeps the answers. Both run on Cloudflare's free plan.

- No account, no cookies, no tracking. The IP address is not kept. Contact details are deleted after a year. Everybody can take back an answer right after sending it.
- `public/choose.js` picks the questions: the ones we know least about come up most, and one with a clear answer is not asked any more.
- `?from=` in a link says which post somebody came from.

Try it here: `npm i`, `npm run dev`.
Put it online: `npx wrangler login`, `npm run deploy`, then once `npx wrangler secret put OWNER_KEY`.

`desk/` and `tools/learn.mjs` group many answers into the main points (`npm run pull`); how that goes is in LEARN.md. Answers land in `data/`, which never goes into the repository. Tests: `npm test`.

The font is Schibsted Grotesk (SIL Open Font License 1.1).
