# Lines about changes (Ilja, 28 Dec 2026)

After an update Fortuan shows what is new, and it has to be read at a glance. Each change is one line in
`native/app/res/update-notes.txt`, newest version on top:

    v1.869 [new! Mixer] Volume from the button. Drag or scroll over a track there.

- **Kind:** `new`, `better` or `fixed`. A `!` after it makes the change a big one: a card with a picture, on top. At most
  4 of them in one version, only for what somebody would tell a friend.
- **Part of the app**, one of: `Tracks`, `Clips`, `Notes`, `Automation`, `Mixer`, `Instruments`, `Effects`, `Browser`, `Map`, `Live`,
  `Playing`, `Sound`, `Controllers`, `Plug-ins`, `Files`, `Export`, `Look`, `Mouse and keys`, `Help`, `Speed`, `Updates`, `Fortuan OS`.
- **Name:** 2 to 6 words that say the change, 48 letters at most, then a full stop. "Bounce in place", not "Clips can now be bounced".
- **Detail:** one or two short sentences, only where the name is not enough. It opens with a click (on a card it always shows).
- Put small things that belong together into one line. Leave out what nobody can see or hear.

The window sorts by itself: big ones first, then the part with the most new things, new before better, the fixes folded at
the end. Between big ones the order in the file counts.

`python3 tools/native-app/check_notes.py` checks the lines, and native-ui.yml runs it at its start. `make_manifest.py` writes
the lines without their signs as `notes` (copies up to 1.868 and the release page show those) and with them as `changes`.
