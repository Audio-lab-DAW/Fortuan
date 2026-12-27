// What an output of Fortuan OS plays, for a film of the screen: a ring in a file. fortuan-shot makes the file and takes it away;
// the ALSA part in front of every output (fortuan-eq.c) finds it and writes what the song sounds like before the equalizer.
#pragma once
#include <stdatomic.h>
#include <stdint.h>
#define FILM_FRAMES (1u << 18)   // about 5 s
#define FILM_MAGIC 0x31464e46u   // "FNF1"
typedef struct {
  uint32_t magic;
  _Atomic uint32_t rate;    // the writer's
  _Atomic uint64_t owner;   // one output writes, the first that came; 0 = nobody
  _Atomic uint64_t at;      // frames written since the start
  int32_t s[FILM_FRAMES][2];
} film_ring;
static inline const char *film_file(char *b, unsigned n, const char *dir) {
  unsigned i = 0; const char *t = "/fortuan.film";
  if (!dir) dir = "/run/user/1000";
  while (*dir && i + 16 < n) b[i++] = *dir++;
  while (*t && i + 1 < n) b[i++] = *t++;
  b[i] = 0; return b;
}
