// fortuan-battery against a pretended chip that counts every step of the talk and refuses whatever is out of turn.
//   gcc -DPRETEND -Dmain=battery_main -o t programs/fortuan-battery.c test/battery_test.c && ./t
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#undef main
int battery_main(int, char**);
int system(const char* s) { (void)s; return 0; }
static int has = 1, value = 100, wrong, writes, stubborn, cmd, step, len, left, slow; static uint8_t key[4], out[8];
static void end(void) { cmd = 0; step = 0; left = 0; }
int ioperm(unsigned long a, unsigned long b, int c) { (void)c; return a != 0x300 || b != 0x20; }
void outb(uint8_t v, uint16_t port) {
  if (port == 0x304) { if (cmd) ++wrong; cmd = v; step = 0; return; }
  if (port != 0x300 || !cmd) { ++wrong; return; }
  if (step < 4) { key[step++] = v; return; }
  if (step == 4) {
    len = v; ++step; const int it = has && !memcmp(key, "BCLM", 4);
    if (cmd == 0x11) { if (!it) { ++wrong; end(); } return; }
    if (!it) { end(); return; }
    if (cmd == 0x13) { memcpy(out, "\1ui8 \xd4", 6); left = len; } else { out[0] = (uint8_t)value; left = len; }
    slow = 3; return;
  }
  if (cmd == 0x11) { ++writes; if (v != 80 && v != 100) ++wrong; if (!stubborn) value = v; end(); }
}
uint8_t inb(uint16_t port) {
  if (port == 0x304) return (uint8_t)((cmd ? 4 : 0) | (left && --slow < 0 ? 1 : 0));
  if (!left) { ++wrong; return 0; }
  const uint8_t v = out[len - left]; if (!--left) end();
  return v;
}
static int bad;
static void check(int ok, const char* what) { printf("%s %s\n", ok ? "ok   " : "FAIL ", what); bad |= !ok; }
static int run(const char* a) { char* v[] = {(char*)"x", (char*)a, NULL}; return battery_main(2, v); }
int main(void) {
  check(!run("on") && value == 80 && writes == 1 && !wrong, "on: 80");
  check(!run("on") && writes == 1, "again: nothing is written");
  check(!run("show") && writes == 1, "show only reads");
  check(!run("off") && value == 100 && writes == 2 && !wrong, "off: 100");
  stubborn = 1; check(run("on") && value == 100, "a chip that keeps its number: said"); stubborn = 0;
  has = 0; writes = 0; check(run("on") && !writes, "a chip without a limit: nothing is written"); has = 1;
  cmd = 0x10; step = 2; check(run("on") == 1 && value == 100, "half a talk of somebody else: nothing is written"); end();
  check(run("maybe") && !run("on") && value == 80 && writes <= 3, "and it works again");
  puts(bad ? "not good" : "all good"); return bad;
}
