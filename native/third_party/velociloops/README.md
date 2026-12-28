# VelociLoops

Reads REX loops: `.rx2`, `.rex` and `.rcy` (ReCycle). From https://github.com/kunitoki/VelociLoops, The Unlicense (public domain),
see `LICENSE`. `fft8g.h` is Takuya Ooura's FFT (free to use, copy, change and pass on), which only the library's own slice finder uses.

One change here: `kMaxTotalFrames` in `velociloops.cpp` is 10 minutes instead of an hour at 192 kHz, so that a damaged file cannot ask
for gigabytes of memory. It is compiled as a part of `native/app/loops/rex.cpp`, the only file that uses it.
