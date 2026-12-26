// New Mac drives (APFS), only read, and only as a test: libfsapfs understands the format, FUSE shows it as a folder.
//   fortuan-apfs look <part>          prints the name; ends with 3 = encrypted, 1 = does not open
//   fortuan-apfs open <part> <folder> stays while the drive is open (started and ended by fortuan-system/drives)
// It never writes: the part is opened for reading, and there is no writing call at all. What it reads was made by someone
// else, so it reads without any rights: everything that needs root happens before the first look at the drive.
// One volume is the folder itself; of several each is a folder in it. macOS's own (Preboot, Recovery, VM) are left out.
#define FUSE_USE_VERSION 31
#define _GNU_SOURCE
#include <errno.h>
#include <fuse.h>
#include <grp.h>
#include <libfsapfs.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <unistd.h>

#define MOST 32
typedef libfsapfs_file_entry_t Entry;
static libfsapfs_container_t *box;
static struct { libfsapfs_volume_t *v; char name[256]; } vol[MOST];
static int vols, locked;

static int own(const char *n) {  // volumes of macOS itself
  static const char *const o[] = {"Preboot", "Recovery", "VM", "Update", "xART", "Hardware", "iSCPreboot"};
  for (size_t i = 0; i < sizeof o / sizeof *o; ++i) if (!strcmp(n, o[i])) return 1;
  return 0;
}

static int opened(const char *part) {
  int n = 0;
  if (libfsapfs_container_initialize(&box, NULL) != 1) return 0;
  if (libfsapfs_container_open(box, part, LIBFSAPFS_OPEN_READ, NULL) != 1) return 0;
  if (libfsapfs_container_get_number_of_volumes(box, &n, NULL) != 1) return 0;
  for (int i = 0; i < n && vols < MOST; ++i) {
    libfsapfs_volume_t *v = NULL;
    char name[256] = "";
    if (libfsapfs_container_get_volume_by_index(box, i, &v, NULL) != 1) continue;
    libfsapfs_volume_get_utf8_name(v, (uint8_t *)name, sizeof name, NULL);
    for (char *c = name; *c; ++c) if (*c == '/' || (unsigned char)*c < 32) *c = ' ';
    if (own(name)) { libfsapfs_volume_free(&v, NULL); continue; }
    if (libfsapfs_volume_is_locked(v, NULL) != 0) { ++locked; libfsapfs_volume_free(&v, NULL); continue; }
    if (!name[0]) snprintf(name, sizeof name, "Drive %d", i + 1);
    for (int k = 0; k < vols; ++k) if (!strcmp(vol[k].name, name)) { size_t l = strlen(name); snprintf(name + l, sizeof name - l, " %d", i + 1); break; }
    vol[vols].v = v;
    strcpy(vol[vols++].name, name);
  }
  return vols > 0;
}

// a path in the folder -> the thing on the drive; 0 found, 1 the list of volumes, or -errno
static int find(const char *path, Entry **e) {
  libfsapfs_volume_t *v = vol[0].v;
  *e = NULL;
  if (vols > 1) {
    const char *p = path + 1, *end = strchrnul(p, '/');
    if (!*p) return 1;
    v = NULL;
    for (int i = 0; i < vols; ++i)
      if (strlen(vol[i].name) == (size_t)(end - p) && !memcmp(vol[i].name, p, (size_t)(end - p))) v = vol[i].v;
    if (!v) return -ENOENT;
    path = *end ? end : "/";
  }
  const int r = strcmp(path, "/") ? libfsapfs_volume_get_file_entry_by_utf8_path(v, (const uint8_t *)path, strlen(path), e, NULL)
                                  : libfsapfs_volume_get_root_directory(v, e, NULL);
  return r == 1 ? 0 : r == 0 ? -ENOENT : -EIO;
}

static int fill(Entry *e, struct stat *s) {
  uint16_t mode = 0;
  size64_t size = 0;
  int64_t t = 0;
  if (libfsapfs_file_entry_get_file_mode(e, &mode, NULL) != 1) return -EIO;
  memset(s, 0, sizeof *s);
  s->st_mode = (mode & S_IFMT) | (S_ISDIR(mode) ? 0555 : 0444);   // whoever owns it on the Mac: here it may be read
  s->st_nlink = 1;
  s->st_uid = s->st_gid = 1000;
  if (S_ISREG(mode) && libfsapfs_file_entry_get_size(e, &size, NULL) == 1) { s->st_size = (off_t)size; s->st_blocks = (blkcnt_t)((size + 511) / 512); }
  if (S_ISLNK(mode)) { size_t n = 0; if (libfsapfs_file_entry_get_utf8_symbolic_link_target_size(e, &n, NULL) == 1 && n) s->st_size = (off_t)n - 1; }
  if (libfsapfs_file_entry_get_modification_time(e, &t, NULL) == 1) s->st_mtime = s->st_ctime = s->st_atime = t / 1000000000;
  return 0;
}

static int do_getattr(const char *path, struct stat *s, struct fuse_file_info *fi) {
  if (fi && fi->fh) return fill((Entry *)(uintptr_t)fi->fh, s);
  Entry *e;
  int r = find(path, &e);
  if (r < 0) return r;
  if (r == 1) { memset(s, 0, sizeof *s); s->st_mode = S_IFDIR | 0555; s->st_nlink = 2; return 0; }
  r = fill(e, s);
  libfsapfs_file_entry_free(&e, NULL);
  return r;
}

