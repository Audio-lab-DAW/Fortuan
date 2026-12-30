# Working together, stage 1: one song in a shared folder (design)

Design step, 29 Dec 2026. **All three parts are built** (`native/app/together/`, `native/app/song/finished.cpp`,
`native/app/imports/als_write.cpp`, tests `fortuan_native_together_test`, `fortuan_native_als_write_test`). **Part 3 waits for its gate:
nobody has opened its sets in Live yet** (section 8, docs/imports/README.md).
What was decided otherwise while building: sections 13 to 15, which count where they differ. Marks: [checked] = read in the repo, [design] = decided here, [check] = the builder looks
first, [Live] = cannot be known without Ableton Live. The owner's picks are fixed: a folder they already share, no account, no
server; turns by track (default) or send and accept (per song); finished sound with every track; "only what we both have"; a
person on Live installs nothing. Not here: real-time editing, the helper plug-in (room is left: section 9).

## 1. What is reused [checked]

- `native/app/cloud/place.h`: `folderPlace()` (list, get, put, remove by safe names). `keeper.h`: `Seen`, `orderOf()` (Same, Before,
  After, Apart), the "write only files of your own, head last" rule, `Keeper::Tag` (whole-second file times), `safeFileName`.
- `native/model/pf421.h`: a song is one meta piece and one piece per track, named by SHA-256 (`PieceCache`): an untouched track costs
  nothing to hash. Sounds are `audio/<id>.flac`; `Song::addAudioAs(id, …, flac)` takes one in.
- `fm::Store`: one `Tx` = one undo step; roots compared by pointer. `frame::TimeMachine::add(Snapshot{kind "before"})`, forks.
- `FileServices::renderTracks` (stems through `Exporter`, stops playback), `rest::exportDawproject(…, DawExtra)`, the MIDI file
  writer (`pianoroll/midi_file.h`), `imports::readForeign` / `build` (`.als`, DAWproject), `plugins.h` (`find(path, uid)`).
- In the song: `tracks[].sends` is a map by return track id, `grp` a group's id, automation is `pauto["t:<trackId>:…"]`,
  a frozen track plays `frz.clips` (scene.h:272). So everything of a track can be found by its id.

## 2. The folder [design]

    <shared>/<Song> Together/                    made by "Work Together…"; ordinary, visible, renamable
      Read Me.txt                                4 lines for a person without Fortuan (what to open, where to save)
      <Song> from <Name>.als                     Save for Live (part 3); its sounds are the WAVs below
      <Song> from <Name>.dawproject              with finished sound (part 3)
      Sounds and Notes/<Name>/NN <Track>.wav|.mid, Song.mid, Tempo.txt     (part 3)
      *.als, "<X> Project/<X>.als"               whatever a Live person saves here (read, never changed)
      Fortuan/together.json                      {"together":1,"song":"<10 signs>","name":"Song","by":"<person id>"}  written once
      Fortuan/people/<person id>.json            one person's whole state; only that computer writes it
      Fortuan/pieces/<sha256>                    parts, sounds (FLAC as in the .421), finished sounds (FLAC); written once, never changed

Each person's own song stays an ordinary `.421` in their project folder (never one file for two people). The meta key `tog` `{song, sound:{trackId:bufId}}`
and `<settings>/together.json` (folder, what was sent and taken, `left`) tie it to the folder. `tog`, `loop`, `loopRange`, `click`, `pins`, `work`, the view piece and every track's `solo` are **local**: they never travel.

**A part** is what is held and merged as one: each track (group and return tracks too), and `song` = the meta piece without
`tracks`, without the local keys and without `pauto*` entries that begin `t:<id>:`. A track's part is two pieces: the `.421`'s own
track piece (`solo` set false) and `auto` = its `pauto*` entries as one object. Tempo, signatures, sections, master and its
devices, chords, launcher scenes are in `song`. Other meta keys with a track
id in them [checked]: `pauto`, `pautoL`, `pautoOff`, `pautoT`, `pautoTrim` (`t:<id>:…`), `acol` (`p:t:<id>:…`), `ses.sl[<id>]` (launcher clips): all go with the track.

