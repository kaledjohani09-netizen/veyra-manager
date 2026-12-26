/* The users' saves. SPDX-License-Identifier: GPL-3.0-or-later

   A save is an image of a small encrypted disk, /user/home/<user>/savedata_prospero/<game>/sdimg_<name>, or for a PS4 game
   /user/home/<user>/savedata/<game>/sdimg_<name> with its key beside it, <name>.bin. The console opens any user's, but a
   game only takes one whose param.sfo has that user's account and number. So:
   - where the user already has a save of the same name, the game's files inside it are replaced, and it stays theirs;
   - where they don't, a PS5 save goes whole, is made theirs, and enters their list (savedata.db).
   A PS4 save has more of its owner in it than is known, so it only goes the first way.
   An image is never opened or changed in its place: a copy is, and takes the place once it is whole. How the console opens
   an image, and what makes one a user's, is from garlic-savemgr (earthonion) and ps5upload (phantomptr), both GPL-3.0.
   A backup has the images as they are, still encrypted, with their lines of the list and a sum of each file. Back to the
   same user and account they go as they are; to another, as a copy between users does. */

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "foto.h"
#include "saves.h"
#include "terceiros/miniz.h"
#include "terceiros/sqlite3.h"

#ifndef SAVES_AT   /* (test.py has its own) */
#define SAVES_AT "/user/home"
#define LISTS_AT "/system_data"
#define APPS_DB  "/system_data/priv/mms/app.db"
#define ICONS_AT "/user/appmeta"
#define ICONS_AT_2 "/system_data/priv/appmeta"
#define SAVE_WORK "/data/veyra-manager/saves"
#endif
#define KEEP  SAVE_WORK "/guardados"   /* <user>-<ps4 or ps5>-<game>/<when>/{arquivos/, novos.txt} */
#define OPEN  SAVE_WORK "/aberto"      /* the copy that is open */
#define POINT SAVE_WORK "/dentro"      /* where its files show */
#define FILES SAVE_WORK "/arquivos"    /* the game's files, between one image and the other */
#define STAGE SAVE_WORK "/do-usb"      /* a backup's files, checked, before they go to the user */
#define LIST  SAVE_WORK "/lista.db"    /* a game's lines of a list: made and read here, not on the drive */
enum { MOST_PARTS = 256, MOST_GAMES = 400, PATH = 640, BLOCK = 0x8000, HEAD = 20, MOST_SFO = BLOCK - HEAD };

typedef struct { char name[96]; } part_t;   /* "sdimg_..." */

#ifdef __PROSPERO__
#include <sys/mount.h>
#include <sys/param.h>
#include <ps5/kernel.h>

typedef struct { uint8_t reserved; char *budgetid; } mount_opt_t;
typedef struct { uint8_t unused; } umount_opt_t;
int sceFsInitMountSaveDataOpt(mount_opt_t *);
int sceFsMountSaveData(mount_opt_t *, const char *image, const char *point, uint8_t *key);
int sceFsInitUmountSaveDataOpt(umount_opt_t *);
int sceFsUmountSaveData(umount_opt_t *, const char *point, int handle, int ignore);

static int
image_close(void) {
  umount_opt_t opt[8] = {0};
  sceFsInitUmountSaveDataOpt(opt);
  errno = 0;
  int rc = sceFsUmountSaveData(opt, POINT, 0, 0), error = errno;
  sync();
  if(rc < 0) note("saves: close 0x%08x, error %d", (unsigned)rc, error);
  return rc < 0 && error != EINVAL && error != ENOENT ? -1 : 0;
}

/* Something is open there: on another disk than the folder it is in. */
static int
image_left(void) {
  struct stat in, over;
  return !stat(POINT, &in) && !stat(SAVE_WORK, &over) && in.st_dev != over.st_dev;
}

static int
image_open(const char *image, const char *key_file) {
  uint8_t *data = calloc(1, 0x100), key[32];   /* (the call writes past the 0x60 bytes it is given) */
  int fd = data ? open(key_file ? key_file : image, O_RDONLY) : -1, rc = -1;
  if(fd >= 0 && pread(fd, data, 0x60, key_file ? 0 : 0x800) == 0x60) {
    int keeper = open("/dev/pfsmgr", O_RDWR);
    if(keeper >= 0) {
      rc = ioctl(keeper, 0xc0845302, data);
      close(keeper);
    }
  }
  int error = errno;
  if(fd >= 0) close(fd);
  if(rc >= 0) memcpy(key, data + 0x60, sizeof(key));
  free(data);
  if(rc < 0) {
    note("saves: key, error %d", error);
    return -1;
  }
  mount_opt_t opt[4] = {0};
  sceFsInitMountSaveDataOpt(opt);
  opt->budgetid = "system";
  /* It doesn't finish with SIGPIPE ignored. Every other thread has it blocked (main), so only this one could end by it. */
  sigset_t pipe;
  sigemptyset(&pipe);
  sigaddset(&pipe, SIGPIPE);
  signal(SIGPIPE, SIG_DFL);
  pthread_sigmask(SIG_UNBLOCK, &pipe, NULL);
  rc = sceFsMountSaveData(opt, image, POINT, key);
  error = errno;
  pthread_sigmask(SIG_BLOCK, &pipe, NULL);
  signal(SIGPIPE, SIG_IGN);
  if(rc < 0) note("saves: open 0x%08x, error %d", (unsigned)rc, error);
  return rc < 0 ? -1 : 0;
}

/* The param.sfo most PS5 images keep outside their files: "PS5PARAM", version, size, where it starts (20), then itself.
   1: done; 0: this image has none; -1. Firmwares differ in which of two calls they take. */
static int
block_call(const char *image, uint8_t *block, int put) {
  struct { const char *path; void *data; uint32_t size, pad; uint64_t *out; } arg;
  static const char *const devices[] = {"/dev/pfsctldev", "/dev/pfsctl"};
  const unsigned long calls[2] = {put ? 0x80209118UL : 0xC0209116UL, put ? 0x80189112UL : 0xC0189111UL};
  int none = 0, last = 0;
  uint64_t mine = kernel_get_ucred_authid(getpid());
  for(int as = 0; as < 2; as++) {   /* as ourselves, then as the console's own save tool */
    if(as && (!mine || (last != EPERM && last != EACCES) || kernel_set_ucred_authid(getpid(), 0x4800000000000010ull))) break;
    int done = 0;
    for(int i = 0; i < 4 && !done; i++) {
      int fd = open(devices[i / 2], O_RDONLY);
      uint64_t out = 0;
      if(fd < 0) {
        last = errno;
        continue;
      }
      arg.path = image, arg.data = block, arg.size = BLOCK, arg.pad = 0, arg.out = &out;
      if(!put) memset(block, 0, BLOCK);
      int rc = ioctl(fd, calls[i % 2], &arg);
      last = rc < 0 ? errno : 0;
      close(fd);
      if(rc < 0) none |= last == EOPNOTSUPP;
      else if(put || !memcmp(block, "PS5PARAM", 8)) done = 1;
      else none = 1;
    }
    if(as) for(int i = 0; i < 3 && kernel_get_ucred_authid(getpid()) != mine; i++) kernel_set_ucred_authid(getpid(), mine);
    if(done) return 1;
    if(none && !put) return 0;
  }
  note("saves: block (%s), error %d", put ? "write" : "read", last);
  return -1;
}
static uint64_t
room(const char *where) {
  struct statfs s;
  return statfs(where, &s) || s.f_bavail < 0 ? UINT64_MAX : (uint64_t)s.f_bavail * s.f_bsize;
}

