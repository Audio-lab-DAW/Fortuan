// What an output of Fortuan OS plays, for the levels and the curve in the Outputs window: a short ring in a file, one for each
// card. The window makes the file while it is open and takes it away; the ALSA part in front of the output (fortuan-eq.c) finds
// it and writes what leaves it. film-sound.h is the same with another length, and holds the sound before the equalizer.
#pragma once
#include <stdint.h>
#ifdef __cplusplus   // the window (native/app/os/outputs.cpp): it reads with __atomic_load_n
#define OUT_ATOMIC(t) alignas(sizeof(t)) t
#else
#include <stdatomic.h>
#define OUT_ATOMIC(t) _Atomic t
#endif
#define OUT_FRAMES (1u << 15)   // about 0.7 s
#define OUT_MAGIC 0x314f4e46u   // "FNO1"
typedef struct {
  uint32_t magic;
  OUT_ATOMIC(uint32_t) rate;    // the writer's
  OUT_ATOMIC(uint64_t) owner;   // the stream that writes; 0 = nobody
  OUT_ATOMIC(uint64_t) at;      // frames written since the start
  int32_t s[OUT_FRAMES][2];
  OUT_ATOMIC(uint32_t) held;    // the limiter: how far it turned down since this was last set to 0, in hundredths of a dB
} out_ring;
