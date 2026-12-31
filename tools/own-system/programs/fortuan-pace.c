// fortuan-pace: how fast the computer runs. Full speed from the first touch, note or played bar on, and while anything works
// hard; a while after all of that has ended the processor and the graphics chip may slow down, so that a song that only
// stands on the screen makes no heat. Never while Fortuan plays or records. No programs are started, nothing is polled that can be waited for.
//   says "busy"          Fortuan plays or records (native/app/bench/heat.h writes /run/fortuan/pace.d/say)
//   says "busy live"     Live is on: also PACE=quiet has the normal limit then
//   says "test <a> <b>"  the heat test holds one setting: a = processor full|even|rest, b = graphics auto|core|low
// While "test" stands there, /run/fortuan/heat is written once a second: sums since the start and the readings now.
//   PACE=full in data/settings.env: always full speed (but the heat test still tries the others), and the firmware's own heat limits stay.
//   PACE=quiet: the same as without it, but the processor may take less power and chooses its own speed, also while playing; never while Live is on. A change: restart fortuan-pace.service.
//   /run/fortuan/pace.d/sound   the number of Fortuan's sound thread (native/common/alsa.cpp): "the sound's own core" below
#define _GNU_SOURCE
#include <alsa/asoundlib.h>
#include <fcntl.h>
#include <glob.h>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define SAY "/run/fortuan/pace.d"
enum { kTestEnds = 180 };   // seconds: a test nobody ended is over after this
static const double kWorks = 0.5, kQuiet = 0.35;   // cores in use: above the first it goes to full speed, under the second it may rest

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static long long num(const char* at) { FILE* f = fopen(at, "r"); long long v = -1; if (f) { if (fscanf(f, "%lld", &v) != 1) v = -1; fclose(f); } return v; }
static int word(const char* at, char* to, int n) {
  FILE* f = fopen(at, "r"); *to = 0;
  if (f) { if (!fgets(to, n, f)) *to = 0; fclose(f); }
  to[strcspn(to, "\n")] = 0;
  return *to != 0;
}
static void put(const char* pattern, const char* text) {   // into every file that fits; one that is not there or says no is passed over
  glob_t g;
  if (glob(pattern, 0, NULL, &g) == 0)
    for (size_t i = 0; i < g.gl_pathc; i++) { const int fd = open(g.gl_pathv[i], O_WRONLY | O_TRUNC | O_CLOEXEC); if (fd >= 0) { if (write(fd, text, strlen(text)) < 0) {} close(fd); } }
  globfree(&g);
}
static long long most(const char* pattern) {
  glob_t g; long long b = -1;
  if (glob(pattern, 0, NULL, &g) == 0) for (size_t i = 0; i < g.gl_pathc; i++) { const long long v = num(g.gl_pathv[i]); if (v > b) b = v; }
  globfree(&g);
  return b;
}
static long long sum(const char* pattern) {
  glob_t g; long long s = 0;
  if (glob(pattern, 0, NULL, &g) == 0) for (size_t i = 0; i < g.gl_pathc; i++) { const long long v = num(g.gl_pathv[i]); if (v > 0) s += v; }
  globfree(&g);
  return s;
}

