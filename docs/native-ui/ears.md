# Fortuan Ears: what the app hears

Ilja, 31 Dec 2026: "teach our program framework to hear". Plan and targets: https://claude.ai/artifact/M7zPnV2mxT966uGj6bmy52

## Built (stage 1)
- `native/app/ai/ears.h`: one place that answers "what is this audio". Measured: loudness, peak, tone, width, key, sound words.
  With the sound search model (CLAP, `samples/sound_model.h`) also what it sounds like, style and feel, by comparing the audio
  with a list of words. Nothing is downloaded by it and nothing leaves the computer.
- `ai/skills_hear.cpp`: the assistant's "What do you hear?" and "Describe this track". The song is never changed.
- `tools/listening/scan.py`: measures a whole drive of audio, reads only, resumable. Every file gets `rights`: `mine` (may
  train), `study` (never train: other people's music and anything from Suno or ChatGPT), `ask` (not confirmed yet).

## Not built
- The words are not scored yet against judged clips: treat them as a first guess.
- Tempo and key are not yet scored against loops whose names say them.
- Audio files and clips on their own, the Browser, the Mixer and Cortex do not ask it yet.
- The taste network and a model that talks about music.

## Licences
CLAP `clap-htsat-unfused` is Apache 2.0 (already in NOTICE.md). No new library.

## The export tag

Exported WAV, FLAC and MP3 files carry `Fortuan 4:2:1` in their standard tag (WAV `LIST INFO ISFT`, FLAC Vorbis comment
`ENCODER`, MP3 ID3v2 `TSSE`; `files::kMadeBy`, `WriteOpts::madeBy`). It names the app that wrote the file. It does not say
who made the sounds in it: an export can hold imported AI audio, so the tag alone never makes a file trainable.

Checked on real files (31 Dec 2026): Suno MP3 holds a suno.com link in its tags; Suno WAV holds no tags (only the macOS
"downloaded from" note, which copying can lose); Cubase exports name Cubase, the last program that wrote them.
