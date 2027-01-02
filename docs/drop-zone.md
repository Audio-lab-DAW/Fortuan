# Drop Zone: Google Drive and the server as working parts of Fortuan

Asked for by Ilja on 1 January 2027. Not a backup: a place the lanes work in.
Status: the Drive folders exist; nothing here is automated yet.

## Where
A folder "Fortuan Drop Zone" in the project's Google Drive (link, account and server address stay out of this repository).
Subfolders: 01 Inbox, 02 Listening Room, 03 Sound Check, 04 Sound Library, 05 Test Material, 06 Screen Recordings,
07 Crash Box, 08 Installers, 09 Tester Inbox, 10 Manual.

## Needs Ilja first
- Google Drive for desktop on the Mac mini, signed in, so the folder is a normal folder to lanes.
- rclone signed in on the European (Hetzner) server. A normal sign-in reaches the whole Drive: use an account with only Fortuan files.
Until then, build only what can be tested with a local folder standing in for the Drop Zone.

## Rules
- Everything runs by itself; every failure is clearly visible; nothing retries crashing in the background unnoticed.
- No tokens, passwords, addresses or personal data in the repository or logs.
- The server disk is small: fetch only what a job needs, then remove the local copy. Never delete originals in Drive.
- Do not share any folder (also not the Tester Inbox) and publish no download link until Ilja says who with.
- Private tester data does not go to the server.
- Heavy work on the Mac mini goes through the gate (CLAUDE.md).

## Build order: Drive
1. Inbox: pick up new sounds, screenshots and voice notes; mark each as handled.
2. Crash Box: crash log and broken project land here; a lane fixes the cause.
3. Listening Room: each new build exports test tracks here.
4. Installers: only builds that passed the checks.
5. Test Material: large projects and audio to stress 421Thalamus.
6. Sound Check: compare new exports with reference tracks (loudness, bass, highs); short report.
7. Screen Recordings: a short clip of each new feature.
8. Sound Library: sort and tag samples and presets.
9. Manual: docs/manual copied here when it changes.
10. Tester Inbox: collect friends' feedback and projects.

## Build order: server
1. Watchdog: warn when a lane stops or keeps crashing.
2. Morning report: one page: built, broken, needs Ilja's decision.
3. Phone previews: small MP3s from big WAV files.
4. Night tests: render test projects, flag changes in sound (check first that 421Thalamus renders on Linux without a screen).
5. Stress runs: play huge projects for hours to find crashes (same check).
6. Tester download page: newest version from one link (waits for Ilja's word on who gets it).