// ---- the two speeds
#define CPU "/sys/devices/system/cpu/cpu*/cpufreq/"
#define GPU "/sys/class/drm/card[0-9]*/device/"
static char cpuNow[8] = "", gpuNow[8] = "";
static void processor(const char* how) {
  if (!strcmp(how, cpuNow)) return;
  snprintf(cpuNow, sizeof cpuNow, "%s", how);
  if (!strcmp(how, "full")) { put(CPU "scaling_governor", "performance"); return; }
  put(CPU "scaling_governor", "powersave");   // Intel's: the chip chooses, and still goes to its top speed when there is work
  put(CPU "energy_performance_preference", !strcmp(how, "even") ? "balance_performance" : "balance_power");
}
static void graphics(const char* how) {   // "core": only the chip's own clock goes down, the memory's stays (changing that one can make a screen blink)
  if (!strcmp(how, gpuNow)) return;
  snprintf(gpuNow, sizeof gpuNow, "%s", how);
  put(GPU "power_dpm_force_performance_level", !strcmp(how, "core") ? "manual" : how);
  if (!strcmp(how, "core")) put(GPU "pp_dpm_sclk", "0");
}
// The MacBook's firmware lets a 45 W processor take 100 W for as long as it likes. "normal": what the chip is made for, and
// a quarter more for short work. "quiet": 25 W and 35 W of its 45, so that the fans have less to do. "firmware": as it came.
// Never above what the firmware had set; that is kept in /run/fortuan/pace.was for a later start of this program.
static void heatLimit(const char* how) {
  static char last[12] = "";
  glob_t g;
  if (!strcmp(how, last) || glob("/sys/class/powercap/intel-rapl*:0", 0, NULL, &g)) return;
  snprintf(last, sizeof last, "%s", how);
  mkdir("/run/fortuan/pace.was", 0755);
  for (size_t i = 0; i < g.gl_pathc; i++) {
    char at[300], name[40], kept[300]; long long made = -1;
    snprintf(at, sizeof at, "%s/name", g.gl_pathv[i]);
    if (!word(at, name, sizeof name) || strncmp(name, "package", 7)) continue;
    snprintf(at, sizeof at, "%s/constraint_0_max_power_uw", g.gl_pathv[i]); made = num(at);
    if (made < 10000000) continue;   // the chip does not say
    for (int c = 0; c < 2; c++) {
      snprintf(at, sizeof at, "%s/constraint_%d_name", g.gl_pathv[i], c);
      if (!word(at, name, sizeof name)) continue;
      const int lng = !strcmp(name, "long_term");
      if (!lng && strcmp(name, "short_term")) continue;
      snprintf(at, sizeof at, "%s/constraint_%d_power_limit_uw", g.gl_pathv[i], c);
      snprintf(kept, sizeof kept, "/run/fortuan/pace.was/%s-%d", strrchr(g.gl_pathv[i], '/') + 1, c);
      const long long was = num(at);
      long long first = num(kept);
      if (was <= 0) continue;
      if (first <= 0) { FILE* f = fopen(kept, "w"); if (!f) continue; fprintf(f, "%lld\n", was); fclose(f); first = was; }
      long long to = !strcmp(how, "firmware") ? first : !strcmp(how, "quiet") ? (lng ? made * 5 / 9 : made * 7 / 9) : lng ? made : made * 5 / 4;
      if (to > first) to = first;
      if (was == to) continue;
      char t[32]; snprintf(t, sizeof t, "%lld", to); put(at, t);
      printf("processor, %s: %lld W, was %lld W\n", name, num(at) / 1000000, was / 1000000);
    }
  }
  globfree(&g);
}

