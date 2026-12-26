/* Puts the app this program carries on the console's disk, attaches it where the system looks for apps, and has the
   system's own installer add its icon, among the media apps (param.json says so: build.sh). From VeyraThemes' installer
   the first part; the rest is how PS5Upload (register.c) and LiveShell Engine (liveshell_tile.cpp), both GPL-3.0, do it. Only the path functions of the console's own libraries are used (open, mkdir,
   rename ...): the SDK's openat, mkdirat and the like return a failure as if it were a result.
   SPDX-License-Identifier: GPL-3.0-or-later */

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "foto.h"
#include "inflate.h"
#include "instalar.h"
#include "saves.h"

#define OURS   DATA "/veyra-manager"
#define HOME   OURS "/app"   /* (not a folder that ShadowMountPlus looks into) */
#define TARGET HOME "/" TITLE
/* The same disk as HOME, so that a finished folder moves there at once. */
#define STAGE  DATA "/.veyra-manager-install"

/* pack.py's file: the size (APP_SIZE) and the CRC-32 of what follows, deflated; that is, for each file, the length of its path
   (2 bytes), the path, its size (4 bytes) and its bytes. */
__asm__(".section .rodata\n.balign 16\n.globl app_data\napp_data:\n.incbin \"" APP_DATA "\"\n.globl app_data_end\napp_data_end:\n.previous\n");
extern const uint8_t app_data[], app_data_end[];

static uint32_t
number(const uint8_t *p, int bytes) {
  uint32_t v = 0;
  for(int i = 0; i < bytes; i++) v |= (uint32_t)p[i] << (8 * i);
  return v;
}

static uint32_t
crc32(const uint8_t *p, size_t n) {
  uint32_t c = ~0u;
  while(n--) {
    c ^= *p++;
    for(int k = 0; k < 8; k++) c = c >> 1 ^ (0xedb88320u & -(c & 1));
  }
  return ~c;
}

/* The app's files, unpacked. */
static uint8_t *files;

static int
unpack(void) {
  size_t used;
  return inflate_raw(app_data + 8, (size_t)(app_data_end - app_data) - 8, &used, files, APP_SIZE, 32768) == APP_SIZE &&
         crc32(files, APP_SIZE) == number(app_data + 4, 4) ? 0 : -1;
}

/* The next file: 1 and its place, or 0 after the last. */
static int
next(const uint8_t **at, const uint8_t *end, char *path, size_t room, const uint8_t **data, uint32_t *size) {
  if(end - *at < 2) return 0;
  uint32_t length = number(*at, 2);
  if(length >= room || (size_t)(end - *at) < 6 + length) return 0;
  memcpy(path, *at + 2, length);
  path[length] = 0;
  *size = number(*at + 2 + length, 4);
  *data = *at + 6 + length;
  if((size_t)(end - *data) < *size) return 0;
  *at = *data + *size;
  return 1;
}

static int
folder(const char *path) {
  if(mkdir(path, 0777)) return errno == EEXIST ? 0 : -1;
  return chmod(path, 0777);   /* (whatever the umask: the app's updates and FTP write there too) */
}

/* The folders that hold `path`, from `base` (there already) down. */
static int
folders(const char *base, char *path) {
  for(char *slash = path + strlen(base) + 1; (slash = strchr(slash, '/')); *slash++ = '/') {
    *slash = 0;
    if(folder(path)) return -1;
  }
  return 0;
}

static int
write_file(const char *path, const uint8_t *data, size_t size) {
  int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0755), ok = fd >= 0;
  while(ok && size) {
    ssize_t n = write(fd, data, size < 1 << 20 ? size : 1 << 20);
    ok = n > 0;
    if(ok) {
      data += n;
      size -= (size_t)n;
    }
  }
  ok = ok && !fchmod(fd, 0755) && !fsync(fd);
  int why = errno;
  if(fd >= 0 && close(fd)) ok = 0;
  if(!ok && why) errno = why;
  return ok ? 0 : -1;
}

/* This program's files in `folder`, and the folders that are empty without them, up to `folder` itself. */
static void
clear(const char *base) {
  const uint8_t *at = files, *data;
  char name[256], path[512];
  uint32_t n;
  while(next(&at, files + APP_SIZE, name, sizeof(name), &data, &n)) {
    snprintf(path, sizeof(path), "%s/%s", base, name);
    unlink(path);
    for(char *slash; (slash = strrchr(path, '/')) && slash >= path + strlen(base);) {
      *slash = 0;
      if(rmdir(path)) break;   /* (not empty yet) */
    }
  }
}

/* Written whole beside its place, then moved there: a first install at once, an update file by file, as a running
   copy holds the folder. */
