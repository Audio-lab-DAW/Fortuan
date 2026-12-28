# Songs in a cloud of the user's own

Ilja, 27 December 2026: "save your projects on that cloud or your own server and be able to open the same project on, let's say,
your MacBook that has the OS and your main computer", and "without an account as well". Ilja's pick (AC2 SI1 PL1234567 SY1 BO1 CL1 ... FR1):
own cloud first, sent after each save, changed on both = both kept, the sign in the song's tab.

**Where:** File > Cloud… (`cloud.open`), the cloud in a song's tab, Settings > Project > Cloud. Also `cloud.sendNow`,
`cloud.keepOut`. The app never asks: nothing goes anywhere before a place is picked.

**Places:** a folder (iCloud Drive, Dropbox, OneDrive, Syncthing carry it), Nextcloud (sign-in in the web browser, login flow v2),
an own server (`tools/own-server/fortuan-server.py`, address and code), any other WebDAV server (address, name, password).
Google Drive, Dropbox and OneDrive directly need Fortuan to be registered there first; they would be one more `Place` each.

**Code:** `native/app/cloud/`: `place.*` (a store of files by name), `keeper.*` (the rules, no windows), `cloud.*` (when it looks, open
songs, Quit), `window.cpp`. Test: `fortuan_native_cloud_test`; with `--dav URL USER KEY` on a real server. `python3 tools/own-server/test_server.py`.

## What lies in the place

    Fortuan Cloud/fortuan.json                    {"fortuan":1,"id":...}: which place this is
    Fortuan Cloud/songs/<song>.<computer>.json    the song as this computer left it last (a "head")
    Fortuan Cloud/pieces/<song>/<sha256>          the pieces of its .421

- A computer writes only heads with its own id. So no two write the same file, no server needs to lock anything, and a sync
  program never has to make a "conflicted copy".
- A head says which saves of which computer went into it (`seen`). Of two heads one has seen the other (it is newer) or not
  (changed on both).
- A .421 is cut where its big parts begin and end (`cutSong`), so a recording is the same piece after every save. Put together it is
  the same file, byte for byte; `sha` is checked before it takes its place. Pieces are 8 MB at most.
- The head is written last. A head whose pieces are not there yet ("Still arriving") is looked at again later.
- Some servers count a file's time in whole seconds, so two saves in one second look the same. A head is read again until a few
  seconds passed since its mark was first seen (`Keeper::Tag`).
- Pieces nobody needs go after two days: another computer may still be reading the state before.
- On the computers songs are ordinary .421 files. `<settings>/cloud.json` remembers what was sent and seen.

## Rules
- Nothing is ever lost: before a newer song takes its place, the old file goes into "song backups"; a file that changed since the
  look began is not touched.
- Changed on both: this computer's one becomes "Name (Computer)" beside the song, also in the open tab. Two computers that find the
  same two states make the same second song (`copyOf`).
- A song with unsaved changes, or one that plays, is never replaced: its sign says that a newer one waits.
- No timer while everything is sent. It looks after a save, when the app comes to the front, and at most every 30 s while
  somebody uses the app. In Live and while recording not at all.
- Quit waits while a song goes out, with "Close now". Without a connection it goes out at the next start.
- http only inside a home network (`atHome`); elsewhere https. The key is in the Keychain / Credential Manager.
- Songs are not encrypted in the place: whoever can read the folder can read them.
