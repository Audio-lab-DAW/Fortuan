// fortuan-battery on|off|show: the Mac's battery charges to 80 % only (Settings > System > Computer, "Battery care"; off as it comes).
// A Mac's own chip (SMC) keeps that number under the name BCLM, one byte, and stays with it by itself, also in macOS, until it is
// 100 again. Linux has no switch for it, so this speaks with the chip in the way the kernel's applesmc does: ports 0x300 and 0x304.
// Only the two numbers 80 and 100 are ever written, only to that name, only where the chip has it, and what it says is read back.
// applesmc must not talk at the same time: it is unloaded for that moment.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#ifdef PRETEND   // test/battery_test.c brings a chip of its own
uint8_t inb(uint16_t port); void outb(uint8_t v, uint16_t port); int ioperm(unsigned long a, unsigned long b, int c);
#else
#include <sys/io.h>
#endif
enum { DATA = 0x300, CMD = 0x304, READY = 1, CLOSED = 2, BUSY = 4, READ = 0x10, WRITE = 0x11, KIND = 0x13 };

static int until(uint8_t want, uint8_t mask) {   // 0: it came. At most about 0.1 s
  for (unsigned us = 8; us < 65536; us *= 2) { if ((inb(CMD) & mask) == want) return 0; usleep(us); }
  return -1;
}
static int byte(uint8_t v) { if (until(0, CLOSED) || until(BUSY, BUSY)) return -1; outb(v, DATA); return 0; }
static int command(uint8_t c) { if (until(0, CLOSED)) return -1; outb(c, CMD); return 0; }
static int sane(void) { return until(0, BUSY) && (command(READ) || until(0, BUSY)) ? -1 : 0; }   // the end of what somebody else left half done
static int begin(uint8_t c, const char* key, uint8_t n) {
  if (sane() || command(c)) return -1;
  for (int i = 0; i < 4; ++i) if (byte((uint8_t)key[i])) return -1;
  return byte(n);
}
static int ask(uint8_t c, const char* key, uint8_t* out, uint8_t n) {
  if (begin(c, key, n)) return -1;
  for (int i = 0; i < n; ++i) { if (until(READY | BUSY, READY | BUSY)) return -1; out[i] = inb(DATA); }
  for (int i = 0; i < 16; ++i) { usleep(8); if (!(inb(CMD) & READY)) break; (void)inb(DATA); }
  return until(0, BUSY);
}
static int limit(void) {   // -1: this chip has none, or does not answer
  uint8_t k[6], v;
  if (ask(KIND, "BCLM", k, 6) || k[0] != 1 || memcmp(k + 1, "ui8 ", 4) || ask(READ, "BCLM", &v, 1)) return -1;
  return v;
}
static int put(uint8_t v) { return begin(WRITE, "BCLM", 1) || byte(v) ? -1 : until(0, BUSY); }
#ifndef PRETEND
static int apple(void) {
  char v[64] = ""; FILE* f = fopen("/sys/class/dmi/id/sys_vendor", "r");
  if (f) { if (!fgets(v, sizeof v, f)) *v = 0; fclose(f); }
  return !strncmp(v, "Apple", 5) && !access("/sys/devices/platform/applesmc.768", F_OK);
}
#else
static int apple(void) { return 1; }
#endif

int main(int argc, char** argv) {
  const char* what = argc > 1 ? argv[1] : "";
  const int on = !strcmp(what, "on"), show = !strcmp(what, "show");
  if (!on && !show && strcmp(what, "off")) { fprintf(stderr, "fortuan-battery on|off|show\n"); return 1; }
  if (!apple()) { printf("Only a MacBook's battery can do that\n"); return 1; }
  if (system("modprobe -r applesmc 2>/dev/null") != 0) { printf("Something else speaks with the battery now\n"); return 1; }
  int now = -1, bad = 1;
  if (!ioperm(DATA, 0x20, 1)) {
    now = limit();
    const int want = on ? 80 : 100;
    if (now >= 0) bad = !show && now != want && (put((uint8_t)want) || (now = limit()) != want);
    ioperm(DATA, 0x20, 0);
  }
  if (system("modprobe applesmc 2>/dev/null") != 0) fprintf(stderr, "applesmc did not come back\n");
  if (now < 0) printf("This battery does not take a limit\n"); else if (bad) printf("The battery did not take it\n"); else if (show) printf("%d\n", now);
  return bad;
}
