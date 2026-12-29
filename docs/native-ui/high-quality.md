# High-quality files: render, dither, upsampling, detail

Ilja's request of 29 December 2026. Everything here is off unless picked, except the dither choice "Auto".

## High-quality render (Export)

`export.render` (1, 2, 4, 8) and `export.filter`. The engine renders the song at that many times the file's rate (never above 384 kHz) with every device's "clean" switch on (the song key `sq`, without saving it), then `al_hqsrc.h` brings it down to the file's rate before loudness, limiter and dither (`files.cpp`, `Exporter`). Off is the default: it takes longer, and synths, noise and reverbs can sound a little different at a higher rate.

## Dither and noise shaping

`export.dither`: auto (default), tpdf, shaped, strong, off. Auto shapes at 16 bit and below, flat TPDF at 24 bit, never for MP3. The shaping filters are our own, computed for the file's rate (`al_noiseshape.h`); no published coefficient tables are copied. Measured at 16 bit: gentle is 10 to 16 dB and strong 16 to 29 dB quieter than TPDF when weighted with the hearing threshold the design uses; on the independent ITU-468 weighting the gain at 44.1 and 48 kHz is only 4 to 5 dB. Do not promise the large numbers in the interface.

## Upsampling and detail for a finished file

Menu "Upsample or add detail to a file…" (also a button in the Export window): `files/improve.cpp`. The source file is never changed. Filters are the six presets of `al_hqsrc.h`; detail is `al_detail.h` (clarity, sharpen, new highs, inner detail, warmth; 100 % is the musical range, up to 300 % is for sound design). New highs are invented from what is below them, not recovered. Whole-number files are turned down if their peaks would clip.

The "extreme" filter has 65,536 taps per source sample: it reaches a million taps only at 16 times the rate.

## Live upsampling to the DAC

`audio.upsample` and `audio.upsampleFilter` in Settings > Audio, off by default. See the code comments in the device layer.

## Tests

`alhqsrccheck`, `alnoisecheck`, `aldetailcheck` (native/tests, run by native-ci.yml); the file and export paths in `app/tests/files_test.cpp`.

## Not done

A neural "AI detail" model. Candidates checked on 29 December 2026: Apollo (music restoration, 66 MB, CC BY-SA 4.0, no ONNX export yet), FlashSR by YatharthS (Apache-2.0, ONNX, 16 to 48 kHz only).