**A person file** (canonical `fm::json`, last key `"ok":1`; one without it is half-written and read again later):

    {"together":1,"song":"…","id":"p7c2m9q0aa","name":"Ana","on":"MacBook","app":"1.3","seq":41,"time":1798531200,
     "mode":{"n":1,"v":"turns"},                      v: turns | offers; highest (n, id) of all files counts
     "order":["t1a","t2b"],                           this person's track order
     "parts":{"t1a":{"piece":"<sha>","auto":"<sha>","rev":{"p7c2m9q0aa":7},
                     "say":{"n":12,"kind":"have","to":""},        have | give | ask | seize | drop
                     "sounds":{"b81k2m3x":"<sha>"},               every sound its clips and instrument use
                     "sound":"<sha>","soundOf":"<piece sha>","secs":183.2,"name":"Bass","kind":"inst"},
              "song":{"piece":"<sha>","rev":{…},"say":{…}}},
     "have":{"plugs":["vst3:<uid>","clap:<id>"],"devices":["proEq","fm6",…]},
     "wrote":["<sha256 of each .als / .dawproject this person wrote>"],"ok":1}

A file lists every part its person has now, also the ones they do not hold: so anyone's file is enough to join from, and "Ben has
it" can be shown. `time` and `on` are shown only; no rule reads a clock.

## 3. Surviving sync programs [design]

- **No two computers write one file.** A person file is its computer's; a piece's name is its content; other-program files carry
  the writer's name. So Dropbox, iCloud, Nextcloud, Syncthing have nothing to make a "conflicted copy" of.
- **Conflict copies that appear anyway** (a restored backup, a NAS): only names matching `^[a-z0-9]{10}\.json$` in `people/` and
  `^[0-9a-f]{64}$` in `pieces/` are read; "x (conflicted copy).json", "x 2.json", ".sync-conflict-…", "~…part", ".x.icloud" are
  ignored and never deleted. If the own file in the folder has a higher `seq` than this computer remembers, the id is in use
  elsewhere: this computer makes a new id and carries on.
- Writing: `~<id>.part` in the same folder, flush, rename. Pieces first, the person file last.
- A piece counts only when its SHA-256 is its name. A person file is taken in only when every piece it names is there and right;
  until then "Still arriving". iCloud placeholders count as not there. [checked] macOS could be asked
  with `startDownloadingUbiquitousItem`, a small Mac-only call; not built (needs a Mac to try), so Finder has to download the folder.
- Pieces no person file names and that are over 14 days old are removed, by whoever looks. Other files are never removed, except
  a person's own `Sounds and Notes/<Name>/` files that it replaces.
- Not encrypted, no protection: whoever can write the folder can do everything (as cloud.md).

## 4. Who you are, who holds what [design]

