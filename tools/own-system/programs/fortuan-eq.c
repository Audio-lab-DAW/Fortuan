// The equalizer of an output, as a part of ALSA in front of the output's volume: libasound_module_pcm_fortuan.so.
//   pcm.x { type fortuan  slave.pcm <volume>  file "/run/fortuan/eq/<card>"  card "<card>"  speakers yes }
// file: the settings (fortuan-eq.h); a new file is heard within a tenth of a second. speakers: the MacBook's own card, whose
// channels 1 and 2 are tweeters and 3 and 4 woofers: played with four channels, and split while nothing is in the headphone
// socket. Whether something is in it is asked of the card; a card that doesn't say is never split.
#include <alsa/asoundlib.h>
#include <alsa/pcm_external.h>
#include <pthread.h>
#include <stdatomic.h>
#include <sys/stat.h>
#include <time.h>
#include <fcntl.h>
#include <sys/inotify.h>
#include <sys/mman.h>
#include <poll.h>
#include <unistd.h>
#include "film-sound.h"
#include "out-ring.h"
#include "fortuan-eq.h"

// a ring in a file somebody else makes; gone: let go half a second later. film_ring and out_ring begin alike
typedef struct { uint32_t magic; _Atomic uint32_t rate; _Atomic uint64_t owner, at; int32_t s[][2]; } ring;
typedef struct { _Atomic(ring *) map; ring *gone; long long since; ino_t ino; size_t size; uint32_t frames; } tap;
typedef struct {
  snd_pcm_extplug_t ext; char *file, *card; int speakers;
  eq_state e; unsigned have; int fresh;
  // written by the watching thread, which then counts up; the sound thread only tries the lock and never waits for it
  eq_set next; int split; atomic_uint count; pthread_mutex_t lock;
  pthread_t watch; int watching; atomic_int stop;
  eq_mon mon;
  tap film, out;   // a film of the screen that is being made; the Outputs window while it is open
} plug;