static int do_readdir(const char *path, void *buf, fuse_fill_dir_t add, off_t at, struct fuse_file_info *fi, enum fuse_readdir_flags flags) {
  (void)at; (void)fi; (void)flags;
  Entry *e;
  const int r = find(path, &e);
  if (r < 0) return r;
  add(buf, ".", NULL, 0, 0); add(buf, "..", NULL, 0, 0);
  if (r == 1) { for (int i = 0; i < vols; ++i) add(buf, vol[i].name, NULL, 0, 0); return 0; }
  int n = 0, bad = 0;
  if (libfsapfs_file_entry_get_number_of_sub_file_entries(e, &n, NULL) != 1) bad = 1;
  for (int i = 0; !bad && i < n; ++i) {
    Entry *k = NULL;
    char name[1024] = "";
    struct stat s;
    if (libfsapfs_file_entry_get_sub_file_entry_by_index(e, i, &k, NULL) != 1) continue;
    if (libfsapfs_file_entry_get_utf8_name(k, (uint8_t *)name, sizeof name, NULL) == 1 && name[0] && !strchr(name, '/') && !fill(k, &s)) add(buf, name, &s, 0, 0);
    libfsapfs_file_entry_free(&k, NULL);
  }
  libfsapfs_file_entry_free(&e, NULL);
  return bad ? -EIO : 0;
}

static int do_open(const char *path, struct fuse_file_info *fi) {
  if ((fi->flags & O_ACCMODE) != O_RDONLY) return -EROFS;
  Entry *e;
  const int r = find(path, &e);
  if (r) return r < 0 ? r : -EISDIR;
  fi->fh = (uint64_t)(uintptr_t)e;
  fi->keep_cache = 1;   // nothing changes on a drive that is only read
  return 0;
}

static int do_read(const char *path, char *buf, size_t size, off_t at, struct fuse_file_info *fi) {
  (void)path;
  Entry *e = (Entry *)(uintptr_t)fi->fh;
  size64_t all = 0;
  if (libfsapfs_file_entry_get_size(e, &all, NULL) != 1) return -EIO;
  if ((size64_t)at >= all) return 0;
  if (size > all - (size64_t)at) size = (size_t)(all - (size64_t)at);
  size_t got = 0;
  while (got < size) {
    const ssize_t n = libfsapfs_file_entry_read_buffer_at_offset(e, buf + got, size - got, (off64_t)at + (off64_t)got, NULL);
    if (n < 0) return -EIO;
    if (n == 0) break;
    got += (size_t)n;
  }
  return (int)got;
}

static int do_release(const char *path, struct fuse_file_info *fi) {
  (void)path;
  Entry *e = (Entry *)(uintptr_t)fi->fh;
  libfsapfs_file_entry_free(&e, NULL);
  return 0;
}

static int do_readlink(const char *path, char *buf, size_t size) {
  Entry *e;
  const int r = find(path, &e);
  if (r) return r < 0 ? r : -EINVAL;
  const int ok = libfsapfs_file_entry_get_utf8_symbolic_link_target(e, (uint8_t *)buf, size, NULL) == 1;
  libfsapfs_file_entry_free(&e, NULL);
  return ok ? 0 : -EIO;
}

static void *do_init(struct fuse_conn_info *c, struct fuse_config *f) {
  (void)c;
  f->attr_timeout = f->entry_timeout = f->negative_timeout = 3600;
  return NULL;
}

static const struct fuse_operations ops = {
  .getattr = do_getattr, .readdir = do_readdir, .open = do_open, .read = do_read, .release = do_release, .readlink = do_readlink, .init = do_init,
};

static int harmless(const char *part) {  // from here on nobody, who may read this one part and nothing else
  if (geteuid()) return 1;
  return !chown(part, 65534, (gid_t)-1) && !setgroups(0, NULL) && !setgid(65534) && !setuid(65534) && !prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
}

int main(int n, char **a) {
  if (n == 3 && !strcmp(a[1], "look")) {
    if (!harmless(a[2])) return 1;
    const int ok = opened(a[2]);
    if (ok) puts(vol[0].name);
    return ok ? 0 : locked ? 3 : 1;
  }
  if (n != 4 || strcmp(a[1], "open")) { fputs("fortuan-apfs look <part> | open <part> <folder>\n", stderr); return 2; }
  char *arg[] = {a[0], "-o", geteuid() ? "ro" : "ro,allow_other,default_permissions,nosuid,nodev,noexec,fsname=apfs", NULL};
  struct fuse_args args = FUSE_ARGS_INIT(3, arg);
  struct fuse *f = fuse_new(&args, &ops, sizeof ops, NULL);
  if (!f || fuse_mount(f, a[3])) return 1;
  int r = 1;
  if (harmless(a[2]) && opened(a[2])) {
    fuse_set_signal_handlers(fuse_get_session(f));
    r = fuse_loop(f) ? 1 : 0;
  }
  fuse_unmount(f);
  fuse_destroy(f);
  return r;
}