static int
install(int *update) {
  const uint8_t *at = files, *data;
  char name[256], path[512], to[512];
  uint32_t n;
  struct stat st;
  if(folder(OURS) || folder(HOME) || folder(STAGE)) return -1;
  while(next(&at, files + APP_SIZE, name, sizeof(name), &data, &n)) {
    snprintf(path, sizeof(path), STAGE "/" TITLE "/%s", name);
    if(folders(STAGE, path) || write_file(path, data, n)) return -1;
  }
  if(at != files + APP_SIZE) return -1;

  *update = !stat(TARGET, &st);
  if(!*update) return rename(STAGE "/" TITLE, TARGET);
  for(at = files; next(&at, files + APP_SIZE, name, sizeof(name), &data, &n);) {
    snprintf(path, sizeof(path), STAGE "/" TITLE "/%s", name);
    snprintf(to, sizeof(to), TARGET "/%s", name);
    if(folders(HOME, to) || rename(path, to)) return -1;
  }
  return 0;
}

int
app_install(const char *known) {
  char now[16] = "", was[16] = "";
  int update = 0, rc = -1;
  struct stat st;
  snprintf(now, sizeof(now), "%08x", (unsigned)number(app_data + 4, 4));
  FILE *f = fopen(known, "r");
  if(f) {
    if(!fgets(was, sizeof(was), f)) *was = 0;
    fclose(f);
  }
  if(!strcmp(now, was) && !stat(TARGET "/eboot.bin", &st)) return APP_SAME;
  errno = 0;
  if((files = big_new(APP_SIZE)) && !unpack()) {
    rc = install(&update);
    int why = errno;
    clear(STAGE "/" TITLE);
    rmdir(STAGE);
    errno = why;
  }
  big_free(files);
  files = NULL;
  if(rc) return APP_FAILED;
  if((f = fopen(known, "w"))) {
    fputs(now, f);
    fclose(f);
  }
  return update ? APP_UPDATED : APP_NEW;
}

/* ---- its icon ---- */

#ifdef __PROSPERO__
#include <stdint.h>
#include <sys/mount.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <ps5/kernel.h>

#define SYSTEM_APPS "/system_ex"
#define POINT  SYSTEM_APPS "/app/" TITLE
#define ICON_AT "/user/app/" TITLE
#define META_AT "/user/appmeta/" TITLE

#define TEXT(s) {(void *)(uintptr_t)(s), strlen(s) + 1}

/* The mount at exactly `path`: 0 and what it is. */
static int
mount_at(const char *path, struct statfs *out) {
  static struct statfs table[4096];
  int n = getfsstat(table, sizeof(table), MNT_NOWAIT), found = -1;
  for(int i = 0; i < n && i < 4096; i++) if(!strcmp(table[i].f_mntonname, path)) *out = table[found = i];   /* (the last is on top) */
  return found < 0 ? -1 : 0;
}

/* (The console's library that this program has lacks nmount and unmount.) */
static int
mount_over(const char *type, const char *from, const char *at, long flags) {
  struct iovec v[] = {TEXT("fstype"), TEXT(type), TEXT("fspath"), TEXT(at), TEXT("from"), TEXT(from)};
  return (int)syscall(SYS_nmount, v, 6, flags);
}

static int
attach(void) {
  struct statfs on;
  if(!mount_at(POINT, &on)) {
    if(strstr(on.f_mntfromname, "/veyra-manager/app/" TITLE) && exists(POINT "/eboot.bin")) return 0;
    if(strcmp(on.f_fstypename, "nullfs") || syscall(SYS_unmount, POINT, MNT_FORCE)) return -1;
  }
  int rc = mkdir(POINT, 0755);
  if(rc && errno == EROFS) {   /* (from system version 13 on) */
    int found = mount_at(SYSTEM_APPS, &on);
    note("app: %s passa a aceitar gravacao: %d", SYSTEM_APPS, found ? -1 : mount_over(on.f_fstypename, on.f_mntfromname, SYSTEM_APPS, MNT_UPDATE));
    rc = mkdir(POINT, 0755);
  }
  if(rc && errno != EEXIST) return -1;
  if(mount_over("nullfs", TARGET, POINT, 0)) return -1;
  if(exists(POINT "/eboot.bin")) return 0;
  syscall(SYS_unmount, POINT, MNT_FORCE);
  errno = ENOENT;
  return -1;
}

int
app_again(void) {
  struct statfs on;
  if(!mount_at(POINT, &on) && exists(POINT "/eboot.bin")) return 0;
  return attach() ? -1 : 1;
}

/* 1 when the file was another, 0 when it was the same, -1 when it failed. */
static int
bring(const char *from, const char *to) {
  size_t n, m = 0;
  uint8_t *now = load(from, 8 << 20, &n), *was = exists(to) ? load(to, 8 << 20, &m) : NULL;
  int rc = !now || !n ? -1 : was && m == n && !memcmp(was, now, n) ? 0 : write_file(to, now, n) ? -1 : 1;
  big_free(now), big_free(was);
  return rc;
}

static struct {
  int (*init)(void), (*end)(void);
  int (*one)(const char *title, const char *root, void *zero);
  int (*all)(void *zero);
  int (*there)(const char *title, int *yes);
} installer;

