# Lines about changes (Ilja, 28 Dec 2026)

After an update Fortuan shows what is new, and it has to be read at a glance. Each change is one line in
`native/app/res/update-notes.txt`, newest version on top:

    v1.869 [new! Mixer] Volume from the button. Drag or scroll over a track there.

- **Kind:** `new`, `better` or `fixed`. A `!` after it makes the change a big one: a card with a picture, on top. At most
  4 of them in one version, only for what somebody would tell a friend.
- **Part of the app**, one of: `Tracks`, `Clips`, `Notes`, `Automation`, `Mixer`, `Instruments`, `Effects`, `Browser`, `Map`, `Live`,
  `Playing`, `Sound`, `Controllers`, `Plug-ins`, `Files`, `Export`, `Look`, `Mouse and keys`, `Help`, `Speed`, `Updates`, `Fortuan OS`.
- **System**, only where one system has the change: `[fixed Sound, Windows]`, also `Mac` or `Linux`. The others don't see
  the line; `Fortuan OS` lines show only there (Ilja, 31 Dec 2026).
- **Name:** 2 to 6 words that say the change, 48 letters at most, then a full stop. "Bounce in place", not "Clips can now be bounced".
- **Detail:** one or two short sentences, on every line from 1.873 on. The first one stands under the name and must be enough
  by itself; the second comes under the pointer (on a card both show).
- Put small things that belong together into one line. Leave out what nobody can see or hear.

The window sorts by itself: big ones first, then three columns, New, Better and Fixed; in each the part of the app with the
most new things first. Between big ones the order in the file counts.

`python3 tools/native-app/check_notes.py` checks the lines, and native-ui.yml runs it at its start. `make_manifest.py` writes
the lines without their signs as `notes` (copies up to 1.868 and the release page show those) and with them as `changes`.

## How a big change works (Ilja, 28 Dec 2026)

Every big change from 1.870 on has a guide in `native/app/res/update-guides.txt`: 2 to 4 steps, each a flat sign and a
few words, shown side by side on its card, with a `Show me` button where one command or Settings page leads there.

    == Double a vocal in one click
    menu: Right-click a vocal clip
    click: Pick Double vocal
    listen: Play and set how loud
    show: clip.vocalDouble

The name after `==` is the note's name without its full stop. Signs: `add`, `click`, `menu` (right-click), `drag`,
`play`, `stop`, `listen`, `settings`. A new sign is drawn in `frame/changes.cpp` and listed in `check_notes.py`,
which fails a big change without its steps.

## Merging main

`.gitattributes` keeps both sides' new lines of `update-notes.txt` when main is merged into a branch, so two changes
no longer clash there. GitHub's own page does not do this: merge main on your computer.