// ---- the sound's own core
// A core that sleeps deeply needs up to a millisecond to wake (Intel's own numbers for this chip), and the sound card's
// interrupt lands on any core. With the lane on, the last core sleeps only lightly while the computer is in use, the sound
// cards' and USB's interrupts and Fortuan's sound thread go there, and all other interrupts go elsewhere. Fortuan's helpers
// may still use it; the sound thread goes before them.
// Whether that helps is measured on this very computer, not believed: the first time something plays for a while, a thread that
// lives as the sound thread does at a buffer of 32 is woken every 0.67 ms, in turns without and with the lane. The lane stays
// only if nothing came later with it. Kept in data/sound-lane, once for every version of the system. LANE=on|off in settings.env decides without it.
enum { kLight = 20, kTurn = 15, kTurns = 4, kLate = 333 };   // microseconds a wake from sleep may take; seconds a turn; turns; microseconds: half of 32 samples
#define KEPT "/run/fortuan/disk/data/sound-lane"
static cpu_set_t laneCpus, allCpus; static int laneFirst = -1, laneNow, laneTid; static char laneOthers[256];
static void laneFind(void) {
  const char* t = getenv("LANE_CPUS");   // for the test: which ones it would be
  char list[64] = "", at[120]; int cores = 0;
  CPU_ZERO(&allCpus); CPU_ZERO(&laneCpus);
  const int n = (int)sysconf(_SC_NPROCESSORS_CONF);
  for (int i = 0; i < n && i < CPU_SETSIZE; i++) {
    snprintf(at, sizeof at, "/sys/devices/system/cpu/cpu%d/topology/thread_siblings_list", i);
    char s[64]; if (!word(at, s, sizeof s)) continue;   // switched off
    CPU_SET(i, &allCpus);
    if (atoi(s) == i) { cores++; snprintf(list, sizeof list, "%s", s); }
  }
  if (t) snprintf(list, sizeof list, "%s", t); else if (cores < 4) return;   // too few to give one a second job
  for (char* p = list; *p;) {   // "3,7" or "6-7"
    char* e; const long a = strtol(p, &e, 10); long b = a;
    if (e == p) return;
    if (*e == '-') b = strtol(e + 1, &e, 10);
    for (long k = a; k <= b && k < CPU_SETSIZE; k++) CPU_SET((int)k, &laneCpus);
    p = *e == ',' ? e + 1 : e; if (*e && *e != ',') return;
  }
  size_t o = 0;
  for (int i = 0; i < CPU_SETSIZE; i++) {
    if (CPU_ISSET(i, &laneCpus)) { if (laneFirst < 0) laneFirst = i; }
    else if (CPU_ISSET(i, &allCpus) && o < sizeof laneOthers - 8) o += (size_t)snprintf(laneOthers + o, sizeof laneOthers - o, "%s%d", o ? "," : "", i);
  }
  if (!o) laneFirst = -1;
}
static void laneIrqs(int on) {
  char line[2048], first[16], all[272]; snprintf(first, sizeof first, "%d", laneFirst); snprintf(all, sizeof all, "%s,%d", laneOthers, laneFirst);
  FILE* f = fopen("/proc/interrupts", "r");
  if (!f) return;
  while (fgets(line, sizeof line, f)) {
    char* e; const long irq = strtol(line, &e, 10);
    if (*e != ':' || e == line) continue;
    const int sound = strstr(e, "xhci") || strstr(e, "snd");
    char at[64]; snprintf(at, sizeof at, "/proc/irq/%ld/smp_affinity_list", irq);   // some belong to one core for good and say no
    put(at, on ? (sound ? first : laneOthers) : all);
  }
  fclose(f);
}
static int isSound(int tid) { char at[64], n[32]; snprintf(at, sizeof at, "/proc/%d/comm", tid); return tid > 0 && word(at, n, sizeof n) && !strcmp(n, "fortuan-sound"); }
static void laneThread(void) {   // the thread may have changed since: a new start, another card
  static int had; char s[32]; word(SAY "/sound", s, sizeof s); const int t = atoi(s); laneTid = isSound(t) ? t : 0;
  if (had && had != laneTid && isSound(had)) sched_setaffinity(had, sizeof allCpus, &allCpus);
  had = laneTid;
  if (laneTid) sched_setaffinity(laneTid, sizeof laneCpus, laneNow ? &laneCpus : &allCpus);
}
static void lane(int on) {
  if (laneFirst < 0 || on == laneNow) return;
  laneNow = on;
  for (int i = 0; i < CPU_SETSIZE; i++) if (CPU_ISSET(i, &laneCpus)) {
    char at[96], v[12]; snprintf(at, sizeof at, "/sys/devices/system/cpu/cpu%d/power/pm_qos_resume_latency_us", i); snprintf(v, sizeof v, "%d", on ? kLight : 0); put(at, v);   // 0: as deep as it likes
  }
  laneIrqs(on); laneThread();
}
// the measuring: woken every 0.67 ms, how late was it?
static atomic_int mGo; static _Atomic long mWorst, mLate, mWakes; static pthread_t mThread;
static void* measureWakes(void* x) {
  (void)x;
  const struct sched_param sp = {.sched_priority = 75};
  if (pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp)) return NULL;   // no real time: nothing counted, nothing kept
  struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
  while (atomic_load(&mGo)) {
    t.tv_nsec += 666667; if (t.tv_nsec >= 1000000000) { t.tv_nsec -= 1000000000; t.tv_sec++; }
    clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL);
    struct timespec n; clock_gettime(CLOCK_MONOTONIC, &n);
    const long us = (n.tv_sec - t.tv_sec) * 1000000 + (n.tv_nsec - t.tv_nsec) / 1000;
    mWakes++; if (us > mWorst) mWorst = us;
    if (us > kLate) { mLate++; if (us > 2000) t = n; }
  }
  return NULL;
}
static void measureOn(int go) {
  if (go == atomic_load(&mGo)) return;
  atomic_store(&mGo, go);
  if (go) { mWorst = mLate = mWakes = 0; if (pthread_create(&mThread, NULL, measureWakes, NULL)) { atomic_store(&mGo, 0); return; } pthread_setaffinity_np(mThread, sizeof laneCpus, laneNow ? &laneCpus : &allCpus); }
  else pthread_join(mThread, NULL);
}
static int laneKept = -1;   // -1: not measured yet
static const char* version(void) { static char v[64]; if (!*v && word("/etc/fortuan-system/version", v, sizeof v)) v[strcspn(v, " ")] = 0; return *v ? v : "-"; }
static void laneRead(void) {
  const char* s = getenv("LANE"); char k[200], how[8] = "", of[64] = "";
  if (s && (!strcmp(s, "on") || !strcmp(s, "off"))) { laneKept = !strcmp(s, "on"); return; }
  if (word(KEPT, k, sizeof k) && sscanf(k, "%7s %63s", how, of) == 2 && !strcmp(of, version())) laneKept = !strcmp(how, "on");
}
static void laneStep(double t, int inUse, int playing) {   // once a second
  static double since = -1, turnAt; static int turn = -1; static long worst[2], late[2], wakes[2];
  const char* f = getenv("LANE_TURN"); const double len = f ? atof(f) : kTurn;
  if (laneFirst < 0) return;
  laneThread();
  if (laneKept >= 0) { lane(laneKept && inUse); return; }
  if (!playing || !laneTid) { if (turn >= 0) { measureOn(0); lane(0); turn = -1; } since = -1; return; }   // it stopped: another time, from the start
  if (since < 0) since = t;
  if (turn < 0) { if (t - since < len) return; memset(worst, 0, sizeof worst); memset(late, 0, sizeof late); memset(wakes, 0, sizeof wakes); turn = 0; turnAt = t; lane(0); measureOn(1); return; }
  if (t - turnAt < len) return;
  const int w = turn & 1; measureOn(0);
  if (mWorst > worst[w]) worst[w] = mWorst;
  late[w] += mLate; wakes[w] += mWakes;
  if (++turn < kTurns) { turnAt = t; lane(turn & 1); measureOn(1); return; }
  turn = -1; since = -1;
  if (!wakes[0] || !wakes[1]) { laneKept = 0; lane(0); return; }
  laneKept = late[1] <= late[0] && worst[1] < worst[0]; lane(laneKept);
  printf("the sound's own core: %s. Latest waking without it %ld us (%ld over %d), with it %ld us (%ld over)\n", laneKept ? "on" : "off", worst[0], late[0], kLate, worst[1], late[1]);
  FILE* o = fopen(KEPT ".new", "w");
  if (o) { fprintf(o, "%s %s %ld %ld %ld %ld\n", laneKept ? "on" : "off", version(), worst[0], late[0], worst[1], late[1]); fclose(o); rename(KEPT ".new", KEPT); }
}