/* Loaded only when needed: at the start of a program it has hung some versions of the system (PS5Upload). */
static int
find_installer(void) {
  static const char library[] = "libSceAppInstUtil.sprx";
  uint32_t kernel = 0, h = 0;
  int (*start)(const char *, size_t, const void *, uint32_t, void *, int *) = NULL;
  if(kernel_dynlib_handle(-1, library, &h) || !h) {
    const char *const kernels[] = {"libkernel_web.sprx", "libkernel.sprx", "libkernel_sys.sprx"};
    for(int i = 0; i < 3 && !start; i++)
      if(!kernel_dynlib_handle(-1, kernels[i], &kernel) && kernel) start = (int (*)(const char *, size_t, const void *, uint32_t, void *, int *))kernel_dynlib_dlsym(-1, kernel, "sceKernelLoadStartModule");
    int said = 0, id = start ? start("/system/common/lib/libSceAppInstUtil.sprx", 0, NULL, 0, NULL, &said) : -1;
    note("app: instalador do sistema 0x%08x", (unsigned)id);
    if(id < 0 || kernel_dynlib_handle(-1, library, &h) || !h) return -1;
  }
  installer.init = (int (*)(void))kernel_dynlib_dlsym(-1, h, "sceAppInstUtilInitialize");
  installer.end = (int (*)(void))kernel_dynlib_dlsym(-1, h, "sceAppInstUtilTerminate");
  installer.one = (int (*)(const char *, const char *, void *))kernel_dynlib_dlsym(-1, h, "sceAppInstUtilAppInstallTitleDir");
  installer.all = (int (*)(void *))kernel_dynlib_dlsym(-1, h, "sceAppInstUtilAppInstallAll");
  installer.there = (int (*)(const char *, int *))kernel_dynlib_dlsym(-1, h, "sceAppInstUtilAppExists");
  note("app: instalador: um %d, todos %d, existe %d", installer.one != NULL, installer.all != NULL, installer.there != NULL);
  return installer.init && installer.end && (installer.one || installer.all) ? 0 : -1;
}

/* 1 yes, 0 no, -1 not known. */
static int
has_icon(void) {
  int yes = 0;
  return installer.there && !installer.there(TITLE, &yes) ? yes != 0 : -1;
}

/* ponytail: where only the call for every app is left (13.60 on), icons and names other programs changed go back to the games'
   own; so it is made once, when ours is missing. */
static int
ask_installer(void) {
  int rc = installer.init();
  if(rc) return rc;
  rc = -1;
  if(installer.one) rc = installer.one(TITLE, "/user/app/", NULL);
  if(rc && (unsigned)rc != 0x80990002u && installer.all) rc = installer.all(NULL);   /* (that one: it was there already) */
  int there = has_icon();
  note("app: registro 0x%08x, icone %d", (unsigned)rc, there);
  installer.end();
  return !rc || (unsigned)rc == 0x80990002u || there == 1 ? 0 : rc;
}

int
app_show(const char *known, int *code) {
  static const char *const names[] = {"param.json", "icon0.png", "pic1.dds"};   /* (the last: on the screen while the app starts, black without it) */
  char from[128], to[128];
  int changed = 0, bad = 0, there = -1;
  *code = 0;
  mkdir("/user/appmeta", 0777);
  bad = folder(ICON_AT) || folder(ICON_AT "/sce_sys") || folder(META_AT);
  for(int i = 0; i < 3 && !bad; i++) {
    int rc;
    snprintf(from, sizeof(from), TARGET "/sce_sys/%s", names[i]);
    snprintf(to, sizeof(to), ICON_AT "/sce_sys/%s", names[i]);
    if((rc = bring(from, to)) < 0) bad = 1;
    changed |= rc;
    snprintf(to, sizeof(to), META_AT "/%s", names[i]);
    if(bring(from, to) < 0) bad = 1;
  }
  if(!bad) bad = bring(TARGET "/sce_sys/icon0.png", ICON_AT "/icon0.png") < 0;
  if(bad || attach()) {
    *code = errno;
    note("app: %s, erro %d", bad ? "arquivos do icone" : "ligar a pasta", *code);
    return APP_FAILED;
  }
  if(find_installer()) return APP_FAILED;
  if(!installer.init()) {
    there = has_icon();
    installer.end();
  }
  if(there < 0) there = exists(known);   /* (no way to ask: it was added once) */
  if(there && !(changed && installer.one)) return APP_SAME;
  if(ask_installer()) {   /* once more, as the part of the system that installs games */
    uint64_t own = kernel_get_ucred_authid(-1);
    kernel_set_ucred_authid(-1, 0x4801000000000013l);
    *code = ask_installer();
    for(int i = 0; i < 3 && own && kernel_get_ucred_authid(-1) != own; i++) kernel_set_ucred_authid(-1, own);
    if(*code) return APP_FAILED;
  }
  write_over(known, "1", 1);
  return there ? APP_SAME : APP_NEW;
}
#else   /* on the PC, for test.py */
int app_again(void) { return 0; }
int
app_show(const char *known, int *code) {
  *code = 0x80990001;
  if(!exists(TARGET "/eboot.bin") || exists(FAKE "/sem-icone")) return APP_FAILED;
  return exists(known) ? APP_SAME : write_over(known, "1", 1) ? APP_FAILED : APP_NEW;
}
#endif