- **Identity:** the first "Work Together…" asks "Your name" (the computer's user name filled in). Settings `together.name`,
  `together.id` (10 random signs, once per computer). Two ids with the same name are the same person (their two computers).
  Joining with a name that is already there asks "Ana is here already. Is that you?" (Yes / Other name).
- **Holder of a part:** among everyone's `say` for it with kind have, give, seize or drop, the one with the highest `(n, id)`:
  have, seize = that person; give = `to` ("" = free); drop = the track is deleted. `n` is 1 + the highest `n` this computer has
  seen anywhere in the song. No log, nothing to compact, and every computer with the same files gets the same answer.
- What the buttons write. Take (a free part, or one given to me): `have`. Give: `give`, to a name or "". Ask: `ask`; the holder
  sees it while `ask.n` is above their own `n`; "Not now" rewrites their `have` with a new `n`. Take anyway (offered only after
  an own Ask): `seize`. Delete track: `drop`. A new track: `have` by its maker. Start: the starter has every part.
- **Versions:** `rev` is a `cloud::Seen` per part. At Send, a part whose pieces differ from what this person last sent gets
  `rev[me] + 1`, merged with every `rev` it took in. `orderOf` says newer, older or changed on both.
- **Turns (default):** only the holder changes a part. The guard: `fm::Store` gets `allow(oldRoot, newRoot, why&)`, called in
  `commit`, undo and redo; `Together` compares track pointers and the non-local meta keys; a change to a part not held aborts
  the step with the notice "Ana has Bass. Ask for it." `solo` and local keys pass. New tracks pass. A knob drag (gesture) on a
  part not held is refused at its start by the same test. [checked] There is no `Store::gesture`: a drag is one commit that is amended, so
  every step is asked and refused; what the hand moved goes back when it lets go.
- **An offer** is any version of a part that is not simply the holder's newer one: (a) offers mode: every newer or apart
  version from anyone; (b) turns mode: a version from somebody who is not the holder (two took a free track while offline; a
  holder who kept working after "Take anyway"); (c) a track from another program (section 8). So nothing is ever dropped: the
  loser of a race sees "Ben has Bass now. Yours waits as an offer to Ben."
- **Send and accept (offers mode):** no guard, nobody holds; `say` is kept but not used. Each person decides for themselves, so
  two people can have different versions of a track until one takes the other's; the row says "Differs from Ana". Leave it
  merges the offer's `rev` into mine and adds 1 (mine is now the newer one) and remembers the piece in `left`; a piece that
  comes back to its own sender shows as "Ben kept his", not as an offer.

## 5. Send, look, take in [design]

**Send** (`together.send`, the window's button, asked at Close and before Give: "Send first?"). It is not tied to Save, because
finished sound takes time and `renderTracks` stops playback [checked].
1. Save the song. Find parts that differ from the last Send (piece hashes from `PieceCache`).
2. Finished sound for each changed track that is mine (turns: held; offers: changed by me): `renderTracks` gets
   `TrackRender{only: ids, preFader: true}`: after the track's devices, before its fader, pan and sends, from the song's start,
   FLAC 24 bit. Then the receiver's own fader, sends and groups keep working on it, exactly as with a frozen track.
   [checked] `Exporter` can bounce before the fader (`ExportSettings::preFader`, `only`).
   A return or group track's sound is its output with everything fed in. `soundOf` = the track piece it was made from.
3. On a worker (`ai::Jobs`, as cloud.cpp): pieces, sounds and finished sounds not yet in `pieces/`, then the person file.
   Folder not there (NAS off, drive unplugged): the tab sign says "Not sent"; it goes at the next look.

**Look:** after Send, when the app comes to the front, at most every 30 s while somebody uses the app (120 s with the Energy
saver, `AppCore::energy()`); never in Live or while recording; no timer and no file watcher of its own (cpu-rules: costs nothing
idle). A look lists `people/` and reads only files whose size or time changed (`Keeper::Tag` rule), on the worker.

**Take in** (UI thread, when not recording, no gesture open; while playing it waits behind the sign "New from Ana", a click takes it now):
1. `timeMachine.add` kind `before`, label "Before Ana's changes" (once per take-in).
2. One `Tx` "From Ana": for each part where the holder's `rev` is After mine (turns), or that I chose with Take it: put the
   track value in place (my `solo` kept), its `auto` entries into `pauto*`; for `song` their meta plus my local keys.
   Sounds I lack come in with `addAudioAs`; an id that exists here with other content gets a new id, rewritten in the incoming
   track only.
3. **Order:** the `order` of whoever holds `song`; a track it does not list goes after the track that stands before it in its
   own holder's `order`. **Added track:** arrives as a part like any other. **Deleted track** (`drop`): removed in the same Tx;
   in offers mode it is an offer "Ana removed Bass". A send to a return that is gone, or a `grp` that is gone, is cleared in the
   track that names it and shown once: "Reverb is gone. Sends to it are off."
4. A different version I hold of a part that is not mine: it stays in the `before` version and goes out as an offer at my next Send.
5. Join: the newest version of every part across all files (apart ones: the holder's), saved as `<project.folder>/<Song>.421`.

**Offline:** all of it works: Send writes into the local folder, the sync program carries it later. A track taken offline can
lose to a higher `(n, id)` found later; then rule 4. Somebody away cannot answer an Ask: Take anyway is for that.

## 6. Finished sound and "only what we both have" [design]

- **Stand-in:** a track I do not hold whose plug-in is not found here (`Plugins::find`) or whose device type this app does not
  know plays its finished sound. The sound is stored in my song (`tog.sound`), and the engine's scene is built from a derived
  root in which that track has a one-clip `frz` (the song itself, its pieces and hashes are untouched). [checked] The
  root goes to `fm::scene::build` in `Song::sceneFrom` (`song/song.cpp`). The row's menu has "Play finished sound" to choose it by hand (saves CPU).
- A stand-in older than its track (`soundOf` differs, or the tempo changed since) shows "Sound is older". **Listen** on an
  offer: the same overlay with the offer's sound, until Stop. No song change, no undo step.
- **Have list:** `have.plugs` from the plug-in scan, `have.devices` = this build's device types. "Shared only" (window switch, kept
  in `tog`): the Browser and the plug-in menus show only what every Fortuan person of the song has. A row says who misses what: "Ben lacks Serum: hears finished sound".

## 7. What the user sees [design]

- **File > Work Together…** (`together.open`), under "Cloud…". Commands also: `together.send` "Send Changes", `together.ask`,
  `together.give`, `together.take`. File > Export > "Ableton Live Set…" (`file.exportAbleton`). Save As… gets a kind choice:
  "Fortuan Song", "Save for Live (.als)", "DAWproject" (`Host::saveFileDialog` gets a kinds list; Mac accessory pop-up, Windows
  filter). After `check_capitals.py --fix`.
- **Window "Together"**, one window, drawn on change only (a `rev` counter, as Time Machine):
  - Song not shared: "Your name" field, [Choose Folder…] ("Folder you both sync"), [Join…] (pick a "… Together" folder).
  - Top: people ("Ana, Ben, Live Set “Mix 3”"), mode as two segments "Take turns | Send and accept", [Send] with "3 not sent",
    switches "Shared only" and "Other programs" (part 3: writes the .als, DAWproject, Sounds and Notes at Send; on by default).
  - One row per part, "Song" (grey: "tempo, master, sections") first: colour, name, holder, one button: mine [Give…] (menu:
    names, "Anyone"); another's [Ask] (after asking: "Asked", menu "Take Anyway"); free [Take]; asked of me "Ben asks" [Give] [Not now].
  - "Offers": "Ben: Bass, notes changed" [Listen] [Take it] [Leave it]. What changed is said per track in one to three words
    from the differing keys: Notes (`clips`), Devices (`fx`, `inst`), Mix (`vol`, `pan`, `mute`, `sends`), Automation, New, Removed.
  - Bottom line: one sentence of state ("Still arriving: 2 sounds", "Folder not found").
- Track header: the holder's name as a small still chip when it is not me (turns mode); right click: Ask. Song tab: a sign
  like the cloud's, "Not sent" / "New from Ana". Notices: "Ana asks for Bass", "New from Ana: Bass, Drums". Wording: wording.md.

## 8. Other programs (part 3)

**Out, at Send** (when "Other programs" is on) and from Save As / Export at any time:
- `Sounds and Notes/<Name>/`: each track's finished sound as WAV with its level and pan applied (so the files add up to the
  mix before the master), `NN <Track>.mid` for note tracks, `Song.mid`, `Tempo.txt`.
- `<Song> from <Name>.dawproject`: `exportDawproject` "With Finished Sound", the stems from the same render.
- `<Song> from <Name>.als` (**Save for Live**), new `imports/als_write.*` fed by `imports/unbuild.*` (song to `foreign.h` `Project`,
  the reverse of `build.cpp`). Gzip of XML, written as **Live 11.0** so that Live 11 and 12 open it (Live 10 and older cannot).
  In it: tempo and time signature, tempo changes as the master's tempo envelope, locators from sections, audio and MIDI tracks,
  group tracks, name, colour, volume, pan, mute, arrangement clips, notes (velocity, muted), audio clips with file reference
  (relative, into `Sounds and Notes/`), start, loop off, gain, fades, warp on/off, warp markers and mode.
  A track without devices goes as itself. A track with an instrument or effects goes as two: "<Name>" = its finished sound
  as one unwarped audio clip, and "<Name> notes" (MIDI, no instrument) or "<Name> dry" (audio, switched off). Returns go as
  audio tracks with their sound. Left out and listed in the window after writing: devices, plug-ins, sends, automation other
  than tempo, launcher clips, effects on groups and master.
- **How the writer is made.** Live refuses a set when parts it expects are missing, so a small file like `tests/als_fixture.h`
  (enough for our reader) is not enough for Live. The writer builds the whole document in code: a function per block (LiveSet,
  track, mixer, sequencer, clip, master, pre-hear, transport, scenes), unique `Id`s and a `NextPointeeId` above all of them.
  The block lists come from what `als_read.cpp` knows, from reading public sets (not copied), and from DawVert's writer (GPL-3,
  compatible: a NOTICE.md line if code or tables are ported). **No Ableton file, template or sound goes into the repository.**
  If Live refuses generated sets: a skeleton taken at run time from an `.als` in the song's folder (the Live person's own save); nothing of Ableton in the repo, but Save for Live then needs such a file once.
