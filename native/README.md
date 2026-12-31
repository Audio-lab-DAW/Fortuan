# native/ : Fortuan

The app: `app/` (what you see), `engine/` (421Thalamus, the sound), `model/` (the song), `instruments/`. How they fit together:
`docs/framework-map/`. The rest of this page is about the first tests of 2026 (task NM1), which are still here.

- `dsp/al_crush.h`: the Bitcrusher, ported from the worklet `al-crush` so that it gives the same bits.
- `common/coreaudio.*`: Core Audio (HAL) device list and a plain output stream.
- `alnative/`: test A, the command line program (`devices`, `play`, `crush`, `compare`).
- `host/plugin_api.h`: the plug-in interface of the future engine, with no format named in it.
- `host/vst3_format.cpp`, `host/scan.cpp`: VST3 behind that interface, and scanning in a child process.
- `host/cli.cpp`: test B, `alvst3 scan` and `alvst3 run`.
- `engine/`: `alengine` (task NB-N1, N2b), the helper that owns the audio output.
- `engine/core/`, `engine/alrender.cpp` (task NB-N3a): the engine core, ported devices bit for bit with the web engine; `alrender` renders offline. Checked by `tools/native-lab/make_ref_core.py` and `compare_core.py`, workflow `native-core.yml`.
- `testapp/`: test C, the small window app "AudioLab VST3 test".

Build (macOS or Linux; the Core Audio parts and the app are macOS only):

    git clone --depth 1 --branch v3.8.1_build_84 --recursive --shallow-submodules https://github.com/steinbergmedia/vst3sdk.git
    cmake -S native -B build -DVST3_SDK_ROOT=$PWD/vst3sdk
    cmake --build build --target alnative alvst3

The workflow `.github/workflows/native-lab.yml` (started by hand) builds and runs all of it on an Apple Silicon
runner; results go to the branch `native-lab-results`. The web engine's reference files and the scripts are in
`tools/native-lab/`.
