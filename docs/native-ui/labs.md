# The Labs inside Fortuan (Settings > Developer > Labs)

Ilja, 31 Dec 2026: all the pickers inside Fortuan, so that they play straight to the DAC; the web page on the phone, on the
computer and the one in Fortuan always hold the same picks; under Settings > Developer, never under View.

| Row | What it is |
| --- | --- |
| Sound Lab (`dev.soundLab`) | the web's Sound Lab, folder id `sound`; until it has come over, the app's own rounds (`view.soundPicker`) |
| Desktop SDK (`dev.sdk`) | the web's design picker, folder id `design` |
| Scaling Lab, Artist Name Lab | windows of the app itself, not on the web |

The app's own rounds record layout, ratings, A or B answers and melody taste in the `sound` folder (`out/`), collections
`appKeys`, `appRatings`, `appDuels`, `appMelodies`.

## How a pick travels

Ilja, 31 Dec, later: sounds are picked on the phone and in Fortuan only, no longer on the computer's web page.

The picks live in an artifact's database, which only claude.ai can open, and Fortuan offers no Claude sign-in
(connect-claude.md). So one page, **Fortuan Link**, holds the picks and the pages themselves. On the phone it shows the Lab.
Installed once from Claude as a small Mac app it copies both ways between its own database and a folder that Fortuan reads.
(It cannot embed the Labs' own pages instead: Claude answers "unsupported" in an installed app's window, 31 Dec 2026.)

    <settings>/labs/<id>/site/      the page's files, as on the web
                        /in.json    {"docs": {"ratings/abc": {...}}}: everything saved on the web
                        /out/*.json picks made in Fortuan and not on the web yet: {path, op: set|merge|delete, data, t}
                        /link.txt   touched by Fortuan Link while it works

Order that must hold: Link writes a pick to the web, then `in.json` with it inside, and only then deletes the file in `out/`.
So a pick is always in one of the two, also when either program is closed. Without Link everything works; the picks wait.
On a clash the newer `at` wins; for `now/*` (the running round) the last write.

Fortuan Link: https://claude.ai/artifact/JbMoKMYscfuNqXuErRJYGU (source and test: project files, labs-link/page/). It is changed rarely: a
new version asks for its permission again. Fortuan starts it in the background when a Lab opens and it does not run.

In Link's database: `lab/<id>/<collection>/<doc>` the picks, `site/<id>` which files the page has and in which asset each is.
A page is changed by uploading assets and writing `site/<id>`, never by a new version of Link (labs-link/README.md in the project files).

## In the app (native/app/labs/)

- `lab_folder`: the folder above. Files of the page are served only from `site/`.
- `lab_page.js`: put in before the page's scripts. The page's database on top of the folder and, where the Lab has sound, an
  `AudioContext` whose sounds go to Fortuan. The page itself is unchanged.
  Its note box can listen: `dictation` as Claude's own pages have it, from the Mac's speech recognition (`FNLabMic`).
- `lab_mixer`: plays them, sample-exact, on the sound card's thread. The page's clock is this mixer's clock.
- `lab_desk`: one open Lab. Takes the output at the page's rate (`SoundPage::takeOutput`), silent until its true rate is known.
- `labs`: the commands. `platform/mac/labs_mac.mm`: the window (WKWebView). Other systems have no window yet (`Host::openLab`).

The Desktop SDK's few questions with sound (Earth, Push, Tuning) make their own tones and play through the web view, so
through the system's output, not straight to the DAC.

## Checks

- `fortuan_native_labs_test`: mixer, folder, desk.
- `tools/native-app/labs_page_check.mjs`: the real page in Chromium against the app's side.
- `"Fortuan Native" --lab-check <settings folder> <id> <out> [script]`: the window alone on a Mac; writes `lab.png` and `lab.json`.