- **[Live] cannot be checked here** (no Live on the build machines, docs/imports/README.md): that Live 11 and 12 open it at all,
  whether `Creator` may say Fortuan, the unwarped finished sound against a tempo change, colours, fades, group folding.
  `fortuan_native_als_write_test --out DIR` writes six probe sets (empty; notes; audio; warped audio; groups and levels; tempo
  change). **Gate, met in part (29 Dec): all six open in Live 13 beta, the only Live at hand; 11 and 12 are untried.** The result is written into
  docs/imports/README.md. The window after writing says which Live versions it was tried with.

**In: a Live person saves a set into the folder.** A look finds `.als` files (three folders deep, not under `Fortuan/`, not in
`wrote`). Each is read with `readForeign` + `build` on the worker and compared, track by track, with what was read from that
same file last time (kept in `<settings>/together.json`): that is "what changed". A file is a person named after it
("Live Set “Mix 3”"); the first time the window asks "Whose set is this?" for a name.
- Which track is which: our writer puts `fortuan:<trackId>` into the track's info text and remembers the Live track Id it wrote;
  the reader looks for the info text, then that Id, then the same name. [Live] whether Live keeps both on save. No match = a new track.
- Every changed track is an **offer**, in both modes (a Live person holds nothing). Take it on a linked track takes notes and clips (both sides notes,
  or audio from the same files), level, pan, mute, name; never devices. A new track comes in whole, by the import rules and grades. Tempo: one offer on "Song".