/* The drive with backups on it, else the first there is. */
static int
usb_find(char out[32]) {
  for(int any = 0; any < 2; any++) for(int i = 0; i < 8; i++) {
    struct statfs s;
    char ours[64];
    snprintf(out, 32, "/mnt/usb%d", i);
    snprintf(ours, sizeof(ours), "%s/VeyraManager", out);
    if(!statfs(out, &s) && !strcmp(s.f_mntonname, out) && (any || exists(ours))) return 0;
  }
  return -1;
}
#else
#include "saves_pc.h"   /* tests/: on the PC, for test.py */
#endif

/* ---- files ---- */

static int
join(char *out, const char *folder, const char *name) {
  return (size_t)snprintf(out, PATH, "%s/%s", folder, name) < PATH ? 0 : -1;
}

/* `sum`, when there is one: the CRC-32 of what went. */
static int
copy_bytes(const char *from, const char *to, uint32_t *sum) {
  enum { PIECE = 1 << 20 };
  char *piece = big_new(PIECE);
  int in = open(from, O_RDONLY), out = in < 0 || !piece ? -1 : open(to, O_WRONLY | O_CREAT | O_TRUNC, 0666), bad = out < 0;
  ssize_t n = 0;
  while(!bad && (n = read(in, piece, PIECE)) > 0) {
    if(sum) *sum = (uint32_t)mz_crc32(*sum, (const uint8_t *)piece, (size_t)n);
    for(ssize_t at = 0, w; at < n && !bad; at += w) if((w = write(out, piece + at, (size_t)(n - at))) <= 0) bad = 1;
  }
  bad = bad || n < 0 || flushed(out);
  if(out >= 0 && close(out)) bad = 1;
  if(in >= 0) close(in);
  big_free(piece);
  return bad ? -1 : 0;
}

/* Beside its place first, whole, then in it: what was there stays until then. */
static int
copy_file(const char *from, const char *to) {
  char beside[PATH + 16];
  struct stat st;
  snprintf(beside, sizeof(beside), "%s.veyra", to);
  if(stat(from, &st) || copy_bytes(from, beside, NULL) || chmod(beside, st.st_mode & 0777) || rename(beside, to)) {
    int error = errno;
    unlink(beside);
    note("saves: copy to %s, error %d", to, error);
    return -1;
  }
  return 0;
}

enum { COPY, EMPTY, WEIGH };
/* Every file under `from`: copied to `to`, removed, or its bytes added to `bytes`. `sys` 0 passes over the first sce_sys. */
static int
tree(int what, const char *from, const char *to, int sys, uint64_t *bytes, int depth) {
  DIR *d = depth < 16 ? opendir(from) : NULL;
  struct dirent *e;
  int bad = !d;
  while(!bad && (e = readdir(d))) {
    char *a = malloc(2 * PATH), *b = a + PATH;   /* (not on the stack: this calls itself) */
    struct stat st;
    if(!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || (!sys && !strcmp(e->d_name, "sce_sys"))) {
      free(a);
      continue;
    }
    if(!a || join(a, from, e->d_name) || (to && join(b, to, e->d_name)) || lstat(a, &st)) bad = 1;
    else if(S_ISDIR(st.st_mode)) {
      if(what == COPY && mkdir(b, 0777) && errno != EEXIST) bad = 1;
      bad = bad || tree(what, a, to ? b : NULL, 1, bytes, depth + 1) || (what == EMPTY && rmdir(a));
    } else if(what == COPY) bad = S_ISREG(st.st_mode) && copy_bytes(a, b, NULL);
    else if(what == EMPTY) bad = unlink(a);
    else *bytes += (uint64_t)st.st_size;
    free(a);
  }
  if(d) closedir(d);
  return bad ? -1 : 0;
}

/* A folder of our own, there and with nothing in it. */
static int
fresh(const char *folder) {
  if(!mkdir(folder, 0777)) return 0;
  return errno == EEXIST ? tree(EMPTY, folder, NULL, 1, NULL, 0) : -1;
}

/* ---- a game's saves ---- */