static int free_socket(const plug *p) {   // 1: nothing in the headphone socket
  snd_ctl_t *c; char n[80]; int is = 0;
  if (!p->speakers) return 0;
  snprintf(n, sizeof n, "hw:%s", p->card);
  if (snd_ctl_open(&c, n, SND_CTL_NONBLOCK | SND_CTL_READONLY) < 0) return 0;
  snd_ctl_elem_list_t *l; snd_ctl_elem_list_alloca(&l);
  snd_ctl_elem_list_set_offset(l, 0);
  if (snd_ctl_elem_list(c, l) >= 0 && snd_ctl_elem_list_alloc_space(l, snd_ctl_elem_list_get_count(l)) >= 0) {
    if (snd_ctl_elem_list(c, l) >= 0) for (unsigned i = 0; i < snd_ctl_elem_list_get_used(l); i++) {
      const char *name = snd_ctl_elem_list_get_name(l, i);
      if (!strstr(name, "Headphone") || !strstr(name, "Jack") || strstr(name, "Phantom")) continue;
      snd_ctl_elem_id_t *id; snd_ctl_elem_value_t *v; snd_ctl_elem_id_alloca(&id); snd_ctl_elem_value_alloca(&v);
      snd_ctl_elem_list_get_id(l, i, id); snd_ctl_elem_value_set_id(v, id);
      if (snd_ctl_elem_read(c, v) >= 0) is = !snd_ctl_elem_value_get_boolean(v, 0);
      if (!is) break;
    }
    snd_ctl_elem_list_free_space(l);
  }
  snd_ctl_close(c);
  return is;
}
static const char *run_file(char *b, size_t n, const char *name, const char *card) {
  const char *d = getenv("XDG_RUNTIME_DIR"); snprintf(b, n, "%s/%s%s", d ? d : "/run/user/1000", name, card); return b;
}
static void look(plug *p, struct stat *seen) {
  struct stat s; eq_set set; int fresh = 0, split = free_socket(p); eq_mon mon = {0}; char n[256];
  char text[4096]; FILE *f = fopen(p->file, "r");
  if (f) {
    if (!fstat(fileno(f), &s) && (s.st_ino != seen->st_ino || s.st_mtim.tv_nsec != seen->st_mtim.tv_nsec || s.st_mtim.tv_sec != seen->st_mtim.tv_sec || s.st_size != seen->st_size)) {
      text[fread(text, 1, sizeof text - 1, f)] = 0; *seen = s; fresh = eq_parse(text, &set);
    }
    fclose(f);
  }
  if ((f = fopen(run_file(n, sizeof n, "fortuan.monitor", ""), "r"))) {
    text[fread(text, 1, sizeof text - 1, f)] = 0; fclose(f);
    if (!eq_parse_mon(text, &mon)) mon = p->mon;
  }
  if (!fresh && split == p->split && mon.dim == p->mon.dim && mon.mono == p->mon.mono) return;
  pthread_mutex_lock(&p->lock);
  if (fresh) p->next = set;
  p->split = split; p->mon = mon; atomic_fetch_add(&p->count, 1);
  pthread_mutex_unlock(&p->lock);
}
static void let_go(plug *p, ring *m) { uint64_t me = (uintptr_t)p; atomic_compare_exchange_strong(&m->owner, &me, 0); }
static long long ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000LL + t.tv_nsec / 1000000; }
static void find(plug *p, tap *t, const char *file) {
  struct stat s; ring *m = atomic_load(&t->map);
  if (t->gone) { if (ms() - t->since < 500) return; munmap(t->gone, t->size); t->gone = NULL; }   // the sound thread has long finished the block it was in
  const int f = open(file, O_RDWR | O_CLOEXEC | O_NOFOLLOW);
  if (f < 0 || fstat(f, &s) || s.st_size != (off_t)t->size) s.st_ino = 0;
  if (s.st_ino != t->ino) {
    if (m) { atomic_store(&t->map, NULL); let_go(p, m); t->gone = m; t->since = ms(); }
    t->ino = s.st_ino;
    if (s.st_ino) {
      m = mmap(NULL, t->size, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_POPULATE, f, 0);
      if (m != MAP_FAILED) atomic_store(&t->map, m);
    }
  }
  if (f >= 0) close(f);
}
static void tapped(plug *p, tap *t, const char *const in[2], const int is[2], snd_pcm_uframes_t n) {   // in the sound thread: a copy, nothing that waits
  ring *m = atomic_load(&t->map);
  if (!m) return;
  uint64_t me = (uintptr_t)p, was = 0;
  if (atomic_load(&m->owner) != me && !atomic_compare_exchange_strong(&m->owner, &was, me)) return;
  atomic_store(&m->rate, p->ext.rate);
  const uint64_t at = atomic_load_explicit(&m->at, memory_order_relaxed);
  for (snd_pcm_uframes_t k = 0; k < n; k++) for (int i = 0; i < 2; i++) m->s[(at + k) % t->frames][i] = *(const int32_t *)(in[i] + k * is[i]);
  atomic_store_explicit(&m->at, at + n, memory_order_release);
}
static void *watch(void *a) {
  plug *p = a; struct stat seen = {0};
  pthread_setschedparam(pthread_self(), SCHED_OTHER, &(struct sched_param){0});   // started from a sound thread it would have real time, too
  // Dim has to be there at once: something written beside the settings wakes this, the rest is looked at every 80 ms
  char n[256], b[4096]; const int i = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
  if (i >= 0) inotify_add_watch(i, run_file(n, sizeof n, "", ""), IN_MOVED_TO | IN_DELETE);
  while (!atomic_load(&p->stop)) {
    look(p, &seen); find(p, &p->film, film_file(n, sizeof n, getenv("XDG_RUNTIME_DIR"))); find(p, &p->out, run_file(n, sizeof n, "fortuan.out-", p->card));
    struct pollfd w = {i, POLLIN, 0};
    if (poll(&w, 1, 80) > 0) { nanosleep(&(struct timespec){0, 2000000}, NULL); while (read(i, b, sizeof b) > 0) {} }
  }
  if (i >= 0) close(i);
  return NULL;
}
static void take(plug *p) {
  if (atomic_load(&p->count) == p->have || pthread_mutex_trylock(&p->lock)) return;
  p->have = atomic_load(&p->count);
  eq_use(&p->e, &p->next, p->split, p->fresh); eq_use_mon(&p->e, &p->mon, p->fresh);
  pthread_mutex_unlock(&p->lock);
}