- No Listen for these offers (Live writes no finished sound); "Open Set" opens the `.als` as a song of its own. A WAV named
  `<Set name> <Track name>.wav` beside the set (Live's "export all individual tracks") is used for Listen. A `.dawproject` saved here: the same.

## 9. Room for later [design]

The helper plug-in would be one more person id that reads and writes the same `people/` and `pieces/`. Real time needs a live
channel beside the folder and keeps parts, `rev` and `say`. A WebDAV place instead of a folder: `Place` already hides the difference.

## 10. Tests

- `tests/together_test.cpp` (`fortuan_native_together_test`, pattern of cloud_test: several "computers" in one process, each
  with its own settings folder and song, one shared temp folder, files copied between them in chosen orders):
  holder table (take, give, ask, not now, seize, drop, two takes of a free part, equal `n`); `rev` orders; turns: guard refuses
  with the right sentence, undo of a step on a part given away is refused; take-in of changed, added, deleted, reordered tracks,
  groups, returns with sends, tempo and master through `song`, automation moving with its track; two tracks sharing one sound
  (stored once, id clash renamed); offers: take, leave, "kept his"; join from any single file.
- Folder damage: conflict-copy names, half a person file, a wrong or missing piece ("Still arriving", then it arrives), `seq`
  higher than remembered, folder gone and back, scrambled clocks (no rule may change).
- Fuzz: 1,000 rounds of random edits, Sends, holder moves and partial file copies between three people; at the end (all files
  everywhere, all offers taken) the songs have the same parts, and every piece ever sent is current, an offer, or in a `before` version.
- Part 2: stand-in when a plug-in is missing (scene has the one-clip `frz`, the saved song not); Listen changes no root; "Shared only" of three.
- Part 3: `tests/als_write_test.cpp`: write, read back with `als_read`, same `Project` (tracks, clips, notes, warp, tempo, level,
  pan, groups); XML well formed, ids unique; relative sound paths exist; the six probe sets. `daw_test`: stems from the shared
  render. Outside sets: a set changed with `als_fixture.h` gives the right offers and track links.
- Each window state: a headless picture test. No frame, no job while idle (as energy_test). `check_wording.py`, `check_capitals.py`.

## 11. Build order: three pull requests

**Part 1: turns in a folder** (about 1,900 lines + 800 of tests). Start, join, name, Send with finished sound, look, take in,
holders, guard, window, signs, offline. Useful alone: two Fortuan people with the same plug-ins work on one song.
- New: `native/app/together/folder.{h,cpp}` (layout, names, person file, pieces, sweep), `parts.{h,cpp}` (song to parts and
  back, holders, `rev`, order, the take-in plan; no files, no windows), `together.{h,cpp}` (Send, look, take in, guard, settings),
  `window.cpp`, `tests/together_test.cpp`.
- Changed: `native/model/store.h` (`allow`), `files/files.{h,cpp}` (`TrackRender`), `core/app_core.{h,cpp}` (owns `Together`,
  the same calls Cloud gets: saved, touched, shown, timeUp, pump, holdsQuit), `core/menu_bar.cpp`, `core/song_tabs.cpp` (sign),
  the track header in `arrange/` (chip), `CMakeLists.txt`, `docs/framework-map/map.json`, this file.

**Part 2: offers, stand-in, shared only** (about 1,100 + 500). Send and accept mode, Listen / Take it / Leave it, the stand-in
for missing plug-ins and devices, "Shared only". Useful alone: people with different plug-ins, and the second way of working.
- New: `together/sound.cpp` (overlay, Listen), `together/have.cpp`. Changed: `together/parts.cpp`, `together.cpp`, `window.cpp`,
  `song/engine.cpp` (derived root), the Browser's lists in `devices/` and the plug-in menus (one filter call), `plugins/plugins.h`.

**Part 3: other programs** (about 2,000 + 800; can split into 3a writer, 3b folder). Save for Live, the folder's `.als`, DAWproject and Sounds and Notes, a Live person's sets as offers. Gate in section 8.
- New: `imports/als_write.{h,cpp}`, `imports/unbuild.{h,cpp}`, `together/outside.cpp`, `tests/als_write_test.cpp`.
- Changed: `platform/platform.h` and the Mac and Windows save dialogs (kinds), `files/files.cpp` (`saveAs`), `core/menu_bar.cpp`,
  `rest/dawproject.cpp` (stems from a given render), `together/window.cpp`, `docs/imports/README.md`, `NOTICE.md` if DawVert is used.

## 12. Where the picks are not met as stated

1. Save for Live cannot be proven to open in Live from here: the gate, and maybe the run-time skeleton from a partner's set.
2. A Live person's change has no finished sound and no Listen (unless they export their tracks); what changed is said per
   track, not inside a device; their devices arrive by the import grades.
3. Holding without a server is on trust: races are settled the same on every computer and losing work becomes an offer.
4. Send is a button, not every save: finished sound takes seconds to minutes and stops playback.
5. With "Other programs" on, the folder holds each finished sound up to three times (FLAC, WAV, inside the DAWproject).
6. In send and accept, people can hold different versions until each has taken.

## 13. Built otherwise (part 1)

**Data.** `auto` also holds what else belongs to a track: launcher clips (`slots`), plug-in settings (`plugs`), what its sounds are
(`snd`), and entries of the song's lists it uses (`lib`: `casts`, `wtu`, `crxModels`). An `ask` keeps the word before it as `was`, so a
Give is not forgotten. Versions that lost stand in the person file as `offers` already (shown in part 2). A deleted track keeps its
`rev` there: others see which versions the deletion was about. `tog` is `{song, at}`, `at` = how often something was taken in: a
file that is older than the notes (crash, old backup) is seen by it, and others' parts are laid in again.

**Whose version counts.** Of the versions no other has seen: the one of whoever spoke last about the part, then one that came after
it, then the holder's. A song that lost its notes counts least. A part whose holder's file has not arrived is locked, not free.

**Guard.** Asked in `Store::commitTx`, undo and redo; about 25 µs in a song of 300 tracks, nothing in a song of one person.
What was just recorded always goes in, whoever has the track, and counts as changed here; no recording can start on another's track.
Deleting an own return may take the sends to it out of others' tracks. Clips on a Live page need `song`.

**Take in.** Laid under all undo steps, not a step of its own: Undo never brings back others' old work. The way back is the
`before` version; if Time Machine can't be written, nothing is taken in. It waits while the song plays, records, is Live, shows a
Live page, or a pointer is held; a click on the tab's sign takes it while playing. A person's file is also written after a take-in.
A deleted track that comes back brings the sends to it back. Only the order of tracks both have is compared.

**Send** looks and takes in first. Give with changes that are not sent asks "Send and give". Groups and returns have no finished sound yet.

**Files.** A piece nobody names goes 14 days after this computer first saw it so, and only when all person files can be read.
Somebody with a newer Fortuan, or in offers mode: nothing is sent or taken, "Update to go on".

**A copy.** Save As moves the tie to the new file. The old file, or a copy, goes on alone; "Use this file" in the window ties it again.

**Window.** Extra: "Leave…" (own tracks get free, the copy stays), "Look again", "Take in". The folder's name is shown; there is no "Show folder"
(hosts open web addresses only). Mode, "Shared only" and "Other programs" come with their parts. Plug-in base states (`plugs[key].b`) don't travel.

## 14. Built otherwise (part 2)

**Leave it** makes no new version. Each person keeps which versions they left (part key `left`): an offer shows while its version is
newer than, or apart from, mine and not among those. "Ana kept own version" is read from the other's list. So two people who leave
each other's versions don't answer each other for ever.

**Send and accept.** Nothing is locked and a look never changes the song; only Take it does. A deleted track is a part with a
`rev` and no piece, an offer like any other. The order of tracks goes with "Song". Take it replaces the track under the undo steps,
not as one: the way back is the `before` version. What I had before I took another one counts as left, so it isn't offered back.

**Turns.** A version that lost is offered to whoever has the track now. Take it makes it their own change, which goes with Send.

**Mode.** Each computer says what it wants with a number; the highest counts. Back to turns asks first: whoever spoke last about a
track has it, versions that differ wait as offers. A person with part 1 only gets "Update to go on" in send and accept.

**Stand-in.** No derived song with `frz`: the last step of `Song::sceneFrom` changes the track's node (`song/finished.cpp`), so the song
value, its file, undo, hashes and everything recorded out of the track never see it. Effects that are left out keep their place in
the list as a type no engine knows. Volume, pan, sends, Width and the Stage go on working. It plays for any track with something
missing, also one I have. Exports of the mix have it; Send makes no new sound of such a track, and Freeze and Bounce refuse, as
they would write it into the song. The copies lie in `<settings>/together/<sha256>`, not in the song (`tog.sound`): it plays
without the folder, and the song's file is not touched. Copies no song needs go.

**Play finished sound** (track menu, right click on a row in the window) is there when the sound was made of this very version, at this
tempo, and the track has no launcher clips. The first edit of it plays it live again; fader, pan, name and sends don't count as one. The
choice is kept on this computer. Keys played by hand are not heard on it. It never changes in Live or while recording.

**Sounds.** A part says the tempo its sound was made at (`tempo`). A change of only name, fader, pan or sends keeps the sound and renders
nothing. After another tempo, Send makes a sound again only for tracks somebody lacks something of.

**Shared only** is one filter in `dev::Catalog::groups()`, so the Browser, the menus and controllers all follow. It is kept on this
computer per song and is off in every other song. A person whose plug-ins were not looked for yet hides none.

**Left out.** Groups and returns have no finished sound: it holds everything fed into them, so each edit of any of their tracks
would make it old, and the tracks would have to be silenced while it plays. Their offers have no Listen.

## 15. Built otherwise (part 3)

**The probe sets are not tried in Live.** `docs/imports/README.md` has the table. The window that lists what stays behind says so
until `rest::liveNote()` is changed.

**Never over somebody's file.** Every file goes through `Drop` (`together/outside.h`): it is replaced only while it lies there exactly
as this computer wrote it (size and time, else its SHA-256). Else the next free name is taken, "Song from Ana 2.als". From the menus nothing
is ever replaced, also when the system's window asked: the next free name, and a notice says so.

**Which sets are ours.** The set's note holds a sum of the document, so any Fortuan sees that nobody saved it since, also before the
person file with `wrote` has arrived. An untouched DAWproject is known by its `Application`. Such sets are read once and kept
(the last 12, on this computer) as what a friend may have started from: a set is compared with the one it differs least from, so
what others sent since does not look like the friend's work.

**Finished sound.** The WAVs are made of the FLAC pieces of Send with level, pan, VCA and their lanes worked in by the engine's formulas
(`imports::applyLevel`), so other people's tracks are there too. Not in them: Width and Stage behind the devices, and the groups:
those keep their level in the set. Returns are rendered for this alone, only when something changed. A track whose sound was made at
another tempo is left out. Pieces are 24 bit, so a track that is louder than 0 dB before its fader is cut there; from the menus it is not.
The 6 dB of headroom 421Thalamus keeps before the Master is not in a set: the same song is 6 dB louder in Live, and can clip there
until the Master is turned down.

**Offers of sets** go to whoever may change the track (turns), and to everybody (send and accept). Take it is one undo step, after a
`before` version. Clips that are the same keep what a set cannot hold (glides, chance, edits, envelopes); a recording the song has is not
taken twice. A new track gets an id made of the set and its number, so two people who take it have one track, not two. When
somebody cut up a finished sound, that is offered as a new track. What was deleted in Live is not offered. An offer goes by itself when the song
has it already.

**Links.** Info text first. When no track of a set has one: the number and name it had when it left, then its name.

**Window.** A row for each set: "Whose set is this?", Open Set. "What they get…" lists what stayed behind with the last Send.
Nothing opens by itself at Send.
