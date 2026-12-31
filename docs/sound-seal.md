# The Sound seal

Open a song on any computer and Fortuan says that it sounds exactly as saved, or names the device that differs and by how much.

## How it works
- After a save, when nothing plays for 20 seconds, 421Thalamus renders the song once in the background (one thread, low priority, gone at once when somebody presses Play). A fingerprint is taken at every point of the mixer: into a track's devices, after each device, after the fader, and the Master.
- One point is about 416 bytes (`native/dsp/al_seal.h`): 128 bits of hash (equal = the same sound, bit for bit), 32 random sums (their difference is the level of a null test, to about 1 dB, without either sound at hand), and power and hash in 32 parts of the song (where it begins).
- It is part `seal/song.seal` of the .421 file (`song/seal_part.cpp`). A save of a changed song leaves the old one out. A song that was only opened is never written to; a file over 200 MB gets its seal with the next save.
- A song sealed on another computer or by another version is rendered once after it is opened (`rest/seal.cpp`). What was compared is remembered in `sound-seals.txt` in the settings folder, which also holds this computer's sign: a random number, never its name.
- Words: "Sounds exactly as saved" (same bits), "Sounds as saved" (every difference more than 90 dB under its sound, or below -120 dBFS), else the first device that differs. Plug-ins are only named when you ask (Settings > Project > Check sound), because some play a little differently each time.

## The same sound on every computer
Differences found with it (31 Dec 2026), five songs with every effect and instrument:
- Vector Delay drew two random numbers inside one function call. Compilers may do that in either order: 5 dB under the sound, plainly another echo. Draw them one by one, first.
- Quasar and Dune decide things from numbers whose last digit comes from the system's own `sin`, `exp` and `pow`: 53 to 62 dB under. They use `al::smath` now (`native/dsp/al_same.h`), as do the shared filters, the FFT's tables and Black Hole.
- Dune also gave out its random numbers in the order `std::nth_element` leaves things, which is each standard library's own choice: 16 to 46 dB under on the Mac. Sort by index afterwards, and give every comparison a last word (`a < b`).

**Rule for a new device:** if a number decides something (which peak is strongest, where a particle goes, when a hit falls), take `al::smath::sin` and the rest, not `std::`. Where the number is only heard (a waveshaper per sample) `std::` is right: its last digit stays 130 dB under.

Measured on GitHub (31 Dec 2026), against Linux on Intel: Windows 104 dB or more under the sound, the Mac 99, Linux on ARM 97 (the convolution); 82 to 98 of 100 points are the same bits.

What still differs in the last digits, none of it audible: Accelerate's filters and convolution on the Mac, RustFFT (it picks AVX, SSE or NEON), the neural nets of Cortex and Synapse, and the system's own maths in per-sample code.

## Checking a change
    cmake --build build --target alseal
    python3 tools/native-lab/seal_songs.py songs
    build/alseal take songs/effects-1.json a.seal
    c++ -std=c++17 -O2 tools/native-lab/seal_compare.cpp native/third_party/fdlibm/ieee754.cc -o seal_compare
    ./seal_compare a.seal b.seal          # 0 the same bits, 1 nothing audible, 3 may be heard
`tools/native-lab/seal_nudge.c` is "another computer" on this one: it turns the last digits of the system's maths. Building alseal with `clang++ -stdlib=libc++` stands in for the Mac's standard library. `.github/workflows/seal.yml` compares Linux on Intel and ARM, Windows and the Mac. App test: `fortuan_native_seal_test`.