static snd_pcm_sframes_t transfer(snd_pcm_extplug_t *x, const snd_pcm_channel_area_t *to, snd_pcm_uframes_t at,
                                  const snd_pcm_channel_area_t *from, snd_pcm_uframes_t begin, snd_pcm_uframes_t n) {
  plug *p = x->private_data; const int outs = p->speakers ? 4 : 2;
  const char *in[2]; char *out[4]; int is[2], os[4];
  for (int i = 0; i < 2; i++) { is[i] = from[i].step / 8; in[i] = (const char *)from[i].addr + from[i].first / 8 + begin * is[i]; }
  for (int i = 0; i < outs; i++) { os[i] = to[i].step / 8; out[i] = (char *)to[i].addr + to[i].first / 8 + at * os[i]; }
  if (!p->e.fade) take(p);
  p->fresh = 0;
  tapped(p, &p->film, in, is, n);
  if (eq_idle(&p->e)) {   // nothing set: exactly what came in
    for (snd_pcm_uframes_t k = 0; k < n; k++) for (int i = 0; i < outs; i++) *(int32_t *)(out[i] + k * os[i]) = *(const int32_t *)(in[i & 1] + k * is[i & 1]);
    tapped(p, &p->out, in, is, n);
    return n;
  }
  int32_t whole[256][2]; double held = 1;   // both halves of the speakers together, for the window
  const char *const w[2] = {(const char *)&whole[0][0], (const char *)&whole[0][1]}; const int ws[2] = {8, 8};
  for (snd_pcm_uframes_t k = 0; k < n; k++) {
    const double v[2] = {*(const int32_t *)(in[0] + k * is[0]) / 2147483648.0, *(const int32_t *)(in[1] + k * is[1]) / 2147483648.0}; double o[4];
    eq_frame(&p->e, v, o);
    for (int i = 0; i < outs; i++) *(int32_t *)(out[i] + k * os[i]) = (int32_t)((fabs(o[i]) < 1 ? o[i] : 0) * 2147483648.0);   // the limiter keeps it below 1; a broken number is silence
    const int both = p->e.now.split; held = fmin(held, fmin(p->e.gain[0], p->e.gain[1]));
    for (int i = 0; i < 2; i++) { const double y = both ? o[i] + o[i + 2] : o[i]; whole[k & 255][i] = (int32_t)(fmin(fmax(y, -1), 0.9999999) * 2147483648.0); }
    if ((k & 255) == 255 || k + 1 == n) tapped(p, &p->out, w, ws, (k & 255) + 1);
  }
  eq_rest(&p->e);
  out_ring *m = (out_ring *)atomic_load(&p->out.map);
  if (m && held < 0.999) { const uint32_t h = (uint32_t)(-2000 * log10(held)); if (h > atomic_load(&m->held)) atomic_store(&m->held, h); }
  return n;
}
static int init(snd_pcm_extplug_t *x) {
  plug *p = x->private_data;
  eq_init(&p->e, x->rate); p->fresh = 1;
  if (!p->watching) { struct stat seen = {0}; look(p, &seen); p->watching = !pthread_create(&p->watch, NULL, watch, p); }   // right from the first sample
  p->have = atomic_load(&p->count) - 1; take(p);
  return 0;
}
static int done(snd_pcm_extplug_t *x) {
  plug *p = x->private_data;
  atomic_store(&p->stop, 1); if (p->watching) pthread_join(p->watch, NULL);
  tap *all[] = {&p->film, &p->out};
  for (int i = 0; i < 2; i++) {
    ring *m = atomic_load(&all[i]->map);
    if (m) { let_go(p, m); munmap(m, all[i]->size); }
    if (all[i]->gone) munmap(all[i]->gone, all[i]->size);
  }
  pthread_mutex_destroy(&p->lock); free(p->file); free(p->card); free(p);
  return 0;
}
static const snd_pcm_extplug_callback_t calls = {.transfer = transfer, .init = init, .close = done};

SND_PCM_PLUGIN_DEFINE_FUNC(fortuan) {
  snd_config_iterator_t i, next; snd_config_t *slave = NULL; const char *file = NULL, *card = ""; int speakers = 0, e;
  snd_config_for_each(i, next, conf) {
    snd_config_t *n = snd_config_iterator_entry(i); const char *id;
    if (snd_config_get_id(n, &id) < 0 || !strcmp(id, "comment") || !strcmp(id, "type") || !strcmp(id, "hint")) continue;
    if (!strcmp(id, "slave")) slave = n;
    else if (!strcmp(id, "file")) snd_config_get_string(n, &file);
    else if (!strcmp(id, "card")) snd_config_get_string(n, &card);
    else if (!strcmp(id, "speakers")) speakers = snd_config_get_bool(n) > 0;
    else { SNDERR("fortuan: unknown field %s", id); return -EINVAL; }
  }
  if (!slave || !file) { SNDERR("fortuan: needs slave and file"); return -EINVAL; }
  if (stream != SND_PCM_STREAM_PLAYBACK) return -EINVAL;
  plug *p = calloc(1, sizeof *p); if (!p) return -ENOMEM;
  p->film.size = sizeof(film_ring); p->film.frames = FILM_FRAMES; p->out.size = sizeof(out_ring); p->out.frames = OUT_FRAMES;
  p->file = strdup(file); p->card = strdup(card); p->speakers = speakers; pthread_mutex_init(&p->lock, NULL);
  p->ext.version = SND_PCM_EXTPLUG_VERSION; p->ext.name = "Fortuan output equalizer"; p->ext.callback = &calls; p->ext.private_data = p;
  if ((e = snd_pcm_extplug_create(&p->ext, name, root, slave, stream, mode)) < 0) { pthread_mutex_destroy(&p->lock); free(p->file); free(p->card); free(p); return e; }
  snd_pcm_extplug_set_param(&p->ext, SND_PCM_EXTPLUG_HW_CHANNELS, 2);
  snd_pcm_extplug_set_slave_param(&p->ext, SND_PCM_EXTPLUG_HW_CHANNELS, speakers ? 4 : 2);
  snd_pcm_extplug_set_param(&p->ext, SND_PCM_EXTPLUG_HW_FORMAT, SND_PCM_FORMAT_S32);
  snd_pcm_extplug_set_slave_param(&p->ext, SND_PCM_EXTPLUG_HW_FORMAT, SND_PCM_FORMAT_S32);
  *pcmp = p->ext.pcm;
  return 0;
}
SND_PCM_PLUGIN_SYMBOL(fortuan);