// ---- is it used? Keys, the trackpad, the Touch Bar; notes and knobs of any controller. It only listens
static snd_seq_t* seq; static int port;
static void listenTo(int client, int p) {
  snd_seq_client_info_t* ci; snd_seq_port_info_t* pi;
  snd_seq_client_info_alloca(&ci); snd_seq_port_info_alloca(&pi);
  if (client == SND_SEQ_CLIENT_SYSTEM || snd_seq_get_any_client_info(seq, client, ci) < 0 || snd_seq_client_info_get_type(ci) != SND_SEQ_KERNEL_CLIENT) return;
  if (snd_seq_get_any_port_info(seq, client, p, pi) < 0) return;
  const unsigned need = SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ;
  if ((snd_seq_port_info_get_capability(pi) & need) == need) snd_seq_connect_from(seq, port, client, p);
}
static void openControllers(void) {
  if (snd_seq_open(&seq, "hw", SND_SEQ_OPEN_DUPLEX, SND_SEQ_NONBLOCK) < 0) { seq = NULL; return; }
  snd_seq_set_client_name(seq, "fortuan-pace");
  port = snd_seq_create_simple_port(seq, "in", SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_NO_EXPORT, SND_SEQ_PORT_TYPE_APPLICATION);
  snd_seq_connect_from(seq, port, SND_SEQ_CLIENT_SYSTEM, SND_SEQ_PORT_SYSTEM_ANNOUNCE);
  snd_seq_client_info_t* ci; snd_seq_port_info_t* pi;
  snd_seq_client_info_alloca(&ci); snd_seq_port_info_alloca(&pi);
  snd_seq_client_info_set_client(ci, -1);
  while (snd_seq_query_next_client(seq, ci) >= 0) {
    snd_seq_port_info_set_client(pi, snd_seq_client_info_get_client(ci)); snd_seq_port_info_set_port(pi, -1);
    while (snd_seq_query_next_port(seq, pi) >= 0) listenTo(snd_seq_port_info_get_client(pi), snd_seq_port_info_get_port(pi));
  }
}
static int controllers(void) {   // 1: something was played or turned
  snd_seq_event_t* e; int used = 0;
  while (snd_seq_event_input(seq, &e) >= 0 && e)
    switch (e->type) {
      case SND_SEQ_EVENT_PORT_START: listenTo(e->data.addr.client, e->data.addr.port); break;
      case SND_SEQ_EVENT_CLOCK: case SND_SEQ_EVENT_SENSING: case SND_SEQ_EVENT_PORT_EXIT: case SND_SEQ_EVENT_CLIENT_START: case SND_SEQ_EVENT_CLIENT_EXIT:
      case SND_SEQ_EVENT_PORT_SUBSCRIBED: case SND_SEQ_EVENT_PORT_UNSUBSCRIBED: break;   // the clock and "I am here" are no use
      default: used = 1;
    }
  return used;
}
enum { kInputs = 32 };
static int inputs[kInputs], nInputs;
static void openInputs(void) {
  for (int i = 0; i < nInputs; i++) close(inputs[i]);
  nInputs = 0;
  glob_t g;
  if (glob("/dev/input/event*", 0, NULL, &g) == 0)
    for (size_t i = 0; i < g.gl_pathc && nInputs < kInputs; i++) { const int fd = open(g.gl_pathv[i], O_RDONLY | O_NONBLOCK | O_CLOEXEC); if (fd >= 0) inputs[nInputs++] = fd; }
  globfree(&g);
}
// What was written: 1 the word (also the same one again, which keeps a heat test going), 2 only another file, the sound thread's number
static int notes(int fd) {
  char b[4096] __attribute__((aligned(__alignof__(struct inotify_event)))); int any = 0; ssize_t n;
  while ((n = read(fd, b, sizeof b)) > 0)
    for (char* at = b; at < b + n;) { const struct inotify_event* e = (const struct inotify_event*)at; any |= !e->len || !strcmp(e->name, "say") ? 1 : 2; at += sizeof *e + e->len; }
  return any;
}
static int drain(int fd) { char b[4096]; int any = 0; while (read(fd, b, sizeof b) > 0) any = 1; return any; }