static int
good_title(const char *t) {
  return strlen(t) == 9 && strspn(t, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") == 9;
}

static void
folder_of(char out[PATH], int user, const char *title, int ps4) {
  snprintf(out, PATH, SAVES_AT "/%08x/%s/%s", (unsigned)user, ps4 ? "savedata" : "savedata_prospero", title);
}

static void
list_of(char out[PATH], int user, int ps4) {
  snprintf(out, PATH, LISTS_AT "/%s/%08x/db/user/savedata.db", ps4 ? "savedata" : "savedata_prospero", (unsigned)user);
}

/* Where saves come from: a user, or a backup. */
typedef struct {
  char folder[PATH], list[PATH], pictures[PATH];
  int user, own;   /* own: they were the receiver's already */
} source_t;

static void
source_of(source_t *s, int user, const char *title, int ps4) {
  folder_of(s->folder, user, title, ps4), list_of(s->list, user, ps4);
  snprintf(s->pictures, PATH, SAVES_AT "/%08x/%s/user/%s", (unsigned)user, ps4 ? "savedata_meta" : "savedata_prospero_meta", title);
  s->user = user, s->own = 0;
}

static int
picture_of(char out[PATH], const char *pictures, const char *part) {
  return (size_t)snprintf(out, PATH, "%s/%s_icon0.png", pictures, part + 6) < PATH ? 0 : -1;
}

/* The images in a folder, without the console's own second copies. `parts` may be NULL. */
static int
parts_of(const char *folder, part_t *parts, uint64_t *bytes, time_t *newest) {
  DIR *d = opendir(folder);
  struct dirent *e;
  int n = 0;
  while(d && n < MOST_PARTS && (e = readdir(d))) {
    char path[PATH];
    struct stat st;
    size_t len = strlen(e->d_name);
    if(strncmp(e->d_name, "sdimg_", 6) || !strncmp(e->d_name, "sdimg_sce_bu_", 13) || len >= sizeof(part_t) ||
       (len > 6 && !strcmp(e->d_name + len - 6, ".veyra")) || join(path, folder, e->d_name) || stat(path, &st) || !S_ISREG(st.st_mode)) continue;
    if(parts) memcpy(parts[n].name, e->d_name, len + 1);
    if(bytes) *bytes += (uint64_t)st.st_size;
    if(newest && st.st_mtime > *newest) *newest = st.st_mtime;
    n++;
  }
  if(d) closedir(d);
  return n;
}

static sqlite3 *
db_open(const char *path, int flags) {
  sqlite3 *db = NULL;
  if(sqlite3_open_v2(path, &db, flags, NULL) != SQLITE_OK) {
    sqlite3_close(db);
    return NULL;
  }
  sqlite3_busy_timeout(db, 3000);
  return db;
}

static sqlite3_stmt *
db_ask(sqlite3 *db, const char *sql, const char *one, const char *two) {
  sqlite3_stmt *s = NULL;
  if(!db || sqlite3_prepare_v2(db, sql, -1, &s, NULL) != SQLITE_OK) return NULL;
  if(one) sqlite3_bind_text(s, 1, one, -1, SQLITE_TRANSIENT);
  if(two) sqlite3_bind_text(s, 2, two, -1, SQLITE_TRANSIENT);
  return s;
}

/* A text of the database; cut, if long, between letters. */
static void
db_raw(sqlite3_stmt *s, int column, char some[161]) {
  const char *text = (const char *)sqlite3_column_text(s, column);
  size_t n = text ? strlen(text) : 0;
  if(n > 160) for(n = 160; n && ((unsigned char)text[n] & 0xc0) == 0x80;) n--;
  if(n) memcpy(some, text, n);
  some[n] = 0;
}

static void
db_text(sqlite3_stmt *s, int column, char *out, size_t cap) {
  char some[161];
  db_raw(s, column, some);
  quoted(out, cap, some);
}

/* ---- what the app shows ---- */

int
saves_picture(int user, const char *title, int ps4, char *out, size_t cap) {
  if(!good_title(title)) return -1;
  snprintf(out, cap, ICONS_AT "/%s/icon0.png", title);
  if(!exists(out)) snprintf(out, cap, ICONS_AT_2 "/%s/icon0.png", title);
  if(exists(out)) return 0;
  if(!user) return -1;
  source_t from;   /* (the game was removed: its picture went with it) */
  source_of(&from, user, title, ps4);
  DIR *d = opendir(from.pictures);
  struct dirent *e;
  time_t newest = 0;
  int found = -1;
  while(d && (e = readdir(d))) {
    char path[PATH];
    struct stat st;
    size_t len = strlen(e->d_name);
    if(len < 10 || strcmp(e->d_name + len - 10, "_icon0.png") || join(path, from.pictures, e->d_name) || strlen(path) >= cap || stat(path, &st) ||
       !S_ISREG(st.st_mode) || (!found && st.st_mtime <= newest)) continue;
    newest = st.st_mtime, found = 0;
    snprintf(out, cap, "%s", path);
  }
  if(d) closedir(d);
  return found;
}

/* The newest of what was kept of a user's game: its folder, or -1. */
static int
kept_of(char out[PATH], int user, const char *title, int ps4) {
  char all[PATH], last[9] = "";
  snprintf(all, sizeof(all), KEEP "/%08x-%s-%s", (unsigned)user, ps4 ? "ps4" : "ps5", title);
  DIR *d = opendir(all);
  struct dirent *e;
  while(d && (e = readdir(d))) if(strlen(e->d_name) == 8 && strspn(e->d_name, "0123456789abcdef") == 8 && strcmp(e->d_name, last) > 0) memcpy(last, e->d_name, 9);
  if(d) closedir(d);
  return *last ? join(out, all, last) : -1;
}

size_t
saves_list(int user, const int *ids, int count, char *out, size_t cap) {
  size_t n = (size_t)snprintf(out, cap, "{\"jogos\":[");
  int games = 0;
  sqlite3 *apps = db_open(APPS_DB, SQLITE_OPEN_READONLY);
  sqlite3_stmt *app = db_ask(apps, "SELECT titleName FROM tbl_contentinfo WHERE titleId=?1 AND titleName<>''", NULL, NULL);
  for(int ps4 = 0; ps4 < 2; ps4++) {
    char all[PATH], path[PATH], text[400];
    list_of(path, user, ps4);
    sqlite3 *db = db_open(path, SQLITE_OPEN_READONLY);
    sqlite3_stmt *rows = db_ask(db, "SELECT main_title, sub_title, dir_name FROM savedata WHERE title_id=?1 ORDER BY mtime DESC", NULL, NULL);
    snprintf(all, sizeof(all), SAVES_AT "/%08x/%s", (unsigned)user, ps4 ? "savedata" : "savedata_prospero");
    DIR *d = opendir(all);
    struct dirent *e;
    while(d && games < MOST_GAMES && n + 4096 < cap && (e = readdir(d))) {
      uint64_t bytes = 0;
      time_t newest = 0;
      if(!good_title(e->d_name)) continue;
      folder_of(path, user, e->d_name, ps4);
      int parts = parts_of(path, NULL, &bytes, &newest), items = 0;
      if(!parts) continue;
      char name[400] = "", list[2400] = "";
      size_t used = 0;
      if(app) {
        sqlite3_bind_text(app, 1, e->d_name, -1, SQLITE_TRANSIENT);
        if(sqlite3_step(app) == SQLITE_ROW) db_text(app, 0, name, sizeof(name));
        sqlite3_reset(app);
      }
      if(rows) {
        sqlite3_bind_text(rows, 1, e->d_name, -1, SQLITE_TRANSIENT);
        while(items < 5 && sqlite3_step(rows) == SQLITE_ROW) {
          if(!*name) db_text(rows, 0, name, sizeof(name));
          for(int k = 1; k < 4; k++) {   /* what the game says of it, else its title, else its folder */
            db_text(rows, k == 1 ? 1 : k == 2 ? 0 : 2, text, sizeof(text));
            if(*text) break;
          }
          used += (size_t)snprintf(list + used, sizeof(list) - used, "%s\"%s\"", items++ ? "," : "", text);
        }
        sqlite3_reset(rows);
      }
      time_t now = time(NULL);
      n += (size_t)snprintf(out + n, cap - n, "%s{\"id\":\"%s\",\"ps4\":%s,\"nome\":\"%s\",\"partes\":%d,\"kib\":%llu,\"idade\":%lld,\"voltar\":%s,\"itens\":[%s],\"em\":[",
                            games++ ? "," : "", e->d_name, ps4 ? "true" : "false", *name ? name : e->d_name, parts, (unsigned long long)(bytes >> 10),
                            (long long)(now > newest ? now - newest : 0), kept_of(path, user, e->d_name, ps4) ? "false" : "true", list);
      for(int i = 0, some = 0; i < count; i++) {
        folder_of(path, ids[i], e->d_name, ps4);
        if(ids[i] != user && parts_of(path, NULL, NULL, NULL)) n += (size_t)snprintf(out + n, cap - n, "%s%d", some++ ? "," : "", ids[i]);
      }
      n += (size_t)snprintf(out + n, cap - n, "]}");
    }
    if(d) closedir(d);
    sqlite3_finalize(rows);
    sqlite3_close(db);
  }
  sqlite3_finalize(app);
  sqlite3_close(apps);
  return n + (size_t)snprintf(out + n, cap - n, "]}");
}

/* (Another program may have left a save of somebody else's there: the account most of them have.) */
int
saves_account(int user, uint64_t *account) {
  int rc = -1;
  for(int ps4 = 0; ps4 < 2 && rc; ps4++) {
    char path[PATH];
    list_of(path, user, ps4);
    sqlite3 *db = db_open(path, SQLITE_OPEN_READONLY);
    sqlite3_stmt *s = db_ask(db, "SELECT account_id FROM savedata WHERE typeof(account_id)='integer' GROUP BY account_id ORDER BY sum(user_id=?1) DESC, count(*) DESC LIMIT 1", NULL, NULL);
    if(s) sqlite3_bind_int64(s, 1, user);
    if(s && sqlite3_step(s) == SQLITE_ROW) *account = (uint64_t)sqlite3_column_int64(s, 0), rc = 0;
    sqlite3_finalize(s);
    sqlite3_close(db);
  }
  return rc;
}

/* ---- param.sfo: "\0PSF", version, where the keys and the values start, how many, then 16 bytes for each ---- */

static uint32_t
le32(const uint8_t *p) {
  return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* The value of `name`, `least` bytes or more, or NULL. */
static uint8_t *
sfo_find(uint8_t *sfo, size_t size, const char *name, uint32_t least) {
  if(size < 20 || memcmp(sfo, "\0PSF", 4)) return NULL;
  uint32_t keys = le32(sfo + 8), values = le32(sfo + 12), count = le32(sfo + 16);
  if(count > (size - 20) / 16 || keys >= values || values > size) return NULL;
  for(uint32_t i = 0; i < count; i++) {
    const uint8_t *entry = sfo + 20 + i * 16;
    uint64_t key = (uint64_t)keys + entry[0] + ((uint32_t)entry[1] << 8), at = (uint64_t)values + le32(entry + 12);
    uint32_t used = le32(entry + 4);
    if(key >= values || !memchr(sfo + key, 0, values - key) || at > size || used > size - at) return NULL;
    if(!strcmp((const char *)sfo + key, name)) return used >= least ? sfo + at : NULL;
  }
  return NULL;
}

static int
sfo_give(uint8_t *sfo, size_t size, int user, uint64_t account) {
  uint8_t *a = sfo_find(sfo, size, "ACCOUNT_ID", 8), *u = sfo_find(sfo, size, "USER_ID", 4);
  if(!u && (u = sfo_find(sfo, size, "PARAMS", 8))) u += 4;
  if(!a || !u) return -1;
  for(int i = 0; i < 8; i++) a[i] = (uint8_t)(account >> 8 * i);
  for(int i = 0; i < 4; i++) u[i] = (uint8_t)((uint32_t)user >> 8 * i);
  return 0;
}

/* ---- opening an image ---- */

static int stuck;   /* one that wouldn't close */

static int
part_open(const char *folder, const char *part, int ps4) {
  char from[PATH], to[PATH], key[PATH], name[110];
  if(image_left() && image_close()) stuck = 1;
  if(stuck || image_left() || fresh(OPEN) || fresh(POINT) || join(from, folder, part) || join(to, OPEN, part) || copy_file(from, to)) return -1;
  chmod(to, 0755);
  if(ps4) {
    snprintf(name, sizeof(name), "%s.bin", part + 6);
    if(join(from, folder, name) || join(key, OPEN, name) || copy_file(from, key)) return -1;
  }
  return image_open(to, ps4 ? key : NULL);
}

/* `keep`: what changed takes the image's place. */
static int
part_close(const char *folder, const char *part, int keep) {
  char from[PATH], to[PATH];
  struct stat st;
  int rc = image_close();
  if(rc) stuck = 1;   /* (still being written, perhaps: not to be copied) */
  else if(keep) {
    mode_t mode = 0644;
    if(join(from, OPEN, part) || join(to, folder, part)) rc = -1;
    else {
      if(!stat(to, &st)) mode = st.st_mode & 0777;
      chmod(from, mode);
      rc = copy_file(from, to);
    }
  }
  if(!stuck) fresh(OPEN);
  return rc;
}

/* The game's files in one image, over those in another of the same name. */
static int
part_files(const char *from, const char *to, const char *part, int ps4, const char **why) {
  char path[PATH];
  struct stat st;
  uint64_t need = 0, all = 0, own = 0;
  if(fresh(FILES) || part_open(from, part, ps4)) return -1;
  int bad = tree(COPY, POINT, FILES, 0, NULL, 0);
  if(part_close(from, part, 0) || bad || tree(WEIGH, FILES, NULL, 1, &need, 0) || part_open(to, part, ps4)) return -1;
  bad = tree(WEIGH, POINT, NULL, 0, &own, 0) || tree(WEIGH, POINT, NULL, 1, &all, 0) || join(path, to, part) || stat(path, &st);
  if(!bad && need + (all - own) > (uint64_t)st.st_size) {
    *why = "This profile's save was created smaller and the other one doesn't fit in it. Play a bit more on it, save and try again.";
    bad = 1;
  }
  bad = bad || tree(EMPTY, POINT, NULL, 0, NULL, 0) || tree(COPY, FILES, POINT, 0, NULL, 0);
  return part_close(to, part, !bad) || bad ? -1 : 0;
}

/* ---- the console's list of a user's saves ---- */

static int
list_remove(int user, const char *title, int ps4, const char *part) {
  char path[PATH];
  list_of(path, user, ps4);
  sqlite3 *db = db_open(path, SQLITE_OPEN_READWRITE);
  sqlite3_stmt *s = db_ask(db, "DELETE FROM savedata WHERE title_id=?1 AND dir_name=?2", title, part + 6);
  int rc = s && sqlite3_step(s) == SQLITE_DONE ? 0 : -1;
  sqlite3_finalize(s);
  sqlite3_close(db);
  return rc;
}

/* A save's line in the list it comes from, in the user's: the columns both have. */
static int
list_add(const source_t *from, int to, uint64_t account, const char *title, const char *part, int ps4) {
  char path[PATH], source[PATH + 24], sql[4096] = "", names[1500] = "", values[1700] = "";
  size_t a = 0, b = 0;
  int rc = -1, whose = 0;
  list_of(path, to, ps4);
  sqlite3 *db = db_open(path, SQLITE_OPEN_READWRITE | SQLITE_OPEN_URI);
  snprintf(source, sizeof(source), "file:%s?mode=ro", from->list);
  sqlite3_stmt *s = db_ask(db, "ATTACH ?1 AS de", source, NULL);
  int joined = s && sqlite3_step(s) == SQLITE_DONE;
  sqlite3_finalize(s);
  s = joined ? db_ask(db, "SELECT m.name FROM pragma_table_info('savedata', 'main') m JOIN pragma_table_info('savedata', 'de') d ON m.name = d.name", NULL, NULL) : NULL;
  while(s && sqlite3_step(s) == SQLITE_ROW) {
    const char *c = (const char *)sqlite3_column_text(s, 0);
    if(!c || strlen(c) > 60 || strchr(c, '"') || !strcmp(c, "id") || a + 70 > sizeof(names) || b + 70 > sizeof(values)) continue;
    whose += !strcmp(c, "user_id") || !strcmp(c, "account_id");
    a += (size_t)snprintf(names + a, sizeof(names) - a, "%s\"%s\"", a ? "," : "", c);
    b += (size_t)snprintf(values + b, sizeof(values) - b, from->own ? "%s\"%s\"" : !strcmp(c, "user_id") ? "%s?3" : !strcmp(c, "account_id") ? "%s?4" :
                          !strcmp(c, "cloud_revision") || !strcmp(c, "faked_owner") ? "%s0" : !strcmp(c, "cloud_icon_url") ? "%s''" : "%s\"%s\"", b ? "," : "", c);
  }
  sqlite3_finalize(s);
  if((whose == 2 || (from->own && a)) && !list_remove(to, title, ps4, part)) {   /* (a line left from a save that is gone) */
    snprintf(sql, sizeof(sql), "INSERT INTO main.savedata (%s) SELECT %s FROM de.savedata WHERE title_id=?1 AND dir_name=?2 LIMIT 1", names, values);
    if((s = db_ask(db, sql, title, part + 6))) {
      if(!from->own) {
        sqlite3_bind_int64(s, 3, to);
        sqlite3_bind_int64(s, 4, (sqlite3_int64)account);
      }
      if(sqlite3_step(s) == SQLITE_DONE && sqlite3_changes(db) == 1) rc = 0;
    }
    sqlite3_finalize(s);
  }
  if(rc) note("saves: list of %d: %s", to, db ? sqlite3_errmsg(db) : "did not open");
  sqlite3_close(db);
  return rc;
}

/* A save's picture: only looks, so nothing fails by it. */
static void
bring_picture(const source_t *from, int to, const char *title, const char *part, int ps4) {
  char a[PATH], b[PATH];
  source_t own;
  source_of(&own, to, title, ps4);
  if(picture_of(a, from->pictures, part) || picture_of(b, own.pictures, part) || !exists(a)) return;
  char *end = strrchr(b, '/');
  for(char *p = strstr(b, "/savedata_"); p && (p = strchr(p + 1, '/'));) {
    *p = 0;
    mkdir(b, 0777);
    *p = '/';
    if(p == end) break;
  }
  copy_file(a, b);
}

/* A whole PS5 image, made the other user's. */
static int
part_whole(const source_t *from, int to, uint64_t account, const char *title, const char *part, const char *folder) {
  char a[PATH], image[PATH], inside[PATH];
  uint8_t *block = big_new(2 * BLOCK), *check = block ? block + BLOCK : NULL;
  int rc = -1, has;
  if(block && !join(a, from->folder, part) && !join(image, folder, part) && !copy_file(a, image) && (has = block_call(image, block, 0)) >= 0 &&
     !part_open(folder, part, 0)) {
    size_t size = 0;
    uint32_t at = le32(block + 16), length = le32(block + 12);
    snprintf(inside, sizeof(inside), POINT "/sce_sys/param.sfo");
    uint8_t *sfo = load(inside, 1 << 20, &size);
    int in_file = sfo && !sfo_give(sfo, size, to, account), in_block = 0;
    if(has) in_block = at >= HEAD && at < BLOCK && length <= BLOCK - at && !sfo_give(block + at, length, to, account);
    /* (with a block, the file is often only zeros) */
    int bad = has ? !in_block : !in_file;
    if(!bad && in_file) bad = write_over(inside, (const char *)sfo, size);
    big_free(sfo);
    if(!part_close(folder, part, !bad && in_file) && !bad) {
      rc = 0;
      if(has) rc = block_call(image, block, 1) == 1 && block_call(image, check, 0) == 1 && le32(check + 12) == length && le32(check + 16) == at &&
                   !memcmp(block + at, check + at, length) ? 0 : -1;
      if(!rc) rc = list_add(from, to, account, title, part, 0);
    }
    note("saves: %s from %d to %d: block %d, file %d: %s", part, from->user, to, has, in_file, rc ? "failed" : "ok");
  }
  big_free(block);
  if(!rc) bring_picture(from, to, title, part, 0);
  return rc;
}

/* An image that is the user's already, as it is. */
static int
part_own(const source_t *from, int to, const char *title, const char *part, const char *folder, int ps4, int added) {
  char a[PATH], b[PATH], key[110];
  snprintf(key, sizeof(key), "%s.bin", part + 6);
  if(ps4 && (join(a, from->folder, key) || join(b, folder, key) || copy_file(a, b))) return -1;
  if(join(a, from->folder, part) || join(b, folder, part) || copy_file(a, b) || (added && list_add(from, to, 0, title, part, ps4))) return -1;
  bring_picture(from, to, title, part, ps4);
  return 0;
}

/* ---- keeping, and putting back ---- */

/* ponytail: every copy keeps what was there for good; drop the oldest if the room it takes ever matters */
static int
keep(int user, const char *title, int ps4, const char *folder, const part_t *added, int count, char out[PATH]) {
  char all[PATH], half[PATH], to[PATH], a[PATH], b[PATH];
  uint32_t when = (uint32_t)time(NULL);
  snprintf(all, sizeof(all), KEEP "/%08x-%s-%s", (unsigned)user, ps4 ? "ps4" : "ps5", title);
  mkdir(KEEP, 0777), mkdir(all, 0777);
  if(!kept_of(half, user, title, ps4)) {   /* always after the one before, whatever the clock says */
    uint32_t last = (uint32_t)strtoul(strrchr(half, '/') + 1, NULL, 16);
    if(when <= last) when = last + 1;
  }
  snprintf(out, PATH, "%.500s/%08x", all, when);
  if(join(half, all, "meio") || fresh(half) || join(to, half, "arquivos") || mkdir(to, 0777) || join(a, half, "novos.txt")) return -1;
  FILE *f = fopen(a, "w");
  if(!f) return -1;
  for(int i = 0; i < count; i++) fprintf(f, "%s\n", added[i].name);
  int bad = fflush(f) || fsync(fileno(f));
  bad |= fclose(f) != 0;
  DIR *d = opendir(folder);
  struct dirent *e;
  while(!bad && d && (e = readdir(d))) {
    struct stat st;
    if(join(a, folder, e->d_name) || join(b, to, e->d_name) || stat(a, &st)) bad = 1;
    else if(S_ISREG(st.st_mode)) bad = copy_file(a, b);
  }
  if(d) closedir(d);
  return bad || rename(half, out) ? -1 : 0;
}

static int
put_back(int user, const char *title, int ps4, const char *kept, const char *folder) {
  char from[PATH], a[PATH], b[PATH], part[96], key[110];
  source_t own;
  int bad = 0;
  source_of(&own, user, title, ps4);
  if(join(from, kept, "arquivos") || join(a, kept, "novos.txt")) return -1;
  DIR *d = opendir(from);
  struct dirent *e;
  bad = !d;
  while(d && (e = readdir(d))) {
    if(*e->d_name == '.') continue;
    char one[PATH];
    if(join(one, from, e->d_name) || join(b, folder, e->d_name) || copy_file(one, b)) bad = 1;
  }
  if(d) closedir(d);
  FILE *f = fopen(a, "r");
  bad |= !f;
  while(f && fscanf(f, "%95s", part) == 1) {
    if(strncmp(part, "sdimg_", 6) || strchr(part, '/') || join(b, folder, part)) continue;
    int there = exists(b);
    if(there && unlink(b)) bad = 1;
    if(there && list_remove(user, title, ps4, part)) bad = 1;
    snprintf(key, sizeof(key), "%s.bin", part + 6);
    if(ps4 && !join(b, folder, key)) unlink(b);
    if(!picture_of(b, own.pictures, part)) unlink(b);
  }
  if(f) fclose(f);
  rmdir(folder);   /* (only when there is nothing in it) */
  return bad ? -1 : 0;
}

static void
drop(const char *kept) {
  if(!tree(EMPTY, kept, NULL, 1, NULL, 0)) rmdir(kept);
}

/* ---- */

static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;

static int
ready(const char **why) {
  mkdir(SAVE_WORK, 0777);
  if(!stuck) return 0;
  *why = "A save was left open on the PS5. Restart the PS5 and try again.";
  return -1;
}

/* All the saves of a source over those of `to`, whose own are kept first. (With the lock held.) */
static int
bring(const source_t *from, int to, const char *title, int ps4, uint64_t account, const char **why) {
  char folder[PATH], kept[PATH], path[PATH];
  uint64_t bytes = 0, theirs = 0;
  struct stat st;
  int rc = -1, made = 0, missing = 0;
  *why = "Couldn't copy the save. Nothing changed on the profile.";
  part_t *parts = big_new(2 * MOST_PARTS * sizeof(part_t)), *added = parts ? parts + MOST_PARTS : NULL;
  if(!parts) return -1;
  double begin = (double)time(NULL);
  folder_of(folder, to, title, ps4);
  int count = parts_of(from->folder, parts, &bytes, NULL);
  parts_of(folder, NULL, &theirs, NULL);
  for(int i = 0; i < count; i++) if(join(path, folder, parts[i].name) || !exists(path)) added[missing++] = parts[i];
  list_of(path, to, ps4);
  if(ready(why)) goto end;
  if(!count) *why = "There is no save left to copy for this game.";
  else if(count == MOST_PARTS) *why = "This game has too many saves to copy here.";
  else if(ps4 && missing && !from->own) *why = "In PS4 games, the receiving profile must already have the same saves. Open the game on it, save in the same slots and try again.";
  else if(missing && !exists(path)) *why = ps4 ? "The receiving profile has no PS4 saves yet. Open a PS4 game on it, save and try again." :
                                                 "The receiving profile has no PS5 saves yet. Open a PS5 game on it, save and try again.";
  else if(room(SAVE_WORK) < 3 * bytes + theirs + ((uint64_t)64 << 20)) *why = "Not enough space on the PS5 to copy safely.";
  else rc = 0;
  if(rc) goto end;
  rc = -1;
  if(keep(to, title, ps4, folder, added, missing, kept)) {
    *why = "Couldn't keep the save the profile has now, so nothing was changed.";
    goto end;
  }
  if(!exists(folder)) {
    char *last = strrchr(folder, '/');   /* the games' folder, for a user's first */
    *last = 0;
    mkdir(folder, 0777);
    *last = '/';
    made = !mkdir(folder, 0777);
    if(made && !stat(from->folder, &st)) chmod(folder, st.st_mode & 0777);
  }
  rc = 0;
  for(int i = 0; i < count && !rc; i++) {
    int whole = 0;
    for(int k = 0; k < missing; k++) whole |= !strcmp(added[k].name, parts[i].name);
    rc = from->own ? part_own(from, to, title, parts[i].name, folder, ps4, whole) : whole ? part_whole(from, to, account, title, parts[i].name, folder) :
         part_files(from->folder, folder, parts[i].name, ps4, why);
    if(rc) note("saves: stopped at %s", parts[i].name);
  }
  if(!stuck) fresh(FILES);
  if(rc) {
    if(put_back(to, title, ps4, kept, folder)) *why = "The copy failed halfway. Open this game on the receiving profile and choose Go back to the previous save.";
    else drop(kept);
  }
end:
  note("saves: %s from %d%s to %d, %d parts (%d new), %llu KiB: %s, %.0f s", title, from->user, from->own ? " (backup)" : "", to, count, missing,
       (unsigned long long)(bytes >> 10), rc ? *why : "ok", (double)time(NULL) - begin);
  big_free(parts);
  return rc;
}

int
saves_copy(int from, int to, const char *title, int ps4, uint64_t account, const char **why) {
  source_t source;
  *why = "Couldn't copy the save. Nothing changed on the profile.";
  if(from == to || !good_title(title)) return -1;
  source_of(&source, from, title, ps4);
  pthread_mutex_lock(&one);
  int rc = bring(&source, to, title, ps4, account, why);
  pthread_mutex_unlock(&one);
  return rc;
}

int
saves_undo(int user, const char *title, int ps4, const char **why) {
  char kept[PATH], folder[PATH];
  int rc = -1;
  *why = "There is no kept save for this game.";
  if(!good_title(title)) return -1;
  pthread_mutex_lock(&one);
  if(!ready(why) && !kept_of(kept, user, title, ps4)) {
    folder_of(folder, user, title, ps4);
    mkdir(folder, 0777);
    rc = put_back(user, title, ps4, kept, folder);
    if(rc) *why = "Couldn't go back to the previous save. It is still kept.";
    else drop(kept);
  }
  note("saves: undo %s of %d: %s", title, user, rc ? *why : "ok");
  pthread_mutex_unlock(&one);
  return rc;
}

/* ---- backups: <id>/{quem.txt, ps5-<game>/{conteudo.txt, the images, savedata.db, pictures}} ---- */

static const char no_drive[] = "Connect a USB drive to the PS5. It has to be exFAT or FAT32.";

static int
good_id(const char *id) {   /* 2026-12-26-143055 */
  if(strlen(id) != 17) return 0;
  for(int i = 0; i < 17; i++) if(i == 4 || i == 7 || i == 10 ? id[i] != '-' : id[i] < '0' || id[i] > '9') return 0;
  return 1;
}

typedef struct { long long when; int user; uint64_t account; char name[64]; } owner_t;

static int
owner_of(const char *folder, owner_t *o) {
  char path[PATH];
  unsigned long long account;
  int version = 0;
  FILE *f = join(path, folder, "quem.txt") ? NULL : fopen(path, "r");
  int ok = f && fscanf(f, "%d %lld %d %llx\n%63[^\n]", &version, &o->when, &o->user, &account, o->name) == 5 && version == 1 && readable(o->name);
  if(f) fclose(f);
  if(ok) o->account = account;
  return ok ? 0 : -1;
}

int
backup_find(const char *id, char folder[BACKUP_PATH], char name[64]) {
  char usb[32];
  owner_t o;
  if(!good_id(id) || usb_find(usb)) return -1;
  snprintf(folder, BACKUP_PATH, "%s/VeyraManager/%s", usb, id);
  if(owner_of(folder, &o)) return -1;
  if(name) memcpy(name, o.name, 64);
  return 0;
}

int
backup_new(int user, uint64_t account, const char *name, char id[BACKUP_ID], char folder[BACKUP_PATH], const char **why) {
  char usb[32], path[PATH];
  time_t when = time(NULL);
  struct tm t;
  *why = no_drive;
  if(usb_find(usb)) return -1;
  *why = "Couldn't write to the USB drive. Does it have free space, and is it not write-protected?";
  snprintf(path, sizeof(path), "%s/VeyraManager", usb);
  if(mkdir(path, 0777) && errno != EEXIST) return -1;
  do {   /* (never into one that is there) */
    if(!gmtime_r(&when, &t) || !strftime(id, BACKUP_ID, "%Y-%m-%d-%H%M%S", &t)) return -1;
    snprintf(folder, BACKUP_PATH, "%s/VeyraManager/%s", usb, id);
  } while(exists(folder) && ++when);
  if(mkdir(folder, 0777) || join(path, folder, "quem.txt")) return -1;
  FILE *f = fopen(path, "w");
  int bad = !f || fprintf(f, "1 %lld %d %llx\n%s\n", (long long)when, user, (unsigned long long)account, name) < 0 || fflush(f) || flushed(fileno(f));
  if(f && fclose(f)) bad = 1;
  note("backup %s of %d: %s", folder, user, bad ? "failed" : "open");
  if(!bad) return 0;
  drop(folder);
  return -1;
}

/* What the console calls a game: `rows` is a list with a line of it, or NULL. */
static void
name_of_game(const char *title, sqlite3 *rows, char out[161]) {
  sqlite3 *apps = db_open(APPS_DB, SQLITE_OPEN_READONLY);
  const char *ask[] = {"SELECT titleName FROM tbl_contentinfo WHERE titleId=?1", "SELECT main_title FROM savedata WHERE title_id=?1"};
  *out = 0;
  for(int i = 0; i < 2 && !*out; i++) {
    sqlite3_stmt *s = db_ask(i ? rows : apps, ask[i], title, NULL);
    if(s && sqlite3_step(s) == SQLITE_ROW) db_raw(s, 0, out);
    sqlite3_finalize(s);
  }
  sqlite3_close(apps);
  for(char *p = out; *p; p++) if((unsigned char)*p < 0x20) *p = ' ';
  if(!*out) snprintf(out, 161, "%s", title);
}

/* One file into a backup, and its line in the backup's own list. */
static int
pack(FILE *contents, const char *from, const char *folder, const char *name) {
  char to[PATH];
  struct stat st;
  uint32_t sum = 0;
  if(join(to, folder, name) || stat(from, &st) || copy_bytes(from, to, &sum)) return -1;
  return fprintf(contents, "%08x %o %s\n", sum, st.st_mode & 0777, name) < 0 ? -1 : 0;
}

int
backup_put(int user, const char *title, int ps4, const char *id, const char **why) {
  char folder[BACKUP_PATH], half[PATH], whole[PATH], path[PATH], name[200], sql[128];
  uint64_t bytes = 0;
  source_t from;
  *why = "Couldn't make the backup.";
  if(!good_title(title)) return -1;
  if(backup_find(id, folder, NULL)) {
    *why = no_drive;
    return -1;
  }
  part_t *parts = big_new(MOST_PARTS * sizeof(part_t));
  if(!parts) return -1;
  pthread_mutex_lock(&one);
  mkdir(SAVE_WORK, 0777);
  source_of(&from, user, title, ps4);
  int count = parts_of(from.folder, parts, &bytes, NULL), bad = 1;
  snprintf(name, sizeof(name), "%s-%s", ps4 ? "ps4" : "ps5", title);
  if(!count) *why = "This profile no longer has a save for this game.";
  else if(count == MOST_PARTS) *why = "This game has too many saves to keep here.";
  else if(room(folder) < bytes + ((uint64_t)32 << 20)) *why = "Not enough space on the USB drive.";
  else bad = join(half, folder, "meio") || join(whole, folder, name) || exists(whole) || fresh(half) || join(path, half, "conteudo.txt");
  if(!bad) {
    /* its lines of the console's list, for a save that isn't there any more when it comes back */
    unlink(LIST);
    sqlite3 *db = db_open(LIST, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_URI);
    char source[PATH + 24];
    snprintf(source, sizeof(source), "file:%s?mode=ro", from.list);
    sqlite3_stmt *s = db_ask(db, "ATTACH ?1 AS de", source, NULL);
    int listed = s && sqlite3_step(s) == SQLITE_DONE;
    sqlite3_finalize(s);
    snprintf(sql, sizeof(sql), "CREATE TABLE main.savedata AS SELECT * FROM de.savedata WHERE title_id='%s'", title);   /* (good_title) */
    listed = listed && sqlite3_exec(db, sql, NULL, NULL, NULL) == SQLITE_OK;
    if(!listed) note("backup: list of %d: %s", user, db ? sqlite3_errmsg(db) : "did not open");
    name_of_game(title, listed ? db : NULL, name);
    sqlite3_close(db);

    FILE *f = fopen(path, "w");
    bad = !f || fprintf(f, "%s\n", name) < 0 || (listed && pack(f, LIST, half, "savedata.db"));
    for(int i = 0; i < count && !bad; i++) {
      bad = join(path, from.folder, parts[i].name) || pack(f, path, half, parts[i].name);
      snprintf(name, sizeof(name), "%s.bin", parts[i].name + 6);
      if(ps4 && !bad) bad = join(path, from.folder, name) || pack(f, path, half, name);
      snprintf(name, sizeof(name), "%s_icon0.png", parts[i].name + 6);
      if(!bad && !join(path, from.pictures, name) && exists(path)) bad = pack(f, path, half, name);
    }
    bad = bad || fprintf(f, "fim\n") < 0 || fflush(f) || flushed(fileno(f));
    if(f && fclose(f)) bad = 1;
    bad = bad || rename(half, whole);
    if(bad) {
      note("backup: error %d", errno);
      *why = exists(folder) ? "Couldn't write to the USB drive." : "The USB drive was disconnected.";
      drop(half);
    }
    unlink(LIST);
  }
  note("backup: %s of %d in %s, %d parts, %llu KiB: %s", title, user, id, count, (unsigned long long)(bytes >> 10), bad ? *why : "ok");
  pthread_mutex_unlock(&one);
  big_free(parts);
  return bad ? -1 : 0;
}

int
backup_get(int user, const char *title, int ps4, uint64_t account, const char *id, const char **why) {
  char folder[BACKUP_PATH], name[200], whole[PATH], a[PATH], b[PATH], line[256];
  uint64_t bytes = 0;
  owner_t o;
  source_t from = {.folder = STAGE, .list = STAGE "/savedata.db", .pictures = STAGE};
  *why = "Couldn't restore. Nothing changed on the profile.";
  if(!good_title(title)) return -1;
  if(backup_find(id, folder, NULL) || owner_of(folder, &o)) {
    *why = "Couldn't find this backup. Is the USB drive connected?";
    return -1;
  }
  snprintf(name, sizeof(name), "%s-%s", ps4 ? "ps4" : "ps5", title);
  if(join(whole, folder, name) || join(a, whole, "conteudo.txt")) return -1;
  pthread_mutex_lock(&one);
  mkdir(SAVE_WORK, 0777);
  int rc = -1, count = parts_of(whole, NULL, &bytes, NULL), tried = 0, sound = 0, ended = 0;
  FILE *f = fopen(a, "r");
  if(!f || !count) *why = "This game is not in the backup.";
  else if(room(SAVE_WORK) < 4 * bytes + ((uint64_t)64 << 20)) *why = "Not enough space on the PS5 to restore safely.";
  else tried = 1, sound = !fresh(STAGE) && fgets(line, sizeof(line), f);   /* (the game's name) */
  while(sound && !ended && fgets(line, sizeof(line), f)) {
    unsigned want, mode;
    uint32_t sum = 0;
    line[strcspn(line, "\n")] = 0;
    if((ended = !strcmp(line, "fim"))) break;
    sound = sscanf(line, "%8x %o %199[^\n]", &want, &mode, name) == 3 && !strchr(name, '/') && *name != '.' && !join(a, whole, name) && !join(b, STAGE, name) &&
            !copy_bytes(a, b, &sum) && sum == want && !chmod(b, (mode & 0777) | 0600);
    if(!sound) note("backup: %s does not match", line);
  }
  if(f) fclose(f);
  if(sound && ended && parts_of(STAGE, NULL, NULL, NULL) == count) {
    from.user = o.user, from.own = o.user == user && o.account == account;
    rc = bring(&from, user, title, ps4, account, why);
  } else if(tried) *why = exists(whole) ? "This game's backup is damaged on the USB drive. Nothing changed on the profile." : "The USB drive was disconnected. Nothing changed on the profile.";
  fresh(STAGE);
  note("backup: %s from %s to %d: %s", title, id, user, rc ? *why : "ok");
  pthread_mutex_unlock(&one);
  return rc;
}

static int
latest_first(const void *a, const void *b) {
  return strcmp(b, a);
}

size_t
backup_list(char *out, size_t cap) {
  enum { MOST = 200 };
  static char ids[MOST][BACKUP_ID];
  char usb[32], all[64], folder[BACKUP_PATH], path[PATH], name[200], safe[400];
  int count = 0, some = 0;
  if(usb_find(usb)) return (size_t)snprintf(out, cap, "{\"usb\":false,\"livre\":0,\"backups\":[]}");
  snprintf(all, sizeof(all), "%s/VeyraManager", usb);
  size_t n = (size_t)snprintf(out, cap, "{\"usb\":true,\"livre\":%llu,\"backups\":[", (unsigned long long)(room(usb) >> 10));
  pthread_mutex_lock(&one);
  DIR *d = opendir(all);
  struct dirent *e;
  while(d && count < MOST && (e = readdir(d))) if(good_id(e->d_name)) memcpy(ids[count++], e->d_name, 18);
  if(d) closedir(d);
  qsort(ids, (size_t)count, BACKUP_ID, latest_first);
  for(int i = 0; i < count && n + 8192 < cap; i++) {
    owner_t o;
    size_t begin = n;
    int games = 0;
    snprintf(folder, sizeof(folder), "%s/%s", all, ids[i]);
    if(owner_of(folder, &o)) continue;
    int looks = !join(path, folder, "perfil.txt") && exists(path);
    long long now = (long long)time(NULL);
    quoted(safe, sizeof(safe), o.name);
    n += (size_t)snprintf(out + n, cap - n, "%s{\"id\":\"%s\",\"idade\":%lld,\"usuario\":%d,\"nome\":\"%s\",\"perfil\":%s,\"jogos\":[", some ? "," : "", ids[i],
                          now > o.when ? now - o.when : 0, o.user, safe, looks ? "true" : "false");
    d = opendir(folder);
    while(d && n + 4096 < cap && (e = readdir(d))) {
      uint64_t bytes = 0;
      int ps4 = !strncmp(e->d_name, "ps4-", 4), parts;
      if((!ps4 && strncmp(e->d_name, "ps5-", 4)) || !good_title(e->d_name + 4) || join(path, folder, e->d_name) || !(parts = parts_of(path, NULL, &bytes, NULL))) continue;
      FILE *f = snprintf(name, sizeof(name), "%s/conteudo.txt", e->d_name) > 0 && !join(path, folder, name) ? fopen(path, "r") : NULL;
      if(!f || !fgets(name, sizeof(name), f)) *name = 0;
      if(f) fclose(f);
      name[strcspn(name, "\n")] = 0;
      if(!*name || !readable(name)) snprintf(name, sizeof(name), "%s", e->d_name + 4);
      quoted(safe, sizeof(safe), name);
      n += (size_t)snprintf(out + n, cap - n, "%s{\"id\":\"%s\",\"ps4\":%s,\"nome\":\"%s\",\"partes\":%d,\"kib\":%llu}", games++ ? "," : "", e->d_name + 4,
                            ps4 ? "true" : "false", safe, parts, (unsigned long long)(bytes >> 10));
    }
    if(d) closedir(d);
    if(games || looks) {
      n += (size_t)snprintf(out + n, cap - n, "]}");
      some++;
    } else n = begin;   /* (one that failed at its first game) */
  }
  pthread_mutex_unlock(&one);
  return n + (size_t)snprintf(out + n, cap - n, "]}");
}
