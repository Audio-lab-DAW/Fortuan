# Music and sound to picture

A film (MP4, MOV and what the system can read) in a song: its frames over the tracks, its picture in a window, and six steps from
the film to a finished mix in it. Code: `native/app/video/`. Tests: `video_test` (the whole way), `video_frames_test` (reading films).

## The one rule

**The film stays, the music moves.** Everything that belongs to the film is kept in seconds of the film: moments, sounds, cuts, the
mood line. A tempo change moves the bars under it and leaves the film alone. A track with `film: true` stays with the film too: its
clips and its automation keep their seconds (`Song::holdToFilm`, called by `setTempoMap` and `setBpm`). The command for it is
"Selected track stays with film" (Track > Stay with Film).

## The way through

`Steps` (steps.cpp) is a line of six tabs over the arrangement, each with its number, picture and count. Any step can be opened at any
time, a second click folds its tools away. A tick = done, a yellow dot = something in it waits.

| Step | What it does | Done when |
|---|---|---|
| Film | add, find the cuts, add its own sound on a track, let it start at the playhead | the film is there |
| Moments | marks what the music has to meet: Cut, Action, Title, Speech, Feeling, Silence. "Must land" or nice to have. M marks one while the film runs. Riser to here. Mood line | there is one |
| Tempo | the tempos whose beats fall on the moments, best first; under them how each moment lands, a click goes there; bend; straight; notes for the editor | every must is within 30 ms of a beat |
| Sounds | what the film asks for: Effects, Foley, Ambience, Speech, Music, a row for each; tracks for them; Room for speech | each is ticked |
| Level | Web -14, TV -23, TV US -24, Streaming -27 LUFS, Cinema = no target | no state |
| Export | the mix into a copy of the film; stems; cue sheet | no state |

Shown with View > Show > Film (`video.show`), File > Import > Film…, or a film dropped on the song. A song with a film shows it all.

## Tempo that fits

`fit.cpp`. `fitTempos` tries every tempo from low to high and gives each a mark: how close a beat (or a bar line, "Musts on bars")
is to every hit, musts far heavier than nice ones. `bendTempo` keeps the chosen tempo and changes it between two musts by at most 6 %,
so that each must falls on its beat exactly; what is further away is reported and left alone. The bends are ordinary tempo changes in
the tempo lane, one undo step.

## The picture, the ring and the strip

A ring on the picture fills in the two seconds before a moment (`Screen::ring`; menu "Ring before Moments"). The strip shows the film's
frames side by side and the film's own sound as a wave under them (`Film::wave`, 100 peaks a second, films up to 20 minutes).

## Takes A B C

Three pieces of music for one film (`song/track_versions.cpp`, buttons in the picture's title). A take has its own tempo, time
signature, sections, chords, clips and automation; the film and what belongs to it, the tracks and their devices are shared.
The waiting ones are kept in `S.takes`. A new take begins as a copy. Changing it is one undo step. Not while Live is on or a track is
frozen (`noTakes` says why).

## Room for speech

While `sc.room` is on (it is at first), everything marked as Speech in step Sounds takes 4 dB off every track that does not stay with the
film: 0.25 s down, 0.45 s back, gaps shorter than that are not filled. It is laid over the track's volume line when the engine's list is made
(`Song::speechRoom`), nothing is written into the automation. Cyan bands on the strip show where.

## Notes for the editor

When a must misses, `Scorer::editNotes` says by how many frames a cut would have to move for it to land. Copy puts them on the
clipboard, and the cue sheet has them too. Nothing in the film is changed.

## The practice film

`res/video/practice.mp4`, 16 seconds, drawn by `tools/native-app/make_practice_film.py`; the stone lands at 6.32 s. "Practice film" in
step Film and the tutorials "Music to a film" and "Speech, takes and export" (`lessons/film_steps.cpp`) use it. It is written into the
settings folder when it is first used.

## Reading a film

`frames.h` is the one door: `frames_mac.mm` (AVFoundation), `frames_win.cpp` (Media Foundation, opened by hand because Windows N has
none), `frames_linux.cpp` (the `ffmpeg` and `ffprobe` programs; without them a film cannot be opened, and it says so). The web has none.
`Film` (film.h) owns the threads: the picture at the playhead with frames ahead while it plays, small frames for the strip, cuts, sound.
Nothing runs on a timer: the playhead asks (`ArrangeScreen::onHead`), a thread wakes the window when a picture came, `Scorer::pump` takes it.
A frame that comes too late is left out, sound is never held up.

## The mix into the film

`mix_in.cpp` writes a new .mov: the picture's data and the time code are copied byte for byte, the old sound is left out and the mix
goes in as 24 bit 48 kHz. No codec is needed and the picture loses nothing. It takes MP4 and MOV; protected and fragmented files are
refused before anything is rendered (`canTakeMix`).

## A new cut

"New cut" reads another version of the film, finds its shots and looks for each old shot in the new one by two small pictures of it
(`matchShots`). Moments, sounds, the mood and clips on film tracks go to their new places in one undo step; clips of a shot that is
gone are muted, its moments go. The music stays: the Tempo step shows what still lands. The old film's own sound is muted, add the new
one. Both files have to be there.

## In the song

`S.video` (score.h): `path, name, at, dur, fps, tc, w, h, snd, lufs, cuts, moments, sounds, mood`. The film itself is not copied into
the song. When it is not at its path, the song's own folder is tried, then "Find film…".

## Not in it

Lists of the editor's program (EDL, AAF), humming a melody to the film, several films in one song, output to a video card.
