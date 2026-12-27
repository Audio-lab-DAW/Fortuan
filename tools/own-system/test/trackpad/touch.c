// For trackpad_test.sh: one door to /dev/fortuan-touch, as a program that plays the trackpad would use it
//   touch tap <kind> <strength> <softness>     touch read     touch quiet (keeps the own clicks off until it is killed)     touch caps <keyboard>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
struct finger { uint16_t slot, x, y, pressure, size, spare; };
struct frame { uint64_t ns; uint32_t number; uint8_t fingers, clicked, motor, spare; struct finger finger[11]; uint32_t spare2; };
int main(int n, char** a) {
  if (n > 2 && !strcmp(a[1], "caps")) {
    const struct input_event e[2] = {{.type = EV_LED, .code = LED_CAPSL, .value = 1}, {.type = EV_SYN}};
    return write(open(a[2], O_RDWR), e, sizeof e) != sizeof e;
  }
  const int f = open("/dev/fortuan-touch", O_RDWR);
  if (f < 0) { perror("open"); return 1; }
  if (n > 4 && !strcmp(a[1], "tap")) { const uint8_t c[4] = {atoi(a[2]), atoi(a[3]), atoi(a[4]), 0}; if (write(f, c, 4) != 4) { perror("tap"); return 1; } }
  else if (n > 1 && !strcmp(a[1], "quiet")) { const uint8_t c[4] = {2, 0, 0, 0}; if (write(f, c, 4) != 4) return 1; puts("quiet"); fflush(stdout); pause(); }
  else for (struct pollfd p = {f, POLLIN, 0}; poll(&p, 1, 3000) > 0;) {
    struct frame q[4]; const ssize_t k = read(f, q, sizeof q);
    if (k <= 0 || k % sizeof(struct frame)) { perror("read"); return 1; }
    for (size_t i = 0; i < k / sizeof *q; i++) {
      printf("%u fingers, clicked %u, motor %u", q[i].fingers, q[i].clicked, q[i].motor);
      for (int j = 0; j < q[i].fingers; j++) printf(" | %u: %u %u pressure %u", q[i].finger[j].slot, q[i].finger[j].x, q[i].finger[j].y, q[i].finger[j].pressure);
      puts(""); fflush(stdout);
    }
  }
  return 0;
}