// ---- how many cores worked since it was asked last
static double worked(void) {
  static long long busy0 = -1; static double t0;
  long long u, n, s, idle, io, irq, soft; const double t = now();
  FILE* f = fopen("/proc/stat", "r");
  if (!f) return 0;
  const int got = fscanf(f, "cpu %lld %lld %lld %lld %lld %lld %lld", &u, &n, &s, &idle, &io, &irq, &soft); fclose(f);
  if (got != 7) return 0;
  const long long busy = u + n + s + irq + soft;
  const double w = busy0 < 0 || t <= t0 ? 0 : (busy - busy0) / (double)sysconf(_SC_CLK_TCK) / (t - t0);
  busy0 = busy; t0 = t;
  return w;
}

// ---- the readings for the heat test
static void measure(double cores) {
  static double t0 = -1, secs, gpuJ, busySum, mhzSum, gpuMhzSum, coreSum, batJ; static long long uj0 = -1, uj; static int n;
  const double t = now(), dt = t0 < 0 ? 0 : t - t0; t0 = t;
  if (dt > 5) uj0 = -1;   // there was a pause: nothing is known about it
  long long e = -1, wrap = 0; char at[300], name[40]; glob_t g;
  if (glob("/sys/class/powercap/intel-rapl:0", 0, NULL, &g) == 0) { e = num("/sys/class/powercap/intel-rapl:0/energy_uj"); wrap = num("/sys/class/powercap/intel-rapl:0/max_energy_range_uj"); }
  globfree(&g);
  if (e >= 0 && uj0 >= 0) uj += e >= uj0 ? e - uj0 : e + wrap - uj0;
  uj0 = e;
  long long gpuUw = -1, gpuHz = -1, gpuT = -1, cpuT = -1, fan = -1;
  if (glob("/sys/class/hwmon/hwmon*", 0, NULL, &g) == 0)
    for (size_t i = 0; i < g.gl_pathc; i++) {
      const char* h = g.gl_pathv[i];
      snprintf(at, sizeof at, "%s/name", h); if (!word(at, name, sizeof name)) continue;
      #define OF(file) (snprintf(at, sizeof at, "%s/" file, h), num(at))
      if (!strcmp(name, "amdgpu")) { gpuUw = OF("power1_average"); if (gpuUw < 0) gpuUw = OF("power1_input"); gpuHz = OF("freq1_input"); gpuT = OF("temp1_input"); }
      if (!strcmp(name, "coretemp")) cpuT = OF("temp1_input");
      if (!strcmp(name, "applesmc")) { snprintf(at, sizeof at, "%s/fan*_input", h); fan = most(at); if (fan < 0) { snprintf(at, sizeof at, "%s/device/fan*_input", h); fan = most(at); } }
    }
  globfree(&g);
  const long long busy = most(GPU "gpu_busy_percent"), khz = most("/sys/devices/system/cpu/cpu*/cpufreq/scaling_cur_freq");
  double bat = -1;   // what the battery gives, while the charger is out
  if (glob("/sys/class/power_supply/BAT*", 0, NULL, &g) == 0)
    for (size_t i = 0; i < g.gl_pathc; i++) {
      snprintf(at, sizeof at, "%s/status", g.gl_pathv[i]); if (!word(at, name, sizeof name) || strcmp(name, "Discharging")) continue;
      const char* h = g.gl_pathv[i]; const long long p = OF("power_now"), c = OF("current_now"), v = OF("voltage_now");
      bat = p > 0 ? p / 1e6 : c > 0 && v > 0 ? c / 1e6 * (v / 1e6) : -1;
    }
  globfree(&g);
  if (cpuT < 0) cpuT = most("/sys/class/thermal/thermal_zone*/temp");
  if (dt > 0 && dt < 5) { secs += dt; n++; if (gpuUw > 0) gpuJ += gpuUw / 1e6 * dt; if (busy > 0) busySum += busy * dt; if (khz > 0) mhzSum += khz / 1e3 * dt; if (gpuHz > 0) gpuMhzSum += gpuHz / 1e6 * dt; if (bat > 0) batJ += bat * dt; coreSum += cores * dt; }
  long long wakes = -1, irqs = -1;
  FILE* f = fopen("/proc/stat", "r");
  if (f) { char w[4096]; while (fgets(w, sizeof w, f)) { sscanf(w, "ctxt %lld", &wakes); sscanf(w, "intr %lld", &irqs); } fclose(f); }
  f = fopen("/run/fortuan/heat.new", "w");
  if (!f) return;
  // sums first (the difference of two readings, divided by that of "secs", is the average), then what it is now; -1: this computer does not say
  fprintf(f, "secs %.3f\ncpu_j %.3f\ngpu_j %.3f\nbattery_j %.3f\ngpu_busy_s %.3f\ncpu_mhz_s %.1f\ngpu_mhz_s %.1f\ncores_s %.3f\n", secs, e < 0 ? -1.0 : uj / 1e6, gpuUw < 0 ? -1.0 : gpuJ, bat < 0 ? -1.0 : batJ, busy < 0 ? -1.0 : busySum, khz < 0 ? -1.0 : mhzSum, gpuHz < 0 ? -1.0 : gpuMhzSum, coreSum);
  fprintf(f, "switches %lld\ninterrupts %lld\nacpi %lld\nslowed %lld\nidle_us %lld\ndeep_us %lld\n", wakes, irqs, num("/sys/firmware/acpi/interrupts/sci"), most("/sys/devices/system/cpu/cpu*/thermal_throttle/core_throttle_count"),
          sum("/sys/devices/system/cpu/cpu*/cpuidle/state*/time"), sum("/sys/devices/system/cpu/cpu*/cpuidle/state[4-9]/time"));
  fprintf(f, "cpu_c %lld\ngpu_c %lld\nfan %lld\n", cpuT < 0 ? -1 : cpuT / 1000, gpuT < 0 ? -1 : gpuT / 1000, fan);
  fprintf(f, "limit_w %lld\nshort_w %lld\nset %s %s\n", num("/sys/class/powercap/intel-rapl:0/constraint_0_power_limit_uw") / 1000000, num("/sys/class/powercap/intel-rapl:0/constraint_1_power_limit_uw") / 1000000, cpuNow, gpuNow);
  fclose(f); chmod("/run/fortuan/heat.new", 0644); rename("/run/fortuan/heat.new", "/run/fortuan/heat");
}

