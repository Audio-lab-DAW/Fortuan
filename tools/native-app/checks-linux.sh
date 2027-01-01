# The Linux checks of .github/workflows/native-ui.yml, run side by side by run_checks.py. A new check is a line in its
# group, or a new group: '=== name'. Run from the repository's top folder after building into build/.
=== [first] Arrangement (stage 6) - Fractals with its vocals, drawn, played on the test clock, zoomed, muted
cmake --build build --target almodel
python3 tools/native-app/make_fractals_421.py build/engine-lab/almodel nui-out/Fractals.421
build/fortuan_native_arrange_test --out nui-out/arrange --song nui-out/Fractals.421 | tee arrange.txt
{ echo "### Linux arrangement"; echo; echo '```'; tail -2 arrange.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== A CLAP plug-in computes on our own threads
python3 tools/native-lab/clap_pool_check.py build/engine-lab/alengine "build/CLAP/Fortuan Test.clap"
=== App icon files
python3 tools/native-app/check_icon.py
=== No new literal colours (a colour comes from the theme)
python3 tools/native-app/check_colours.py
=== Headless checks (widget gallery script, dirty areas, idle = no frames, screenshots vs golden)
build/fortuan_native_headless --out nui-out --golden native/app/tests/golden | tee out.txt
{ echo "### Linux headless"; echo; echo '```'; cat nui-out/checks.txt; cat nui-out/summary.json; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== App frame checks (Settings, palette, start screen, updater, Time Machine, crash guard, session restore)
build/fortuan_native_frame_test --out nui-out/frame | tee frame.txt
{ echo "### Linux app frame"; echo; echo '```'; tail -3 frame.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Window tab (task WCN) - every command's window has its name, gear and X in the corner, and they work
build/fortuan_native_wintab_test --out nui-out/wintab | tee wintab.txt
{ echo "### Linux window tabs"; echo; echo '```'; tail -3 wintab.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== [alone] Press again to close - the button, key or menu entry that opened a window closes it
build/fortuan_native_again_test --out nui-out/again
=== Glass windows - their switches in Settings, the song shows through, nothing is painted while nothing changes
build/fortuan_native_glass_test --out nui-out/glass | tee glass.txt
{ echo "### Linux glass windows"; echo; echo '```'; tail -3 glass.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== The window's own buttons in the tabs' row, where the window opens
build/fortuan_native_windowtop_test --out nui-out/windowtop
=== Text on one line in every control, 50 % to 200 % interface size (task CTX)
build/fortuan_native_layout_test --out nui-out/layout | tee layout.txt
{ echo "### Linux text layout"; echo; echo '```'; tail -3 layout.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Updates (task IAU) - the manifest script, then an update from the zip to the swapped files with real processes
build/fortuan_native_update_test --out nui-out/update | tee update.txt
V=$(head -n1 native/app/res/daw-version.txt | tr -d '[:space:]')
python3 tools/native-app/make_manifest.py --version "$V" --build "$GITHUB_RUN_NUMBER" --base "https://github.com/$GITHUB_REPOSITORY/releases/download/check" \
  --mac nui-out/update/package.zip --win nui-out/update/package.zip --notes native/app/res/update-notes.txt --out nui-out/manifest.json
python3 tools/native-app/check_notes.py --manifest nui-out/manifest.json
python3 tools/native-app/test_keep_older.py | tee -a update.txt
{ echo "### Linux updates"; echo; echo '```'; tail -5 update.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Settings rows and small frame windows (task NGP)
build/fortuan_native_settings_test --out nui-out/settings | tee settings.txt
{ echo "### Linux settings"; echo; echo '```'; tail -3 settings.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== [alone] Energy saver (what it switches, the battery, the leaf, the playhead between two pictures)
build/fortuan_native_energy_test --out nui-out/energy | tee energy.txt
{ echo "### Linux energy saver"; echo; echo '```'; tail -3 energy.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== HDR light (nothing changes where nothing shines, lit things pass white, Windows gets the system's white)
build/fortuan_native_hdr_test
=== Whole pixels - the song scrolls by them, icons are fitted to them
build/fortuan_native_pixel_test --out nui-out/pixel
=== Labs - their sound, their clock, the folder they keep in step through (docs/native-ui/labs.md)
build/fortuan_native_labs_test
=== Screens - recognised, the size that fits each, lines of one real thickness
build/fortuan_native_screens_test --out nui-out/screens
=== Mixer (stage 8) - strips, Master, meters, fader/pan/send/width/height drags, effects, Level meters view
build/fortuan_native_mixer_test --out nui-out/mixer --song nui-out/Fractals.421 | tee mixer.txt
build/fortuan_native_mixer_test --only engine --out nui-out/mixer-engine --song nui-out/Fractals.421
build/fortuan_native_loud_test --out nui-out/loud --song nui-out/Fractals.421
build/fortuan_native_bar_test --out nui-out/bar --song nui-out/Fractals.421
build/fortuan_native_move_test --out nui-out/move
build/fortuan_native_metro_test --out nui-out/metro --song nui-out/Fractals.421   # the metronome's menu and tap tempo (24 Dec)
{ echo "### Linux Mixer"; echo; echo '```'; tail -2 mixer.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Light of lit buttons (task LGT) - Mute and Solo on tracks and in the Mixer, none on the transport
build/fortuan_native_light_test --out nui-out/light --song nui-out/Fractals.421 | tee light.txt
{ echo "### Linux light"; echo; echo '```'; tail -4 light.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Themes (every theme over the main window, the Mixer and the note editor)
set -o pipefail
build/fortuan_native_theme_test --out nui-out/themes --song tools/test-songs/Fractals_remake.audiolab | tail -14
=== Piano roll (stage 10) - note operations, then drawing, editing, quantize and keys on Fractals
build/fortuan_native_pianoroll_test --out nui-out/pianoroll --song nui-out/Fractals.421 | tee pianoroll.txt
{ echo "### Linux piano roll"; echo; echo '```'; tail -2 pianoroll.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Analysis and AI (stage 15) - stems with stand-in models, listening, mix check, generate, sing, assistant
build/fortuan_native_ai_test --out nui-out/ai --song nui-out/Fractals.421 | tee ai.txt
{ echo "### Linux analysis and AI"; echo; echo '```'; tail -2 ai.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Fractals through the linked 421Thalamus (null device)
build/fortuan_native_play_test nui-out/Fractals.421 2 | tee play.txt
build/fortuan_native_play_test --reductions
build/fortuan_native_play_test --stop nui-out/Fractals.421
build/fortuan_native_play_test --pads nui-out/Fractals.421
build/fortuan_native_play_test --pads new
build/fortuan_native_song_maker_test
build/fortuan_native_play_test --dials nui-out/Fractals.421
grep -q '"audioClips":10' play.txt || { echo "::error title=play test::the vocals did not reach the engine"; exit 1; }
build/fortuan_native_edits_test nui-out/Fractals.421 > edits.txt || { cat edits.txt; echo "::error title=edits test::an edit while playing loads the whole song again"; exit 1; }
{ echo "### Linux 421Thalamus in-process"; echo; echo '```'; cut -c1-600 play.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Plug-ins (stage 13) - scan list, device panel, Remote Controls, editor frame; a real VST3 through the linked engine
build/fortuan_native_plugins_test --out nui-out/plugins | tee plugins.txt
build/fortuan_native_plug_pics_test --out nui-out/plug-pics
build/fortuan_native_plug_presets_test --out nui-out/plug-presets
build/fortuan_native_play_test --plugins build/VST3/Release | tee plugins-e2e.txt
build/fortuan_native_play_test --plugins build/CLAP | tee plugins-clap.txt
build/fortuan_native_play_test --plugins build/LV2 | tee plugins-lv2.txt
build/fortuan_native_play_test --plugin-lanes build/CLAP | tee plugins-lanes.txt
# kept apart: the same sound, a killed process, back again; and the recordings that stand in
mkdir -p strict && cp -rL build/VST3/Release/al-strict-synth.vst3 strict/
# what a plug-in is told: time signature, bar, loop
mkdir -p both && cp -rL build/VST3/Release/al-strict-synth.vst3 build/CLAP/*.clap both/ && python3 tools/native-lab/nb_plugtime_check.py build/engine-lab/alengine both | tee plugtime.txt
# every finger's bend, pressure and slide in a plug-in
python3 tools/native-lab/mpe_plug_check.py build/engine-lab/alengine both | tee mpe-plug.txt
build/fortuan_native_play_test --plugins-apart "$PWD/strict" | tee plugins-apart.txt
build/fortuan_native_standby_test --out nui-out/standby --plugins "$PWD/strict" | tee standby.txt
build/fortuan_native_standby_test --out nui-out/standby --again | tee -a standby.txt
{ echo "### Linux plug-ins"; echo; echo '```'; tail -1 plugins.txt; cat plugins-e2e.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== ARA (task ARA) - the app's ARA host and the linked engine with Celemony's test plug-in, which checks every call of the host
export ARA_SDK_COMMIT=a2b1aac1d1d5c4eed387db85a9c0cdb7d460254c
git clone --quiet https://github.com/Celemony/ARA_SDK.git "$RUNNER_TEMP/ARA_SDK"
git -C "$RUNNER_TEMP/ARA_SDK" checkout --quiet "$ARA_SDK_COMMIT" && git -C "$RUNNER_TEMP/ARA_SDK" submodule update --quiet --init --recursive --depth 1
cmake -S "$RUNNER_TEMP/ARA_SDK/ARA_Examples" -B build-ara -DCMAKE_BUILD_TYPE=Release -DARA_VST3_SDK_DIR="$RUNNER_TEMP/vst3sdk" -DARA_SETUP_DEBUGGING=OFF > cmake-ara.txt 2>&1 || { tail -40 cmake-ara.txt; exit 1; }
cmake --build build-ara --target ARATestPlugInVST3 -j 4 > build-ara.txt 2>&1 || { tail -40 build-ara.txt; exit 1; }
mkdir -p ara-vst/ARATestPlugIn.vst3/Contents/x86_64-linux
cp "$(find build-ara -name ARATestPlugIn.vst3 -type f | head -1)" ara-vst/ARATestPlugIn.vst3/Contents/x86_64-linux/ARATestPlugIn.so
# two runs, as the app is closed and started again: edit and save, then open and find the plug-in as it was left
build/fortuan_native_play_test --ara "$PWD/ara-vst" 2> ara-1.err | tee ara-e2e.txt || { tail -20 ara-1.err; echo "::error title=ARA::the app's ARA path failed"; exit 1; }
build/fortuan_native_play_test --ara-again "$PWD/ara-vst" 2> ara-2.err | tee -a ara-e2e.txt || { tail -20 ara-2.err; echo "::error title=ARA::the saved ARA edits did not come back"; exit 1; }
if grep -q ARA_ASSERT ara-1.err ara-2.err; then grep -h -A2 ARA_ASSERT ara-1.err ara-2.err | head -20; echo "::error title=ARA::the test plug-in found a call against ARA's rules"; exit 1; fi
{ echo "### Linux ARA"; echo; echo '```'; cut -c1-200 ara-e2e.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Files, export, recording (stage 16) - codecs, loudness, Export window, stems, Save As, 421Thalamus render
set -o pipefail
build/fortuan_native_files_test --out nui-out/files --engine | tee files.txt
build/fortuan_native_sound_test --out nui-out/sound | tee sound.txt
build/fortuan_native_stage_safe_test --out nui-out/stage-safe | tee stage-safe.txt
build/fortuan_native_sound_test --out nui-out/sound-bt --bluetooth 1 | tee sound-bt.txt
{ echo "### Linux files and export"; echo; echo '```'; grep -v '^ok' files.txt; tail -1 files.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Controller checks (MIDI hub, MIDI learn, Push 1 byte for byte, Push window)
set -o pipefail
build/fortuan_native_ctl_test --out nui-out/ctl | tee ctl.txt
{ echo "### Linux controllers"; echo; echo '```'; tail -3 ctl.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== A phone as a controller (its way in, what a finger does, the mouse that walks over)
set -o pipefail
build/fortuan_native_phone_test --out nui-out/phone | tee phone.txt
=== Device panels and browser drawer (every device of the catalog, stage 9)
build/fortuan_native_devices_test --out nui-out/devices --ids docs/ids-devices.txt | tee devices.txt
{ echo "### Linux devices"; echo; echo '```'; tail -3 devices.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== [alone] Benchmark B1 on the test clock (Light, Normal, Heavy; steps shortened)
build/fortuan_native_bench_test --out nui-out/bench --size all --scale 0.05 | tee bench.txt
{ echo "### Linux benchmark B1 (test clock)"; echo; echo '```'; grep -E '^(ok|FAIL|PASS)' bench.txt | tail -12; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== [alone] After Stop - what still falls and scrolls moves as smoothly as while the song plays (421Thalamus, wall clock)
build/fortuan_native_fluid_test --out nui-out/fluid --hz 60 | tee fluid.txt
{ echo "### Linux after Stop"; echo; echo '```'; grep -E '^(ok|FAIL|PASS)' fluid.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Spectrum view and repair devices of audio clips (task NGP spectral)
build/fortuan_native_spectral_test --out nui-out/spectral | tee spectral.txt
{ echo "### Linux spectral"; echo; echo '```'; tail -3 spectral.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Capture and Chord Match (task NGP midiwin)
build/fortuan_native_midiwin_test --out nui-out/midiwin | tee midiwin.txt
{ echo "### Linux Capture and Chord Match"; echo; echo '```'; tail -2 midiwin.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Quick moves (held tool keys, one clip alone, chop, paint copies, zoom box, scrubbing) with 421Thalamus
set -o pipefail
build/fortuan_native_quick_test --out nui-out/quick --engine | tee quick.txt
{ echo "### Linux quick moves"; echo; echo '```'; grep -v '^ok' quick.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Tracks that hold notes and audio
set -o pipefail
build/fortuan_native_mixed_test --out nui-out/mixed | tee mixed.txt
{ echo "### Linux notes and audio on one track"; echo; echo '```'; grep -v '^ok' mixed.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== More mouse tools, their settings page, the pictures of mice and keyboards
set -o pipefail
build/fortuan_native_mouse_test --out nui-out/mouse | tee mouse.txt
{ echo "### Linux mouse tools"; echo; echo '```'; grep -v '^ok' mouse.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Tool Picker, its shapes, the gesture, the second picker
set -o pipefail
build/fortuan_native_picker_test --out nui-out/picker | tee picker.txt
{ echo "### Linux tool picker"; echo; echo '```'; grep -v '^ok' picker.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Setup of a new app, its questions, Set up again
set -o pipefail
build/fortuan_native_setup_test --out nui-out/setup | tee setup.txt
{ echo "### Linux setup"; echo; echo '```'; grep -v '^ok' setup.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Macro devices, how they talk, their settings page
set -o pipefail
build/fortuan_native_decks_test --out nui-out/decks | tee decks.txt
build/fortuan_native_touchbar_test --out nui-out/touchbar | tee touchbar.txt
build/fortuan_native_os_test --out nui-out/os | tee os.txt   # Fortuan OS: files, drives, sharing
build/fortuan_native_desks_test --out nui-out/desks | tee desks.txt   # Fortuan OS: desktops that slide
{ echo "### Linux macro devices"; echo; echo '```'; grep -v '^ok' decks.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== The clip's right-click menu, entry by entry, with 421Thalamus
set -o pipefail
build/fortuan_native_clip_menu_test --out nui-out/clip-menu --engine | tee clip-menu.txt
build/fortuan_native_groove_test --out nui-out/groove --engine | tee groove.txt
build/fortuan_native_loops_test --out nui-out/loops --engine | tee loops.txt
build/fortuan_native_smart_loop_test --out nui-out/smart-loop | tee smart-loop.txt
build/fortuan_native_video_frames_test --out nui-out/video-frames | tee video-frames.txt   # music to picture; without ffmpeg only the sums
build/fortuan_native_video_test --out nui-out/video --engine | tee video.txt
{ echo "### Linux clip menu"; echo; echo '```'; tail -4 clip-menu.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Audio clip devices (task NGP clipfx - render pipeline, gain line, Clip FX, slices, Strip silence, Bounce)
build/fortuan_native_clipfx_test --out nui-out/clipfx | tee clipfx.txt
{ echo "### Linux clip devices"; echo; echo '```'; tail -4 clipfx.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Samples + Where it clipped (sample library, listening, Find similar, Fits this song, clip log; task NGP)
build/fortuan_native_samples_test --out nui-out/samples | tee samples.txt
{ echo "### Linux samples"; echo; echo '```'; grep -E 'ms per|checks' samples.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Preview voice, Chord Match live notes, new audio saved in the song (task NGP2; 421Thalamus linked)
set -o pipefail
build/fortuan_native_ngp2_test --out nui-out/ngp2 --engine | tee ngp2.txt
{ echo "### Linux NGP2"; echo; echo '```'; grep -v '^ok' ngp2.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Tempo changes, time signatures, skipped part (task RST-A)
set -o pipefail
build/fortuan_native_tempo_test --out nui-out/tempo | tee tempo.txt
build/fortuan_native_trackmenu_test --out nui-out/trackmenu | tee trackmenu.txt
build/fortuan_native_headers_test --out nui-out/headers | tee headers.txt
build/fortuan_native_clips_test --out nui-out/clips
build/fortuan_native_early_test --out nui-out/early | tee early.txt
build/fortuan_native_overview_test --out nui-out/overview --song nui-out/Fractals.421
build/fortuan_native_map_test --out nui-out/map --song nui-out/Fractals.421
build/fortuan_native_limiter_test
build/fortuan_native_limiter_app_test --out nui-out/limiter-app --engine
build/fortuan_native_copies_test --out nui-out/copies --engine
build/fortuan_native_even_test --out nui-out/even
=== Names full of special characters in every window (half a character ends the app on the Mac), random clicks
build/fortuan_native_names_test --out nui-out/names | tail -30
build/fortuan_native_monkey_test --out nui-out/monkey --song nui-out/Fractals.421 --steps 400 2> /dev/null
=== Missing commands from the parity list (task NGP3)
set -o pipefail
build/fortuan_native_ngp3_test --out nui-out/ngp3 | tee ngp3.txt
{ echo "### Linux NGP3"; echo; echo '```'; grep -v '^ok' ngp3.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Live with parts - the song model, the commands, and the app with 421Thalamus against the song written out
build/fortuan_native_parts_test --out nui-out/parts
build/fortuan_native_parts_test --out nui-out/parts-tempo --engine tempo
=== Recording in Live - a new song of what was played against what was heard, layers of notes and sound
build/fortuan_native_play_style_test
build/fortuan_native_liverec_test --out nui-out/liverec
build/fortuan_native_liverec_test --out nui-out/liverec-layers --engine layers
build/fortuan_native_liverec_test --out nui-out/liverec-split --engine split
build/fortuan_native_liverec_test --out nui-out/liverec-stage --engine stage
=== Song time, sections, markers, scenes as a song (task W1-C)
set -o pipefail
build/fortuan_native_arrtime_test --out nui-out/arrtime | tee arrtime.txt
{ echo "### Linux song time"; echo; echo '```'; grep -v '^ok' arrtime.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== A mix of its own for a section (data, saving, the screen)
set -o pipefail
build/fortuan_native_section_mix_test --out nui-out/section-mix | tee section-mix.txt
{ echo "### Linux section mixes"; echo; echo '```'; grep -v '^ok ' section-mix.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Lessons (four lessons, live checks, Do it for me; task NGP4)
set -o pipefail
build/fortuan_native_lessons_test --out nui-out/lessons | tee lessons.txt
{ echo "### Linux lessons"; echo; echo '```'; grep -v '^ok' lessons.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Feedback (the window beside ?, what it sends, a server that is not there)
set -o pipefail
build/fortuan_native_feedback_test --out nui-out/feedback | tee feedback.txt
{ echo "### Linux feedback"; echo; echo '```'; grep -v '^ok' feedback.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== [alone] Crash reports (a small program that really crashes, and what is known afterwards)
set -o pipefail
build/fortuan_native_crash_test --out nui-out/crash | tee crash.txt
build/fortuan_native_use_log_test --bench
python3 tools/use-log/test_use.py
{ echo "### Linux crash reports"; echo; echo '```'; grep -v '^ok' crash.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Cloud (songs between two computers, a made-up server, the own server's program)
set -o pipefail
python3 tools/own-server/test_server.py
build/fortuan_native_cloud_test --out nui-out/cloud | tee cloud.txt
{ echo "### Linux cloud"; echo; echo '```'; grep -v '^ok' cloud.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Together (one song, several people, one shared folder)
set -o pipefail
build/fortuan_native_together_test --out nui-out/together | tee together.txt
{ echo "### Linux together"; echo; echo '```'; grep -v '^ok' together.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Tips (every tip played on the real arrangement, with its proof)
set -o pipefail
build/fortuan_native_tips_test --out nui-out/tips | tee tips.txt
{ echo "### Linux tips"; echo; echo '```'; grep -v '^ok' tips.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Workshop (own keys, macros as one undo step, My toolbar, commands file; task NGP5)
set -o pipefail
build/fortuan_native_workshop_test --out nui-out/workshop | tee workshop.txt
{ echo "### Linux workshop"; echo; echo '```'; grep -v '^ok' workshop.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Keys and palette (one key per job, palette finds everything, docs/commands.md; task W1-F)
set -o pipefail
build/fortuan_native_ease_test --out nui-out/ease --commands nui-out/commands.md | tee ease.txt
{ echo "### Linux keys and palette"; echo; echo '```'; grep -v '^ok' ease.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
diff -q docs/commands.md nui-out/commands.md || echo "::warning title=docs/commands.md is old::make it again: fortuan_native_ease_test --out DIR --commands docs/commands.md"
=== The shortcuts of other DAWs (every key of every set)
set -o pipefail
build/fortuan_native_keysets_test --out nui-out/keysets | tee keysets.txt
{ echo "### Linux shortcuts of other DAWs"; echo; echo '```'; grep -v '^ok' keysets.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Last parity commands (device A/B, renders, nudge, linked clips, note chance, automation range; task NGP7)
set -o pipefail
build/fortuan_native_vocals_test --out nui-out/vocals
build/fortuan_native_vocal_window_test --out nui-out/vocal-window
build/fortuan_native_singer_test --out nui-out/singer
build/fortuan_native_singer_dl_test --out nui-out/singer-dl
build/fortuan_native_ngp7_test --out nui-out/ngp7 | tee ngp7.txt
{ echo "### Linux last commands"; echo; echo '```'; grep -v '^ok' ngp7.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Racks, Pitch tool, MIDI clock, computer sound (engine and app; task NGP8)
set -o pipefail
build/fortuan_native_ngp8_test --out nui-out/ngp8 --engine | tee ngp8.txt
{ echo "### Linux racks, pitch, sync, computer sound"; echo; echo '```'; grep -v '^ok' ngp8.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Ableton Link in the app (tempo, Play and Stop with others)
set -o pipefail
build/fortuan_native_link_test --out nui-out/link | tee link.txt
{ echo "### Linux Ableton Link"; echo; echo '```'; grep -v '^ok' link.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Mix check windows and fair compare (engine and app)
set -o pipefail
build/fortuan_native_mix_test --out nui-out/mix --engine | tee mix.txt
{ echo "### Linux mix check"; echo; echo '```'; grep -v '^ok' mix.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== The assistant's listening skills (mix check, balance, EQ room, mastering, mono, vocals, fix-it list)
set -o pipefail
build/fortuan_native_listen_test --out nui-out/listen | tee listen.txt
{ echo "### Linux assistant listening skills"; echo; echo '```'; grep '^FAIL\|checks' listen.txt || true; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Rebuild Song from Audio (tracks add up to the file, sample for sample)
set -o pipefail
build/fortuan_native_rebuild_test --out nui-out/rebuild | tee rebuild.txt
{ echo "### Linux rebuild song"; echo; echo '```'; grep '^FAIL\|checks\|score\|differ' rebuild.txt || true; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Lanes and modulators for every knob (dials, Touch and Latch; exports through the engine)
set -o pipefail
build/fortuan_native_knobs_test --out nui-out/knobs --engine | tee knobs.txt
{ echo "### Linux knobs"; echo; echo '```'; grep -v '^ok' knobs.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Split stereo pan (header, Mixer, Focus and strip; exports through the engine)
set -o pipefail
build/fortuan_native_split_pan_test --out nui-out/split-pan | tee split-pan.txt
build/fortuan_native_split_pan_test --out nui-out/split-pan-engine --engine | tee -a split-pan.txt
{ echo "### Linux split stereo pan"; echo; echo '```'; grep -v '^ok' split-pan.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== The channel panel beside the devices
set -o pipefail
build/fortuan_native_channel_panel_test --out nui-out/channel-panel | tee channel-panel.txt
{ echo "### Linux channel panel"; echo; echo '```'; grep -v '^ok' channel-panel.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Device extras in the whole app (own presets, track effects on / off, effect menus)
set -o pipefail
build/fortuan_native_extras_test --out nui-out/extras | tee extras.txt
build/fortuan_native_extras_test --out nui-out/extras-engine --engine 3 | tee -a extras.txt
{ echo "### Linux device extras"; echo; echo '```'; grep -v '^ok' extras.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== The Browser (all presets, favourites, colour tags, samples)
set -o pipefail
build/fortuan_native_browser_test --out nui-out/browser | tee browser.txt
build/fortuan_native_browser_test --out nui-out/browser-engine --engine | tee -a browser.txt
build/fortuan_native_browser_test --out nui-out/browser-orbit --theme orbit | tee -a browser.txt
{ echo "### Linux Browser"; echo; echo '```'; grep -v '^ok' browser.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Groups of devices and the user's library
set -o pipefail
build/fortuan_native_groups_test --out nui-out/groups | tee groups.txt
{ echo "### Linux device groups"; echo; echo '```'; grep -v '^ok' groups.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== The Browser's Files tab (folders, sounds onto tracks, tracks out of another song)
set -o pipefail
build/fortuan_native_places_test --out nui-out/places | tee places.txt
build/fortuan_native_places_test --out nui-out/places-orbit --theme orbit | tee -a places.txt
{ echo "### Linux Files tab"; echo; echo '```'; grep -v '^ok' places.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Projects of other programs (an Ableton Live Set opened as a song, DAWproject in and out)
set -o pipefail
build/fortuan_native_imports_test --out nui-out/imports | tee imports.txt
build/fortuan_native_daw_test --out nui-out/daw | tee -a imports.txt
build/fortuan_native_als_write_test --out nui-out/als | tee -a imports.txt
{ echo "### Linux projects of other programs"; echo; echo '```'; grep -v '^ok' imports.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== The Browser's Stash tab (clips out of the song and back)
set -o pipefail
build/fortuan_native_stash_test --out nui-out/stash | tee stash.txt
build/fortuan_native_stash_test --out nui-out/stash-orbit --theme orbit | tee -a stash.txt
build/fortuan_native_live_screen_test --out nui-out/live-screen | tee live-screen.txt
build/fortuan_native_live_screen_test --out nui-out/live-screen-orbit --theme orbit | tee -a live-screen.txt
build/fortuan_native_saved_songs_test --out nui-out/saved-songs | tee saved-songs.txt
build/fortuan_native_set_list_test --out nui-out/set-list | tee set-list.txt
build/fortuan_native_set_list_test --out nui-out/set-list-orbit --theme orbit | tee -a set-list.txt
build/fortuan_native_set_list_test --out nui-out/set-list-sound --engine 1 | tee -a set-list.txt
build/fortuan_native_room_test --out nui-out/room | tee room.txt
build/fortuan_native_live_stage_test --out nui-out/live-stage | tee live-stage.txt
build/fortuan_native_live_stage_test --out nui-out/live-stage-orbit --theme orbit | tee -a live-stage.txt
build/fortuan_native_live_stage_test --out nui-out/live-stage-sound --engine 1 | tee -a live-stage.txt
build/fortuan_native_live_mix_test --out nui-out/live-mix | tee -a live-stage.txt
build/fortuan_native_live_mix_test --out nui-out/live-mix-sound --engine 1 | tee -a live-stage.txt
{ echo "### Linux Stash tab"; echo; echo '```'; grep -v '^ok' stash.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
{ echo "### Linux Live on the screen"; echo; echo '```'; grep -v '^ok' live-screen.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
{ echo "### Linux Live's Stage window"; echo; echo '```'; grep -v '^ok' live-stage.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
{ echo "### Linux Set list"; echo; echo '```'; grep -v '^ok' set-list.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== The Browser's Splice tab (with a stand-in for Splice)
set -o pipefail
build/fortuan_native_splice_test --out nui-out/splice | tee splice.txt
{ echo "### Linux Splice tab"; echo; echo '```'; grep -v '^ok' splice.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Similar sounds (swap a pad, a kit, a preset, a sample or a clip for one that sounds alike)
set -o pipefail
build/fortuan_native_similar_test --out nui-out/similar | tee similar.txt
{ echo "### Linux similar sounds"; echo; echo '```'; grep -v '^ok' similar.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
grep -q "prints are old" similar.txt && echo "::warning title=similar/prints.json is old::make it again: fortuan_native_similar_test --out DIR --prints native/app/similar/prints.json" || true
=== Typed search by sound (mel levels, word pieces, side file, ranking, the search with a stand-in model)
build/fortuan_native_sound_search_test --out nui-out/sound-search | tee sound-search.txt
{ echo "### Linux typed search by sound"; echo; echo '```'; grep -v '^ok' sound-search.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Merged devices (mode switch, lanes and links go along)
set -o pipefail
build/fortuan_native_family_test --out nui-out/family | tee family.txt
{ echo "### Linux merged devices"; echo; echo '```'; grep -v '^ok' family.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
build/fortuan_native_echo_test --out nui-out/echo | tee echo.txt
{ echo "### Linux Echo"; echo; echo '```'; grep -v '^ok' echo.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Automation by hand (pencil, dots, bends, trim, shapes, clip envelopes)
set -o pipefail
build/fortuan_native_lanes_test --out nui-out/lanes | tee lanes.txt
build/fortuan_native_autoed_test --out nui-out/autoed | tee autoed.txt
build/fortuan_native_trim_test --out nui-out/trim | tee trim.txt
{ echo "### Linux automation by hand"; echo; echo '```'; grep -v '^ok' lanes.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Marquee (drawing, handles, lasso, tooltip)
set -o pipefail
build/fortuan_native_marquee_test --out nui-out/marquee | tee marquee.txt
{ echo "### Linux marquee"; echo; echo '```'; grep -v '^ok' marquee.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
=== Instrument pictures and presets (every grab point in the whole app, every preset heard)
set -o pipefail
for k in 0 1 2 3; do build/fortuan_native_inst_pics_test --out nui-out/inst-pics-$k --part $k/4 > inst-pics-$k.txt & p[$k]=$!; done
r=0; for k in 0 1 2 3; do wait ${p[$k]} || r=1; cat inst-pics-$k.txt; done
build/fortuan_native_grid_test --out nui-out/grid | tee grid.txt || r=1
build/fortuan_native_electrum_test --out nui-out/electrum | tee electrum.txt || r=1
build/fortuan_native_inst_windows_test --out nui-out/inst-windows | tee inst-windows.txt || r=1
build/fortuan_native_cast_test --out nui-out/casts | tee casts.txt || r=1  # Ballistic's casts
build/fortuan_native_cast_app_test --out nui-out/casts-app | tee casts-app.txt || r=1  # and in the whole app
build/fortuan_native_train_test --out nui-out/train | tee train.txt || r=1  # Cortex's Train page
for k in 0 1 2; do build/fortuan_native_inst_moves_test --out nui-out/inst-moves-$k --part $k/3 > inst-moves-$k.txt & p[$k]=$!; done
for k in 0 1 2; do wait ${p[$k]} || r=1; cat inst-moves-$k.txt; done
{ echo "### Linux instrument pictures and presets"; echo; echo '```'; cat inst-pics-?.txt grid.txt electrum.txt inst-windows.txt casts.txt casts-app.txt train.txt inst-moves-?.txt; echo '```'; } >> "$GITHUB_STEP_SUMMARY"
exit $r