int main(void) {
  setvbuf(stdout, NULL, _IOLBF, 0);
  const char* set = getenv("PACE");
  const char* rests = getenv("PACE_AFTER"); const double kAfter = rests ? atof(rests) : 20;   // seconds without use until it may rest
  const int always = set && !strcmp(set, "full"), quiet = set && !strcmp(set, "quiet");
  heatLimit(always ? "firmware" : quiet ? "quiet" : "normal"); processor("full"); graphics("auto");
  if (always) puts("PACE=full: always full speed");
  mkdir(SAY, 0755); if (chown(SAY, 1000, 1000)) {}
  unlink("/run/fortuan/heat");
  char say[64];
  const int note = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
  inotify_add_watch(note, SAY, IN_CLOSE_WRITE | IN_MOVED_TO | IN_DELETE);
  const int came = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
  inotify_add_watch(came, "/dev/input", IN_CREATE | IN_DELETE);
  openControllers(); openInputs(); laneFind(); laneRead();
  laneNow = 1; lane(0);   // as this program may have left it when it was last stopped
  double used = now(), testAt = 0, lookAt = 0, scanAt = 0, load = 0;
  int busy = word(SAY "/say", say, sizeof say) && !strncmp(say, "busy", 4), live = busy && strstr(say, "live"), test = 0, full = 1;
  char a[8], b[8];
  worked();
  for (;;) {
    const double t = now();
    if (scanAt && t >= scanAt) { scanAt = 0; openInputs(); if (!seq) openControllers(); }   // a new keyboard is ready a moment after it came
    if (test && t - testAt > kTestEnds) test = 0;
    if (t >= lookAt) {
      load = worked(); lookAt = t + 1; laneStep(t, full && !test, busy && !test);
      if (load > kWorks || (full && load > kQuiet)) used = t;
      if (test) measure(load);
    }
    heatLimit(always ? "firmware" : quiet && !live && !test ? "quiet" : "normal");
    const int want = always || busy || t - used < kAfter;
    if (test) { processor(a); graphics(b); full = 1; used = t; }
    else {
      if (want && quiet && !live) { graphics("core"); processor("even"); }   // the heat test on the MacBook: 7 degrees less while playing, still 60 pictures a second
      else if (want) { processor("full"); graphics("auto"); } else { graphics("core"); processor("rest"); }
      if (want != full) printf("%s\n", want ? "full speed" : "rests");
      full = want;
    }
    // At full speed nobody has to be listened to in between: once a second is enough. At rest the first touch wakes it at once
    struct pollfd p[kInputs + 12]; int n = 0;
    p[n++] = (struct pollfd){note, POLLIN, 0}; p[n++] = (struct pollfd){came, POLLIN, 0};
    if (!full) { for (int i = 0; i < nInputs; i++) p[n++] = (struct pollfd){inputs[i], POLLIN, 0}; if (seq) n += snd_seq_poll_descriptors(seq, p + n, 8, POLLIN); }
    const double wait = (scanAt && scanAt < lookAt ? scanAt : lookAt) - now();
    poll(p, n, wait > 0 ? (int)(wait * 1000) + 1 : 0);
    int touched = 0;
    if (!full) for (int i = 0; i < nInputs; i++) if (p[2 + i].revents & (POLLERR | POLLHUP)) { openInputs(); if (!scanAt) scanAt = now() + 0.5; break; }   // it was unplugged
    for (int i = 0; i < nInputs; i++) touched |= drain(inputs[i]);
    if (seq) touched |= controllers();
    if (touched) used = now();
    if (drain(came)) scanAt = now() + 0.5;
    const int news = notes(note);
    if (news && laneNow) laneThread();
    if (news & 1) {
      word(SAY "/say", say, sizeof say);
      busy = !strncmp(say, "busy", 4); live = busy && strstr(say, "live"); test = 0; used = now();
      if (sscanf(say, "test %7s %7s", a, b) == 2 && (!strcmp(a, "full") || !strcmp(a, "even") || !strcmp(a, "rest")) && (!strcmp(b, "auto") || !strcmp(b, "core") || !strcmp(b, "low"))) { test = 1; testAt = now(); }
    }
  }
}
