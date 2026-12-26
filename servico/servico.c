/* VeyraManager.elf: sent to an ELF loader (port 9021) each time the console is turned on. It installs the app
   (instalar.c), puts modulo.c inside the home screen, which shows each user the picture chosen for them, and stays to
   answer the app and the phone. The users' saves are saves.c's, their trophies
   trofeus.h's. Two more things of the console's own are changed, each only when asked for and with what was
   there kept first: a user's name, by the console's own functions, and their online.json, for the icon after it.
   SPDX-License-Identifier: GPL-3.0-or-later

   Entering the home screen follows AniketosHEN 2.0's injector (from OnionHEN's; GPL-3.0), whose loader, by John
   Törnblom, is in terceiros/. The users are found as LiveShell Engine (ZiZc3, GPL-3.0) finds them, and in the console's
   registry, whose numbers for a user's id and name are offact's (ps5-payload-dev, GPL-3.0) and OnionHEN's. */

#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "foto.h"
#include "instalar.h"
#include "saves.h"

#ifndef WORK   /* (test.py has its own) */
#define WORK  "/user/data/veyra-manager"
#define USERS_AT "/system_data/priv/home"
#define FACES_AT "/system_data/priv/cache/profile"
#define MARK  "/system_tmp/veyra-manager.pid"   /* the home screen's process that has the module; gone with a restart */
#define KLOG  "/dev/klog"
#define SETTLE 10       /* seconds a home screen is left alone first */
#define EARLY  120      /* a home screen that ends this soon after the module went in is counted against it */
#define CLOSED 5        /* and after the last app closed */
#define NOTICE 6        /* seconds to read that the screen is about to go black */
#define PICTURES_AT "/system_ex/vsh_asset/Sce.PlayStation.PUI_UI3.rco"   /* the home screen's own pictures */
#endif
#define PHOTOS  WORK "/fotos"   /* (modulo.c knows our pictures by this folder) */
#define CHOICES WORK "/perfis.txt"
#define KEPT    WORK "/originais"
#define LOG     WORK "/log.txt"
#define SAID    WORK "/console.txt"     /* what the system said lately: why an app did not open */
enum { PORT = 8097, MODULE_PORT = 9062, USERS = 16, MOST_PHOTOS = 200, MOST_BODY = 32 << 20, JOB_WAIT = 100 /* seconds the module has for an answer */ };

#define ASSET(id, file) \
  __asm__(".section .rodata\n.balign 16\n.globl " #id "\n" #id ":\n.incbin \"" file "\"\n.globl " #id "_end\n" #id "_end:\n.byte 0\n.previous\n"); \
  extern const uint8_t id[], id##_end[];
ASSET(module_elf, MODULE_FILE) ASSET(page_html, "pagina.html")

static volatile sig_atomic_t quitting;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER, converting = PTHREAD_MUTEX_INITIALIZER, writing = PTHREAD_MUTEX_INITIALIZER;

static double
seconds(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

void
note(const char *format, ...) {
  static double begin;
  static int lines;
  pthread_mutex_lock(&writing);
  if(!begin) {
    begin = seconds();
    rename(LOG, WORK "/log-anterior.txt");
  }
  FILE *f = lines < 5000 ? fopen(LOG, lines++ ? "a" : "w") : NULL;
  if(f) {
    va_list ap;
    fprintf(f, "[%7.1f] ", seconds() - begin);
    va_start(ap, format);
    vfprintf(f, format, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
  }
  pthread_mutex_unlock(&writing);
}

/* ---- the console (as in teste-animado, which ran on 14.23) ---- */

#ifdef __PROSPERO__
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/sysctl.h>
#include <sys/user.h>
#include <ps5/kernel.h>
#include <ps5/nid.h>
#include <aniketos/elfldr.h>
#include <aniketos/pt.h>
#include "entrada.h"

typedef struct {
  char unused[45];
  char message[3075];
} notify_request_t;
int sceKernelSendNotificationRequest(int, notify_request_t *, size_t, int);
int sceUserServiceInitialize(void *);
int sceUserServiceGetUserName(int, char *, size_t);
int sceUserServiceSetUserName(int, const char *);
int sceRegMgrGetInt(int, int *);
int sceRegMgrGetStr(int, char *, size_t);
int sceRegMgrGetBin(int, void *, size_t);
int sceRegMgrSetStr(int, const char *, size_t);
int sceSystemServiceGetAppIdOfRunningBigApp(void);

static void
show(const char *text) {
  static notify_request_t request;
  snprintf(request.message, sizeof(request.message), "%s", text);
  sceKernelSendNotificationRequest(0, &request, sizeof(request), 0);
  note("notice: %s", text);
}

#define OURS 0x4800000000010003ul   /* who may change another process (put_in) */
static uint64_t started_as;
static intptr_t own_root, own_jail, console_root;

static int
enter(void) {
  uint8_t caps[16];
  pid_t pid = getpid();
  memset(caps, 0xff, sizeof(caps));
  started_as = kernel_get_ucred_authid(pid);
  if(kernel_set_ucred_authid(pid, OURS) || kernel_set_ucred_caps(pid, caps) ||
     kernel_set_ucred_uid(pid, 0) || kernel_set_ucred_ruid(pid, 0)) return -1;
  own_root = kernel_get_proc_rootdir(pid);
  own_jail = kernel_get_proc_jaildir(pid);
  console_root = kernel_get_root_vnode();
  sceUserServiceInitialize(NULL);
  return !console_root || kernel_set_proc_rootdir(pid, console_root) || kernel_set_proc_jaildir(pid, console_root) ? -1 : 0;
}

/* The folders the process started with, back before it ends: the kernel lets go of those it finds. */
static void
leave(void) {
  if(!console_root || !own_root) return;
  if(own_jail != console_root) kernel_set_proc_jaildir(getpid(), own_jail);
  if(own_root != console_root) kernel_set_proc_rootdir(getpid(), own_root);
}

static unsigned firmware(void) { return (unsigned)kernel_get_fw_version() >> 16; }
static int signed_in_name(int user, char *out, size_t cap) { return sceUserServiceGetUserName(user, out, cap); }
static int set_signed_in_name(int user, const char *name) { return sceUserServiceSetUserName(user, name); }
/* The whole process as somebody else: 0 itself, 1 who the loader started, 2 who ps5upload is when it reads the registry. */
static void
become(int who) {
  uint64_t id = who == 2 ? 0x4800000000000006ul : who == 1 && started_as ? started_as : OURS;
  for(int i = 0; i < 3 && kernel_get_ucred_authid(getpid()) != id; i++) kernel_set_ucred_authid(getpid(), id);
}
/* The registry's place `at` (0 to 15) of a user; below 0 when it says nothing. A name is written with its field's whole size, 17, zeros included. */
static int place_user(int at, int *user) { return sceRegMgrGetInt(0x7800100 + at * 0x10000, user); }
static int place_name(int at, char *out, size_t cap) { return sceRegMgrGetStr(0x7800200 + at * 0x10000, out, cap); }
static int place_account(int at, uint64_t *account) { return sceRegMgrGetBin(0x7800500 + at * 0x10000, account, 8); }
static int set_place_name(int at, const char field[17]) { return sceRegMgrSetStr(0x7800200 + at * 0x10000, field, 17); }

typedef struct { uint32_t app; uint64_t unused; char title[14], more[256]; } app_info_t;   /* (more room than it needs) */
_Static_assert(offsetof(app_info_t, title) == 16, "app_info_t");

/* The process called `name`, or that of the app `title` (the other is NULL): 0 when there is none. */
static int
process_of(const char *name, const char *title) {
  static int (*info_of)(pid_t, app_info_t *);
  uint32_t kernel = 0;
  if(title && !info_of && !kernel_dynlib_handle(-1, "libkernel_web.sprx", &kernel)) info_of = (int (*)(pid_t, app_info_t *))kernel_dynlib_dlsym(-1, kernel, "sceKernelGetAppInfo");
  if(title && !info_of) return 0;
  int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0}, pid = 0;
  size_t len = 0;
  if(sysctl(mib, 4, NULL, &len, NULL, 0) || !len) return 0;
  len += len / 4;
  char *buf = malloc(len);
  if(buf && !sysctl(mib, 4, buf, &len, NULL, 0)) {
    size_t need = offsetof(struct kinfo_proc, ki_comm) + COMMLEN + 1;
    for(size_t at = 0; at + need <= len;) {
      const struct kinfo_proc *p = (const struct kinfo_proc *)(buf + at);
      if(p->ki_structsize < (int)need) break;
      app_info_t info;
      memset(&info, 0, sizeof(info));
      if(p->ki_stat != 5 /* exited */ && (name ? !strncmp(p->ki_comm, name, COMMLEN) : !info_of(p->ki_pid, &info) && !strncmp(info.title, title, sizeof(info.title)))) pid = p->ki_pid;
      at += (size_t)p->ki_structsize;
    }
  }
  free(buf);
  return pid;
}

static int home_pid(void) { return process_of("SceShellUI", NULL); }
static int game_open(void) { return sceSystemServiceGetAppIdOfRunningBigApp() > 0; }
static int own_app_open(void) { return process_of(NULL, TITLE) > 0; }   /* (a media app isn't a "big" one) */

/* PS5 Themes' folders are over the home screen's own: ending it from outside with those in place is best avoided. */
static int
themed(void) {
  static struct statfs table[4096];
  int n = getfsstat(table, sizeof(table), MNT_NOWAIT), found = 0;
  for(int i = 0; i < n && i < 4096 && !found; i++) found = !strncmp(table[i].f_mntfromname, "/data/ps5-theme/", 16);
  return found;
}

/* kstuff changes a home screen that has just started once these are in it (LiveShell Engine waits for them too). */
static int
home_ready(int pid) {
  uint32_t handle;
  return !kernel_dynlib_handle(pid, "libSceNpTrophy.sprx", &handle) && !kernel_dynlib_handle(pid, "libSceNpTrophy2.sprx", &handle);
}

/* NULL when the module's own thread was started in process `pid`, else the step that failed. The process is let go of
   on every path. */
static const char *
put_in(pid_t pid) {
  size_t whole = (size_t)(module_elf_end - module_elf);
  uint8_t *elf = big_new(whole), *at = NULL;
  int32_t ports[2] = {MODULE_PORT, PORT};
  if(!elf) return "memory";
  memcpy(elf, module_elf, whole);
  for(size_t i = 0; i + 24 <= whole && !at; i++) if(!memcmp(elf + i, "VEYRA-MODULO-01", 16)) at = elf + i;
  if(elfldr_sanity_check(elf, whole) || !at) {
    big_free(elf);
    return "module";
  }
  memcpy(at + 16, ports, sizeof(ports));

  char nid[12] = {0};
  const char *why = NULL;
  intptr_t code = -1, block = -1;
  struct { intptr_t create, thread, entry, args, wait; } call = {0};
  if(pt_attach(pid)) {
    big_free(elf);
    return "stop the home screen";
  }
  nid_encode("pthread_create", nid);
  call.create = pt_resolve(pid, nid);
  nid_encode("sceKernelUsleep", nid);
  call.wait = pt_resolve(pid, nid);
  size_t size = (size_t)(entry_end - entry_code);
  if(!call.create || !call.wait) why = "find pthread_create";
  else if((call.entry = elfldr_load(pid, elf)) <= 0) why = "load the module";
  else if((call.args = elfldr_payload_args(pid)) <= 0) why = "the module's access";
  else if((code = pt_mmap(pid, 0, PAGE_SIZE, PROT_READ | PROT_WRITE, MAP_ANONYMOUS | MAP_PRIVATE, -1, 0)) <= 0 ||
          (block = pt_mmap(pid, 0, PAGE_SIZE, PROT_READ | PROT_WRITE, MAP_ANONYMOUS | MAP_PRIVATE, -1, 0)) <= 0) why = "memory";
  else if((call.thread = code + (entry_thread - entry_code), kernel_mprotect(pid, code, PAGE_SIZE, PROT_READ | PROT_WRITE | PROT_EXEC)) ||
          pt_copyin(pid, entry_code, code, size) || pt_copyin(pid, &call, block, sizeof(call))) why = "copy the entry";
  else if(pt_call2(pid, code, (uint64_t)block, (uint64_t)0, (uint64_t)0, (uint64_t)0, (uint64_t)0, (uint64_t)0)) why = "start the module";
  int error = errno;
  if(pt_detach(pid, 0)) note("let go of the home screen: error %d", errno);
  if(why) note("entry: %s, error %d", why, error);
  big_free(elf);
  return why;
}

static void let_go(int pid) { pt_detach(pid, 0); kill(pid, SIGCONT); }
static void end_home(int pid) { kill(pid, SIGKILL); }

#else
#include "console_pc.h"   /* tests/: on the PC, for test.py */
#endif

/* ---- users, pictures and who has which ---- */

typedef struct { int id, badge; char name[64], first[64], photo[9]; } user_t;   /* photo: "" for the console's own; first: the name before it was changed here, or "" */
static struct { int user; char photo[9]; } choices[USERS];
static volatile int home_due;       /* the home screen reads online.json when it starts */
static volatile int copying;        /* saves: the home screen is left alone meanwhile */
static unsigned changes;   /* goes up with each: the app looks for it */

static int
is_photo(const char *s) {
  return strlen(s) == 8 && strspn(s, "0123456789abcdef") == 8;
}

static void
photo_path(char *out, size_t cap, const char *id, int small) {
  snprintf(out, cap, PHOTOS "/%s%s", id, small ? "-mini.png" : ".png");
}

int
exists(const char *path) {
  struct stat st;
  return !stat(path, &st);
}

/* A file's bytes (big_free), or NULL. */
uint8_t *
load(const char *path, size_t most, size_t *size) {
  int fd = open(path, O_RDONLY);
  struct stat st;
  uint8_t *data = NULL;
  *size = 0;
  if(fd < 0) return NULL;
  if(!fstat(fd, &st) && st.st_size >= 0 && (size_t)st.st_size <= most && (data = big_new((size_t)st.st_size + 1))) {
    ssize_t n;
    while(*size < (size_t)st.st_size && (n = read(fd, data + *size, (size_t)st.st_size - *size)) > 0) *size += (size_t)n;
  }
  close(fd);
  return data;
}

/* The value of `key` (with its quotes) in the JSON `text`: 0 when it is there. */
static int
find_value(const char *text, const char *key, size_t *from, size_t *to) {
  const char *p = strstr(text, key);
  if(!p) return -1;
  p += strlen(key);
  p += strspn(p, " \t\r\n");
  if(*p++ != ':') return -1;
  p += strspn(p, " \t\r\n");
  const char *end = p + 1;
  if(*p != '"') end = p + strcspn(p, ",} \t\r\n");
  else while(*end && *end != '"') end += *end == '\\' && end[1] ? 2 : 1;
  if(end == p || !*end) return -1;
  *from = (size_t)(p - text);
  *to = (size_t)(end - text) + (*p == '"');
  return 0;
}
#define FLAG "\"isOfficiallyVerified\""

static int
online_path(char *out, size_t cap, int user) {
  snprintf(out, cap, FACES_AT "/0x%08x", (unsigned)user);
  if(!exists(out)) snprintf(out, cap, FACES_AT "/0x%08X", (unsigned)user);
  if(!exists(out)) return -1;
  size_t n = strlen(out);
  return snprintf(out + n, cap - n, "/online.json") > 0 ? 0 : -1;
}

static int
badge_of(int user) {
  char path[128];
  size_t size, from, to;
  char *text = online_path(path, sizeof(path), user) ? NULL : (char *)load(path, 1 << 20, &size);
  int on = text && !find_value(text, FLAG, &from, &to) && !strncmp(text + from + (text[from] == '"'), "true", 4);
  big_free(text);
  return on;
}

/* Written through to the disk. (Some USB drives' file systems have no such thing.) */
int
flushed(int fd) {
  return fsync(fd) && errno != EINVAL && errno != EOPNOTSUPP ? -1 : 0;
}

/* The new bytes over the old ones, then the length: never an empty file, and still its owner's. */
int
write_over(const char *path, const char *data, size_t size) {
  int fd = open(path, O_WRONLY | O_CREAT, 0644);
  if(fd < 0) return -1;
  int bad = 0;
  for(size_t at = 0; at < size && !bad;) {
    ssize_t n = write(fd, data + at, size - at);
    if(n <= 0) bad = 1;
    else at += (size_t)n;
  }
  bad = bad || ftruncate(fd, (off_t)size) || flushed(fd);
  return close(fd) || bad ? -1 : 0;
}

static void name_of(int user, char out[64]);

/* `text` with the value of `key` changed, or put first when it has none. big_free. */
static char *
with_value(const char *text, const char *key, const char *value) {
  size_t from, to, cap = strlen(text) + strlen(key) + strlen(value) + 8;
  char *out = big_new(cap);
  if(!out) return NULL;
  if(!find_value(text, key, &from, &to)) snprintf(out, cap, "%.*s%s%s", (int)from, text, value, text + to);
  else {
    size_t in = (size_t)(strchr(text, '{') - text) + 1;
    const char *rest = text + in;
    snprintf(out, cap, "%.*s%s:%s%s%s", (int)in, text, key, value, rest[strspn(rest, " \t\r\n")] == '}' ? "" : ",", rest);
  }
  return out;
}

/* An online.json made here, for a user the console had made none for. */
static int
made_here(const char *text) {
  static const char end[] = ",\"lastName\":\"\"," FLAG ":\"true\"}";
  size_t n = strlen(text), m = sizeof(end) - 1;
  return !strcmp(text, "{" FLAG ":\"true\"}") || (!strncmp(text, "{\"firstName\":", 13) && n > m && !strcmp(text + n - m, end));
}

/* A new file in a user's folder, as the console's own there are. */
static void
as_its_folder(const char *path) {
  char folder[128];
  struct stat st;
  snprintf(folder, sizeof(folder), "%.*s", (int)(strrchr(path, '/') - path), path);
  int rc = stat(folder, &st) ? errno : chown(path, st.st_uid, st.st_gid);   /* (the SDK's own: the error itself, not -1) */
  if(chmod(path, 0644) || rc) note("owner of %s: error %d", path, rc ? rc : errno);
}

/* The user's online.json with the icon after the name on or off, and with their name of now, which the home screen shows
   from there: 1 when the file changed, 0 when it already was so, -1 when it failed. On, it is just what was seen to work
   on 14.23 (teste-avatar), nothing else in it; off, it is the console's own again, or gone when the console had none (one
   with nothing but a name in it takes the user's picture away, says ps5upload). */
static int
set_badge(int user, int on) {
  char path[128], kept[128], first[128], picture[140], name[64], shown[140] = "\"";
  size_t size = 0, more = 0, some;
  if(online_path(path, sizeof(path), user)) return on ? -1 : 0;
  int there = exists(path), rc = 0;
  char *text = there ? (char *)load(path, 1 << 20, &size) : NULL;
  if(there && (!text || !memchr(text, '{', size) || strlen(text) != size)) {   /* (not what is expected: left alone) */
    note("online.json of %d: %zu bytes, not understood", user, size);
    big_free(text);
    return -1;
  }
  mkdir(KEPT, 0777);
  snprintf(kept, sizeof(kept), KEPT "/online-%d.json", user);
  snprintf(first, sizeof(first), KEPT "/nome-%d.txt", user);
  snprintf(picture, sizeof(picture), "%.*s/picture128.dds", (int)(strrchr(path, '/') - path), path);
  if(!there && !on) return 0;
  char *own = (char *)load(kept, 1 << 20, &more);   /* with nothing in it: the console had none */
  int ours = there && made_here(text) && (own ? !more : !exists(picture));
  if(!own || !more) rc = write_over(kept, there && !ours ? text : "", there && !ours ? size : 0);
  name_of(user, name);
  size_t n = 1;
  for(const char *c = name; *c; c++) {
    if(*c == '"' || *c == '\\') shown[n++] = '\\';
    if((unsigned char)*c >= 0x20) shown[n++] = *c;
  }
  strcpy(shown + n, "\"");

  char *next = NULL;
  if(on) {
    if((next = big_new(256))) snprintf(next, 256, "{\"firstName\":%s,\"lastName\":\"\"," FLAG ":\"true\"}", shown);   /* (a text, not a true) */
  } else if(!ours) {
    char *was = (char *)load(first, 64, &some);
    const char *base = own && strchr(own, '{') ? own : text ? text : "{}";
    next = with_value(base, FLAG, "\"false\"");
    if(next && was && strcmp(was, name)) {   /* (renamed here since) */
      char *renamed = with_value(next, "\"firstName\"", shown);
      big_free(next);
      next = renamed;
    }
    big_free(was);
  }
  if(!rc && ours && !on) {
    rc = unlink(path) ? -1 : 1;
    if(rc > 0) unlink(kept);
  } else if(rc || !next) rc = -1;
  else if(there && !strcmp(text, next)) rc = 0;
  else {
    rc = write_over(path, next, strlen(next)) || badge_of(user) != on ? -1 : 1;
    if(rc < 0 && there) write_over(path, text, size);
    else if(rc < 0) unlink(path);
    else if(!there || ours) as_its_folder(path);
  }
  if(rc) note("icon of user %d: %s%s", user, on ? "on" : "off", rc < 0 ? " (failed)" : "");
  big_free(next), big_free(text), big_free(own);
  return rc;
}

/* There for whoever chose the icon in the app, and only then. */
static void
chosen_path(char *out, size_t cap, int user) {
  snprintf(out, cap, KEPT "/verificado-%d", user);
}

/* Nobody has the icon but who chose it here: put back when the console wrote its own online.json again (at a sign-in,
   say), and taken from the rest, whoever gave it to them (the apps that change avatars do). */
static void
keep_badges(const user_t *who, int count) {
  char chosen[128], path[128];
  for(int i = 0; i < count; i++) {
    int user = who[i].id, on = badge_of(user);
    struct stat st = {0};
    snprintf(chosen, sizeof(chosen), KEPT "/icone-%d", user);   /* (older versions', which also marked who had not chosen it) */
    unlink(chosen);
    chosen_path(chosen, sizeof(chosen), user);
    int there = !online_path(path, sizeof(path), user) && !stat(path, &st);
    int want = exists(chosen), rc = want || on ? set_badge(user, want) : 0;
    note("icon of user %d: %s, file: %s%s (%d bytes, mode %o, owner %d)", user, want ? "chosen" : "not chosen", !there ? "none" : on ? "on" : "off",
         rc < 0 ? ", failed" : !rc ? "" : want ? ", put back" : ", taken off", (int)st.st_size, (unsigned)st.st_mode & 0777, (int)st.st_uid);
    if(rc > 0) home_due = 1;
  }
  unlink(WORK "/icone.txt");
  unlink(WORK "/plus.png");
}

/* What the registry has of the users, with `lock` held once there are other threads. On 14.23 it told us nothing: so it
   is asked as others too, and only at the start, when there is no other thread for that to disturb.
   ponytail: a user made, or renamed in the console, after that is not in here until the next start; the account of one is
   then taken from their saves (account_of). */
static struct { int user, has; uint64_t account; char name[64]; } places[USERS];

static void
read_registry(void) {
  for(int who = 0, ids = 0, accounts = 0; who < 3 && (!ids || accounts < ids); who++) {
    int names = 0, why[3] = {0};
    ids = accounts = 0;
    become(who);
    for(int i = 0; i < USERS; i++) {
      int user = 0, rc = place_user(i, &user);
      char name[64] = "";
      uint64_t account = 0;
      if(rc < 0) why[0] = rc, user = 0;
      if((rc = place_name(i, name, 63)) < 0) why[1] = rc, *name = 0;
      names += *name != 0;
      if(user <= 0) continue;
      ids++;
      if((rc = place_account(i, &account)) < 0) why[2] = rc;
      else accounts++;
      if(places[i].user && rc < 0) continue;
      places[i].user = user, places[i].has = rc >= 0, places[i].account = account;
      memcpy(places[i].name, name, sizeof(name));
    }
    become(0);
    note("registry, way %d: %d users (0x%08x), %d names (0x%08x), %d accounts (0x%08x)", who, ids, (unsigned)why[0], names, (unsigned)why[1], accounts, (unsigned)why[2]);
  }
}

/* The place in the registry of a user, or -1. */
static int
place_of(int user) {
  for(int i = 0; i < USERS; i++) if(user && places[i].user == user) return i;
  return -1;
}

static void
name_of(int user, char out[64]) {
  int at;
  memset(out, 0, 64);
  if(!signed_in_name(user, out, 63) && *out) return;
  memset(out, 0, 64);
  if((at = place_of(user)) >= 0) {
    pthread_mutex_lock(&lock);
    memcpy(out, places[at].name, 64);
    pthread_mutex_unlock(&lock);
    if(*out) return;
  }
  char path[128];   /* else from the user's own settings */
  size_t size;
  snprintf(path, sizeof(path), USERS_AT "/%x/config.dat", (unsigned)user);
  uint8_t *settings = load(path, 1 << 20, &size);
  memset(out, 0, 64);
  for(size_t k = 4; settings && k < size && k < 36 && settings[k]; k++) out[k - 4] = (char)settings[k];
  big_free(settings);
}

static void
first_name(int user, char out[64]) {
  char path[128];
  size_t size;
  snprintf(path, sizeof(path), KEPT "/nome-%d.txt", user);
  char *text = (char *)load(path, 63, &size);
  snprintf(out, 64, "%s", text ? text : "");
  big_free(text);
}

/* Every user of the console, signed in or not: those of its list, then any that only the registry has. */
static int
users(user_t out[USERS]) {
  int ids[2 * USERS] = {0}, n = 0;
  size_t size;
  uint8_t *list = load(USERS_AT "/user_list.dat", 1 << 16, &size);
  for(size_t at = 0; list && at + 4 <= size && at < USERS * 4; at += 4)   /* (after the 16 places comes something else) */
    ids[at / 4] = (int)((uint32_t)list[at] | (uint32_t)list[at + 1] << 8 | (uint32_t)list[at + 2] << 16 | (uint32_t)list[at + 3] << 24);
  big_free(list);
  for(int i = 0; i < USERS; i++) ids[USERS + i] = places[i].user;
  for(int i = 0; i < 2 * USERS && n < USERS; i++) {
    int again = 0;
    for(int k = 0; k < n; k++) again |= out[k].id == ids[i];
    if(ids[i] <= 0 || again) continue;
    user_t *u = &out[n++];
    memset(u, 0, sizeof(*u));
    u->id = ids[i];
    u->badge = badge_of(u->id);
    name_of(u->id, u->name);
    if(!*u->name) snprintf(u->name, sizeof(u->name), "User %d", n);
    first_name(u->id, u->first);
    if(!strcmp(u->first, u->name)) *u->first = 0;
    pthread_mutex_lock(&lock);
    for(int k = 0; k < USERS; k++) if(choices[k].user == u->id) memcpy(u->photo, choices[k].photo, 9);
    pthread_mutex_unlock(&lock);
  }
  return n;
}

/* Whole UTF-8 letters, and none that can't be seen. */
int
readable(const char *name) {
  for(const unsigned char *p = (const unsigned char *)name; *p;) {
    int more = *p < 0x80 ? 0 : *p >= 0xc2 && *p < 0xe0 ? 1 : (*p & 0xf0) == 0xe0 ? 2 : *p >= 0xf0 && *p < 0xf5 ? 3 : -1;
    if(more < 0 || *p < 0x20 || *p == 0x7f) return 0;
    for(p++; more--; p++) if((*p & 0xc0) != 0x80) return 0;
  }
  return 1;
}

/* What the console takes as a name: 1 to 16 bytes. */
static int
good_name(const char *name) {
  size_t n = strlen(name);
  return n && n <= 16 && *name != ' ' && name[n - 1] != ' ' && readable(name);
}

/* 1 when the name changed, 0 when it already was that, -1 when it failed. By the service that keeps the users, and in the
   registry too when that doesn't have it: the service may only know those signed in. */
static int
rename_user(int user, const char *name) {
  char now[64], path[128], field[17] = {0};
  name_of(user, now);
  if(!strcmp(now, name)) return 0;
  mkdir(KEPT, 0777);
  snprintf(path, sizeof(path), KEPT "/nome-%d.txt", user);
  if(*now && !exists(path) && write_over(path, now, strlen(now))) return -1;
  int at = place_of(user), rc = set_signed_in_name(user, name), reg = 0;
  char there[64] = "";
  if(at >= 0 && (place_name(at, there, 63) < 0 || strcmp(there, name))) {
    memcpy(field, name, strlen(name));   /* (good_name: 16 at most) */
    reg = set_place_name(at, field);
  }
  if(at >= 0 && place_name(at, there, 63) >= 0) {
    pthread_mutex_lock(&lock);
    memcpy(places[at].name, there, 64);
    pthread_mutex_unlock(&lock);
  }
  name_of(user, now);
  int ok = !strcmp(now, name);
  note("name of user %d: service 0x%08x, registry %d 0x%08x: %s", user, (unsigned)rc, at, (unsigned)reg, ok ? "ok" : "did not change");
  char path_online[128];
  if(ok && !online_path(path_online, sizeof(path_online), user) && exists(path_online)) set_badge(user, badge_of(user));
  return ok ? 1 : -1;
}

static int
newest_first(const void *a, const void *b) {
  return strcmp(b, a);
}

static int
photos(char out[MOST_PHOTOS][9]) {
  DIR *d = opendir(PHOTOS);
  struct dirent *e;
  int n = 0;
  while(d && n < MOST_PHOTOS && (e = readdir(d))) {
    char id[9] = {0};
    if(strlen(e->d_name) != 12 || strcmp(e->d_name + 8, ".png")) continue;
    memcpy(id, e->d_name, 8);
    if(is_photo(id)) memcpy(out[n++], id, 9);
  }
  if(d) closedir(d);
  qsort(out, (size_t)n, 9, newest_first);
  return n;
}

static void
read_choices(void) {
  FILE *f = fopen(CHOICES, "r");
  int n = 0, user;
  char photo[16], path[128];
  while(f && n < USERS && fscanf(f, "%d %15s", &user, photo) == 2) {
    photo_path(path, sizeof(path), photo, 0);
    if(user <= 0 || !is_photo(photo) || !exists(path)) continue;
    choices[n].user = user;
    memcpy(choices[n++].photo, photo, 9);
  }
  if(f) fclose(f);
}

/* Whole beside its place first: a console turned off in the middle keeps the old one. (With the lock held.) */
static int
write_choices(void) {
  FILE *f = fopen(CHOICES ".novo", "w");
  if(!f) return -1;
  for(int i = 0; i < USERS; i++) if(choices[i].user) fprintf(f, "%d %s\n", choices[i].user, choices[i].photo);
  int bad = fflush(f) || fsync(fileno(f));
  bad |= fclose(f) != 0;
  return bad || rename(CHOICES ".novo", CHOICES) ? -1 : 0;
}

/* `photo` "" goes back to the console's own. */
static int
choose(int user, const char *photo) {
  int at = -1, rc = 0;
  pthread_mutex_lock(&lock);
  for(int i = 0; i < USERS; i++) if(choices[i].user == user) at = i;
  for(int i = 0; i < USERS && at < 0; i++) if(!choices[i].user) at = i;
  if(at < 0) rc = -1;
  else {
    choices[at].user = *photo ? user : 0;
    memcpy(choices[at].photo, photo, strlen(photo) + 1);
    changes++;
    rc = write_choices();
  }
  pthread_mutex_unlock(&lock);
  note("user %d: %s%s", user, *photo ? photo : "original", rc ? " (not written)" : "");
  return rc;
}

/* ---- the module, kept in the home screen ---- */

enum { WAITING, ON, TROUBLE };
static int state = WAITING;
static char state_text[256] = "Turning on animated pictures…";

static void
status(int now, const char *text) {
  pthread_mutex_lock(&lock);
  if(state != now || strcmp(state_text, text)) {
    state = now;
    snprintf(state_text, sizeof(state_text), "%s", text);
    changes++;
  }
  pthread_mutex_unlock(&lock);
}

static int
module_socket(void) {
  int s = socket(AF_INET, SOCK_DGRAM, 0);
  struct timeval half = {0, 500000};
  struct sockaddr_in here = {.sin_family = AF_INET, .sin_port = htons(MODULE_PORT), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  if(s < 0) return -1;
  if(setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &half, sizeof(half)) || bind(s, (struct sockaddr *)&here, sizeof(here))) {
    close(s);
    return -1;
  }
  return s;
}

static void
send_choices(int s, const struct sockaddr_in *to) {
  char text[2048] = "U";
  size_t at = 1;
  pthread_mutex_lock(&lock);
  for(int i = 0; i < USERS; i++)
    if(choices[i].user) at += (size_t)snprintf(text + at, sizeof(text) - at, "%d " PHOTOS "/%s.png\n", choices[i].user, choices[i].photo);
  pthread_mutex_unlock(&lock);
  sendto(s, text, at, MSG_DONTWAIT, (const struct sockaddr *)to, sizeof(*to));
}

/* Something only the module can do: servico.c asks it in answer to one of its beats, and it answers by HTTP. One at a time. */
static struct { unsigned id, sent; char text[80], *answer; size_t size; } job;   /* id 0: none; with the lock held */

static int
send_job(int s, const struct sockaddr_in *to) {
  char text[100];
  int n = 0;
  pthread_mutex_lock(&lock);
  if(job.id && !job.answer && job.sent < 3) {   /* (again when it beats without having answered, but not forever) */
    job.sent++;
    n = snprintf(text, sizeof(text), "J%u %s", job.id, job.text);
  }
  pthread_mutex_unlock(&lock);
  if(n > 0) sendto(s, text, (size_t)n, MSG_DONTWAIT, (const struct sockaddr *)to, sizeof(*to));
  return n > 0;
}

/* The module's answer (big_free), or NULL with the reason in `why`. */
static char *
ask_module(const char *text, size_t *size, const char **why) {
  static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;
  static unsigned last;
  char *got = NULL;
  int gone = 0;
  pthread_mutex_lock(&one);
  pthread_mutex_lock(&lock);
  if(!last) last = (unsigned)time(NULL);   /* (never an earlier copy's) */
  int on = state == ON;
  if(on) {
    memset(&job, 0, sizeof(job));
    job.id = ++last;
    snprintf(job.text, sizeof(job.text), "%s", text);
  }
  pthread_mutex_unlock(&lock);
  *why = "Trophies need animated pictures to be on. Wait for the message at the top of the screen to go away and try again.";
  for(double begin = seconds(); on && !got && !gone;) {
    usleep(10 * 1000);
    pthread_mutex_lock(&lock);
    got = job.answer;
    *size = job.size;
    gone = !got && (quitting || state != ON || seconds() - begin > JOB_WAIT);
    if(got || gone) job.id = 0, job.answer = NULL;
    pthread_mutex_unlock(&lock);
    if(gone) *why = "The PS5's home screen didn't answer about the trophies. Try again.";
  }
  pthread_mutex_unlock(&one);
  return got;
}

/* 0 when the answer was the one waited for: it is kept, else it is still the caller's. */
static int
job_answered(unsigned id, char *text, size_t size) {
  pthread_mutex_lock(&lock);
  int fits = id && id == job.id && !job.answer;
  if(fits) job.answer = text, job.size = size;
  pthread_mutex_unlock(&lock);
  return fits ? 0 : -1;
}

static int job_running(void) { return __atomic_load_n(&job.id, __ATOMIC_RELAXED) != 0; }

static volatile int installing;   /* the system's installer is at work: the home screen is left alone, though not forever */

static int
app_open_or_copying(void) {
  return copying || own_app_open() || game_open();
}

/* Before the home screen is ended: says so first, or its black screen passes for a frozen console. 1 once there was time to read it. */
static int
told_of_black(double *said, double now) {
  if(*said && now - *said > NOTICE && now - *said < 60) {
    *said = 0;
    return 1;
  }
  if(!*said || now - *said >= 60) {
    show("Veyra Manager: the screen will go black for a few seconds to apply the changes. This is normal.");
    *said = now;
  }
  return 0;
}

static void *
keep_module(void *socket_fd) {
  int s = (int)(intptr_t)socket_fd, in = 0, seen = 0, ours = 0, again = 0, old = 0, ended = 0, deaths = 0, failed = 0, told = 0;
  double busy_at = 0, seen_at = 0, in_at = 0, moved = 0, looked = 0, heard = 0, black = 0, began = seconds();
  unsigned last = 0;
  FILE *f = fopen(MARK, "r");
  if(f) {
    if(fscanf(f, "%d", &in) != 1) in = 0;
    fclose(f);
  }
  while(!quitting) {
    char text[1100];
    struct sockaddr_in from;
    socklen_t len = sizeof(from);
    ssize_t n = recvfrom(s, text, sizeof(text) - 1, 0, (struct sockaddr *)&from, &len);   /* waits half a second at most */
    double now = seconds();
    if(n > 0) {
      text[n] = 0;
      heard = now;
      if(*text == 'T') {
        size_t v = strlen(VERSION);
        old = !ours && (strncmp(text + 1, VERSION, v) || text[1 + v] != ' ');   /* (never the one just put in: no loop) */
        const char *count = strrchr(text, ' ');
        unsigned t = count ? (unsigned)strtoul(count + 1, NULL, 10) : 0;
        if(t != last) moved = now;
        last = t;
        if(!old && !send_job(s, &from)) send_choices(s, &from);
      } else {
        note("module %c: %s", *text, text + 1);
        if(*text == 'E') failed = 1;
        if(*text == 'F') show("Veyra Manager: the PS5 couldn't read this picture. Choose another one.");
      }
    }
    if(now - looked < .5) continue;
    looked = now;
    int pid = home_pid();
    if(pid != seen) {
      seen = pid;
      seen_at = now;
    }
    if(in && pid != in) {
      note("the home screen restarted%s", ended ? " as asked" : "");
      if(ours && !ended && now - in_at < EARLY) deaths++;
      unlink(MARK);
      in = ours = again = old = ended = failed = 0;
      last = 0;
    }
    if(app_open_or_copying()) busy_at = now;
    if(home_due && themed()) home_due = 0;   /* (the app said to restart the console) */
    if(home_due && !installing && pid > 0 && now - busy_at > CLOSED && now - seen_at > SETTLE) {
      if(!told_of_black(&black, now)) continue;
      note("the home screen will restart for the name or icon");
      home_due = 0;
      ended = 1;
      end_home(pid);
      continue;
    }
    if(in) {
      if(failed) status(TROUBLE, "Animated pictures are off: another app already changed the home screen. Restart the PS5 and send only Veyra Manager.");
      else if(old && (themed() || app_open_or_copying())) status(WAITING, "Close the apps to finish the update. With a theme applied, restart the PS5.");
      else if(old && !ended && !told_of_black(&black, now)) status(WAITING, "Finishing the update: the screen will go black for a few seconds.");
      else if(old && !ended) {
        note("old module: the home screen will restart");
        ended = 1;
        end_home(in);
      } else if(last && !old && now - heard < 10) {
        status(ON, "Animated pictures on");
        if(!told) show("Veyra Manager is on! Open its icon under Media, on the home screen.");
        told = 1;
      }
      if(ours && now - in_at > EARLY) deaths = 0;
      if(!ours || failed || ended) continue;
      /* Not let go of, perhaps (LiveShell Engine met this): once more. */
      if(heard < in_at && !again && now - in_at > 5) {
        again = 1;
        note("no answer: let go again");
        let_go(in);
      }
      if(job_running()) moved = now;   /* (it is busy, and beats no more until it is done) */
      /* Frozen by the module, early on: ended, so that the console starts a clean one. */
      if(now - in_at < 90 && now - moved > (last ? 15 : 30)) {
        note("the home screen stopped at frame %u: ended", last);
        deaths++;
        ended = 1;
        end_home(in);
      }
      continue;
    }
    if(pid <= 0) continue;
    if(deaths >= 2) {
      if(state != TROUBLE) show("Veyra Manager: animated pictures were turned off, because the home screen restarted twice.");
      status(TROUBLE, "Animated pictures off: the home screen restarted twice. Restart the PS5 and send it again.");
    } else if(app_open_or_copying()) status(WAITING, "Close this app and any games for a few seconds to turn on animated pictures.");
    else if((installing && now - began < 90) || now - seen_at < SETTLE || (!home_ready(pid) && now - seen_at < 60)) status(WAITING, "Turning on animated pictures…");
    else {
      char mark[16];
      snprintf(mark, sizeof(mark), "%d", pid);
      if((f = fopen(MARK, "w"))) {
        fputs(mark, f);
        fclose(f);
      }
      const char *why = put_in(pid);
      note("entry into the home screen %d: %s", pid, why ? why : "ok");
      if(why) {
        unlink(MARK);
        deaths++;
        seen_at = now;   /* (some time before trying again) */
        continue;
      }
      in = pid;
      ours = 1;
      in_at = moved = seconds();
    }
  }
  return NULL;
}

/* ---- the app and the phone ---- */

typedef struct { int fd, near; } visitor_t;   /* near: from this console */
static int visitors;

static void
answer(int fd, int code, const char *type, const void *body, size_t size) {
  char head[256];
  int n = snprintf(head, sizeof(head), "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nCache-Control: no-store\r\n"
                   "X-Content-Type-Options: nosniff\r\nConnection: close\r\n\r\n", code, code < 300 ? "OK" : "Error", type, size);
  if(send(fd, head, (size_t)n, MSG_NOSIGNAL) != n) return;
  for(const char *p = body; size;) {
    ssize_t sent = send(fd, p, size, MSG_NOSIGNAL);
    if(sent <= 0) return;
    p += sent;
    size -= (size_t)sent;
  }
}

void
quoted(char *out, size_t cap, const char *text) {
  size_t n = 0;
  for(; *text && n + 3 < cap; text++) {
    if(*text == '"' || *text == '\\') out[n++] = '\\';
    out[n++] = (unsigned char)*text < 0x20 ? ' ' : *text;
  }
  out[n] = 0;
}

static void
answer_error(int fd, int code, const char *why) {
  char text[400], safe[320];
  quoted(safe, sizeof(safe), why);
  answer(fd, code, "application/json; charset=utf-8", text, (size_t)snprintf(text, sizeof(text), "{\"erro\":\"%s\"}", safe));
}

static void answer_ok(int fd) { answer(fd, 200, "application/json", "{}", 2); }

/* This console's address on the home network: the one it would use to reach another (nothing is sent). */
static void
own_address(char *out, size_t cap) {
  int s = socket(AF_INET, SOCK_DGRAM, 0);
  struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons(53), .sin_addr.s_addr = htonl(0x08080808)}, me = {0};
  socklen_t len = sizeof(me);
  *out = 0;
  if(s >= 0 && !connect(s, (struct sockaddr *)&to, sizeof(to)) && !getsockname(s, (struct sockaddr *)&me, &len)) {
    uint32_t ip = ntohl(me.sin_addr.s_addr);
    if(ip) snprintf(out, cap, "http://%u.%u.%u.%u:%d", ip >> 24, ip >> 16 & 255, ip >> 8 & 255, ip & 255, PORT);
  }
  if(s >= 0) close(s);
}

static void
answer_state(int fd) {
  static const size_t cap = 65536;
  char *out = big_new(cap), address[64], safe[600];
  char (*ids)[9] = big_new(MOST_PHOTOS * 9);
  user_t *who = big_new(sizeof(user_t) * USERS);
  if(out && ids && who) {
    size_t n;
    int people = users(who), pictures = photos(ids);
    own_address(address, sizeof(address));
    pthread_mutex_lock(&lock);
    quoted(safe, sizeof(safe), state_text);
    n = (size_t)snprintf(out, cap, "{\"mudancas\":%u,\"estado\":%d,\"texto\":\"%s\",\"endereco\":\"%s\",\"usuarios\":[", changes, state, safe, address);
    pthread_mutex_unlock(&lock);
    for(int i = 0; i < people; i++) {
      quoted(safe, sizeof(safe), who[i].name);
      n += (size_t)snprintf(out + n, cap - n, "%s{\"id\":%d,\"nome\":\"%s\",\"foto\":\"%s\",\"icone\":%s", i ? "," : "", who[i].id,
                            safe, who[i].photo, who[i].badge ? "true" : "false");
      quoted(safe, sizeof(safe), who[i].first);
      n += (size_t)snprintf(out + n, cap - n, ",\"antes\":\"%s\"}", safe);
    }
    n += (size_t)snprintf(out + n, cap - n, "],\"fotos\":[");
    for(int i = 0; i < pictures; i++) {
      char path[128];
      photo_path(path, sizeof(path), ids[i], 0);
      n += (size_t)snprintf(out + n, cap - n, "%s{\"id\":\"%s\",\"quadros\":%d}", i ? "," : "", ids[i], photo_frames(path));
    }
    n += (size_t)snprintf(out + n, cap - n, "]}");
    answer(fd, 200, "application/json; charset=utf-8", out, n);
  } else answer_error(fd, 500, "The PS5 is out of memory.");
  big_free(out), big_free(ids), big_free(who);
}

static void
answer_file(int fd, const char *path) {
  size_t size;
  uint8_t *data = load(path, MOST_BODY, &size);
  if(data) answer(fd, 200, "image/png", data, size);
  else answer_error(fd, 404, "Couldn't find this image.");
  big_free(data);
}

/* The picture the console itself has for a user. */
static void
answer_original(int fd, int user) {
  static const char *const names[] = {"0x%08x/avatar.png", "0x%08X/avatar.png", "0x%08x/picture.png", "0x%08X/picture.png"};
  char path[128], name[32];
  for(int i = 0; i < 4; i++) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wformat-nonliteral"
    snprintf(name, sizeof(name), names[i], (unsigned)user);
#pragma clang diagnostic pop
    snprintf(path, sizeof(path), FACES_AT "/%s", name);
    if(!exists(path)) continue;
    answer_file(fd, path);
    return;
  }
  answer_error(fd, 404, "No picture.");
}

static void
take_photo(int fd, const uint8_t *body, size_t size, const photo_cut_t *cut) {
  static char ids[MOST_PHOTOS][9];
  char id[9], out[128], small[128], text[80];
  const char *why;
  pthread_mutex_lock(&converting);   /* (one at a time: each takes a lot of memory) */
  if(photos(ids) >= MOST_PHOTOS) {
    pthread_mutex_unlock(&converting);
    answer_error(fd, 409, "There are already 200 pictures. Delete one in the app first.");
    return;
  }
  uint32_t t = (uint32_t)time(NULL);   /* never the same twice: the home screen remembers pictures by address */
  static uint32_t before;
  if(t <= before) t = before + 1;
  do {
    snprintf(id, sizeof(id), "%08x", t);
    photo_path(out, sizeof(out), id, 0);
  } while(exists(out) && ++t);
  before = t;
  photo_path(small, sizeof(small), id, 1);
  double begin = seconds();
  /* (a name photos() passes over until it is whole) */
  char half[140];
  snprintf(half, sizeof(half), "%s.meio", out);
  int frames = photo_convert(body, size, cut, half, small, &why);
  if(frames > 0 && rename(half, out)) {
    unlink(half), unlink(small);
    frames = -1;
    why = "Couldn't save the picture on the PS5.";
  }
  pthread_mutex_unlock(&converting);
  note("picture of %zu bytes: %s, %d frames, %.1f s", size, frames > 0 ? id : why, frames, seconds() - begin);
  if(frames <= 0) {
    answer_error(fd, 422, why);
    return;
  }
  pthread_mutex_lock(&lock);
  changes++;
  pthread_mutex_unlock(&lock);
  answer(fd, 200, "application/json", text, (size_t)snprintf(text, sizeof(text), "{\"id\":\"%s\",\"quadros\":%d}", id, frames));
}

static void
remove_photo(int fd, const char *id) {
  char path[128];
  int used[USERS], n = 0;
  photo_path(path, sizeof(path), id, 0);
  if(!is_photo(id) || !exists(path)) {
    answer_error(fd, 404, "This picture no longer exists.");
    return;
  }
  pthread_mutex_lock(&lock);
  for(int i = 0; i < USERS; i++) if(choices[i].user && !strcmp(choices[i].photo, id)) used[n++] = choices[i].user;
  pthread_mutex_unlock(&lock);
  while(n) choose(used[--n], "");
  int bad = unlink(path);
  photo_path(path, sizeof(path), id, 1);
  unlink(path);
  pthread_mutex_lock(&lock);
  changes++;
  pthread_mutex_unlock(&lock);
  if(bad) answer_error(fd, 500, "Couldn't delete the picture.");
  else answer_ok(fd);
}

static int
is_user(int user) {
  static user_t who[USERS];
  static pthread_mutex_t mine = PTHREAD_MUTEX_INITIALIZER;
  int known = 0;
  pthread_mutex_lock(&mine);
  for(int n = users(who); n--;) known |= who[n].id == user;
  pthread_mutex_unlock(&mine);
  return known;
}

/* Done; `changed`: it shows once the home screen starts again. */
static void
answer_restart(int fd, int changed) {
  char text[256];
  const char *say = !changed && !home_due ? "Done. See it on the user switching screen." : themed() ? "Done. Restart the PS5 to see it: a theme is applied." :
                      "Done. Close the app to apply: the screen goes black for a few seconds and comes back by itself.";
  answer(fd, 200, "application/json; charset=utf-8", text, (size_t)snprintf(text, sizeof(text), "{\"aviso\":\"%s\"}", say));
}

/* The tick after a name: 1 when it shows once the home screen restarts, 0 when nothing changed, -1 when it failed. */
static int
put_icon(int user, int on) {
  static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;
  char chosen[128];
  chosen_path(chosen, sizeof(chosen), user);
  pthread_mutex_lock(&one);
  int rc = set_badge(user, on);
  if(rc >= 0 && on) write_over(chosen, "1", 1);
  else if(rc >= 0) unlink(chosen);
  pthread_mutex_lock(&lock);
  changes++;
  pthread_mutex_unlock(&lock);
  if(rc > 0) home_due = 1;
  pthread_mutex_unlock(&one);
  return rc;
}

static void
use_icon(int fd, int user, const char *icon) {
  if(*icon && strcmp(icon, "verificado")) {
    answer_error(fd, 400, "This icon doesn't exist.");
    return;
  }
  if(!is_user(user)) {
    answer_error(fd, 404, "This profile no longer exists.");
    return;
  }
  int rc = put_icon(user, *icon != 0);
  if(rc < 0) answer_error(fd, 500, "Couldn't change this profile's icon.");
  else answer_restart(fd, rc);
}

static int
put_name(int user, const char *name) {
  static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;
  pthread_mutex_lock(&one);
  int rc = rename_user(user, name);
  pthread_mutex_unlock(&one);
  pthread_mutex_lock(&lock);
  changes++;
  pthread_mutex_unlock(&lock);
  if(rc > 0) home_due = 1;
  return rc;
}

static void
use_name(int fd, int user, const char *name) {
  if(!good_name(name)) {
    answer_error(fd, 400, "This name won't work. Use 1 to 16 letters; each accented letter counts as 2.");
    return;
  }
  if(!is_user(user)) {
    answer_error(fd, 404, "This profile no longer exists.");
    return;
  }
  int rc = put_name(user, name);
  if(rc < 0) answer_error(fd, 500, "The PS5 didn't accept the new name. The old one stays.");
  else answer_restart(fd, rc);
}

static void
use_photo(int fd, int user, const char *id) {
  char path[128];
  int known = is_user(user);
  photo_path(path, sizeof(path), id, 0);
  if(!known) answer_error(fd, 404, "This profile no longer exists.");
  else if(*id && (!is_photo(id) || !exists(path))) answer_error(fd, 404, "This picture no longer exists.");
  else if(choose(user, id)) answer_error(fd, 500, "Couldn't save the choice on the PS5.");
  else answer_ok(fd);
}

static void
answer_saves(int fd, int user) {
  static const size_t cap = SAVES_MOST;
  char *out = big_new(cap);
  user_t *who = big_new(sizeof(user_t) * USERS);
  int ids[USERS], known = 0, n = who ? users(who) : 0;
  for(int i = 0; i < n; i++) known |= (ids[i] = who[i].id) == user;
  if(!out || !who) answer_error(fd, 500, "The PS5 is out of memory.");
  else if(!known) answer_error(fd, 404, "This profile no longer exists.");
  else answer(fd, 200, "application/json; charset=utf-8", out, saves_list(user, ids, n, out, cap));
  big_free(out), big_free(who);
}

/* 0 with their account; else what was wrong is answered. */
static int
account_of(int fd, int user, uint64_t *account) {
  int at = place_of(user), known = at >= 0 && places[at].has;
  *account = known ? places[at].account : 0;
  if(!is_user(user)) answer_error(fd, 404, "This profile no longer exists.");
  else if(!known && saves_account(user, account)) {
    note("saves: no account for %d (place %d), nor in the saves", user, at);
    answer_error(fd, 409, "The PS5 didn't say which account this profile has. Open a game on it, save once and try again.");
  } else {
    note("saves: the account of %d came %s", user, known ? "from the registry" : "from the saves");
    return 0;
  }
  return -1;
}

/* `from` 0: the user's saves from before the last copy. */
static void
use_saves(int fd, int from, int user, const char *title, int ps4) {
  const char *why = "";
  uint64_t account = 0;
  if(!is_user(user) || (from && !is_user(from))) {
    answer_error(fd, 404, "This profile no longer exists.");
    return;
  }
  if(from && account_of(fd, user, &account)) return;
  __atomic_add_fetch(&copying, 1, __ATOMIC_SEQ_CST);
  int rc = from ? saves_copy(from, user, title, ps4, account, &why) : saves_undo(user, title, ps4, &why);
  __atomic_sub_fetch(&copying, 1, __ATOMIC_SEQ_CST);
  if(rc) answer_error(fd, 409, why);
  else answer_ok(fd);
}

/* ---- backups: the saves are saves.c's; here, how the profile looks: perfil.txt ("<icon> <photo>", either may be "-"), foto.png, mini.png ---- */

static int
copy_picture(const char *from, const char *to) {
  size_t size;
  uint8_t *data = load(from, 2 * (size_t)MOST_BODY, &size);
  int rc = data && size ? write_over(to, (const char *)data, size) : -1;
  big_free(data);
  return rc;
}

static int
keep_looks(const user_t *u, const char *folder) {
  char from[128], to[BACKUP_PATH + 16], text[40];
  for(int small = 0; small < 2 && *u->photo; small++) {
    photo_path(from, sizeof(from), u->photo, small);
    snprintf(to, sizeof(to), "%s/%s", folder, small ? "mini.png" : "foto.png");
    if(copy_picture(from, to)) return -1;
  }
  int n = snprintf(text, sizeof(text), "%s %s\n", u->badge ? "verificado" : "-", *u->photo ? u->photo : "-");
  snprintf(to, sizeof(to), "%s/perfil.txt", folder);
  return write_over(to, text, (size_t)n);
}

static void
new_backup(int fd, int user, int looks) {
  char id[BACKUP_ID], folder[BACKUP_PATH], text[80];
  const char *why;
  uint64_t account;
  user_t *who = big_new(sizeof(user_t) * USERS), *u = NULL;
  for(int n = who ? users(who) : 0; n--;) if(who[n].id == user) u = &who[n];
  if(!account_of(fd, user, &account)) {
    if(!u) answer_error(fd, 500, "The PS5 is out of memory.");
    else if(backup_new(user, account, u->name, id, folder, &why)) answer_error(fd, 409, why);
    else if(looks && keep_looks(u, folder)) answer_error(fd, 409, "Couldn't write to the USB drive. Does it have free space, and is it not write-protected?");
    else answer(fd, 200, "application/json", text, (size_t)snprintf(text, sizeof(text), "{\"id\":\"%s\"}", id));
  }
  big_free(who);
}

/* The photo, the name and the icon of a backup. */
static void
restore_looks(int fd, int user, const char *id) {
  char folder[BACKUP_PATH], from[BACKUP_PATH + 16], to[128], half[140], name[64], icon[12], photo[12];
  size_t size;
  if(!is_user(user)) {
    answer_error(fd, 404, "This profile no longer exists.");
    return;
  }
  int there = !backup_find(id, folder, name);
  if(there) snprintf(from, sizeof(from), "%s/perfil.txt", folder);
  char *text = there ? (char *)load(from, 64, &size) : NULL;
  int ok = text && sscanf(text, "%11s %11s", icon, photo) == 2;
  big_free(text);
  if(!ok) {
    answer_error(fd, 409, "Couldn't find the picture and name in this backup. Is the USB drive connected?");
    return;
  }
  const char *wrong = NULL;
  int changed = 0, rc = 0;
  if(!is_photo(photo)) rc = choose(user, "");
  else {
    photo_path(to, sizeof(to), photo, 0);
    if(!exists(to)) {   /* (deleted here since, or another console) */
      for(int small = 1; small >= 0 && !rc; small--) {
        photo_path(to, sizeof(to), photo, small);
        snprintf(from, sizeof(from), "%s/%s", folder, small ? "mini.png" : "foto.png");
        snprintf(half, sizeof(half), "%s.meio", to);
        rc = copy_picture(from, half) || (!small && photo_frames(half) < 1) || rename(half, to);
        if(rc) unlink(half);
      }
    }
    rc = rc || choose(user, photo);
  }
  if(rc) wrong = "Couldn't restore the picture from the backup.";
  if(!good_name(name) || (rc = put_name(user, name)) < 0) wrong = "The PS5 didn't accept the name from the backup.";
  else changed |= rc;
  int on = !strcmp(icon, "verificado");   /* (older backups may say "plus": there is no such icon any more) */
  if(on || badge_of(user)) {
    if((rc = put_icon(user, on)) < 0) wrong = "Couldn't restore the icon from the backup.";
    else changed |= rc;
  }
  note("backup: look of %s to %d: %s", id, user, wrong ? wrong : "ok");
  if(wrong) answer_error(fd, 500, wrong);
  else answer_restart(fd, changed);
}

static void
use_backup(int fd, int back, int user, const char *id, const char *title, int ps4) {
  const char *why = "";
  uint64_t account;
  if(account_of(fd, user, &account)) return;
  __atomic_add_fetch(&copying, 1, __ATOMIC_SEQ_CST);
  int rc = back ? backup_get(user, title, ps4, account, id, &why) : backup_put(user, title, ps4, id, &why);
  __atomic_sub_fetch(&copying, 1, __ATOMIC_SEQ_CST);
  if(rc) answer_error(fd, 409, why);
  else answer_ok(fd);
}

static void
answer_backups(int fd) {
  char *out = big_new(SAVES_MOST);
  if(out) answer(fd, 200, "application/json; charset=utf-8", out, backup_list(out, SAVES_MOST));
  else answer_error(fd, 500, "The PS5 is out of memory.");
  big_free(out);
}

/* ---- trophies: modulo.c's, in the home screen ---- */

static int
is_set(const char *s) {   /* "NPWR12345_00" */
  return strlen(s) == 12 && !strncmp(s, "NPWR", 4) && strspn(s + 4, "0123456789") == 5 && s[9] == '_' && strspn(s + 10, "0123456789") == 2;
}

/* The console's own picture of a kind of trophy (1 platinum ... 4 bronze), the larger of the sizes it has. The file's
   parts, as ps5-theme (Blaze414) and ZhiThemes (Zhi) found them: where the tree, the names and the pictures are; an
   element of the tree is 7 numbers (the second: how many attributes) and 4 for each attribute (name, type, two values),
   type 9 being its own name and type 8 a picture's place and size. */
static void
answer_grade(int fd, int grade) {
  static const char *const names[] = {"platinum", "gold", "silver", "bronze"};
  enum { TREE = 2, NAMES = 4, PICTURES = 18, MOST = 16 << 20 };
  char name[48];
  uint32_t head[20], at = 0, size = 0;
  uint8_t *all = NULL, *got = NULL;
  int file = grade < 1 || grade > 4 ? -1 : open(PICTURES_AT, O_RDONLY);
  if(file >= 0 && pread(file, head, sizeof(head), 0) == (ssize_t)sizeof(head) && !memcmp(head, "RCOF", 4) && head[PICTURES] <= MOST
     && (uint64_t)head[TREE] + head[TREE + 1] <= head[PICTURES] && (uint64_t)head[NAMES] + head[NAMES + 1] <= head[PICTURES]
     && (all = big_new(head[PICTURES] + 8)) && pread(file, all, head[PICTURES], 0) == (ssize_t)head[PICTURES]) {
    snprintf(name, sizeof(name), "iconid_trophy_grade%d_%s", grade, names[grade - 1]);
    memset(all + head[PICTURES], 0, 8);   /* (the last name ends) */
    for(uint32_t o = head[TREE], end = o + head[TREE + 1], mine = 0; !mine && end - o >= 28;) {
      uint32_t count, a[4];
      memcpy(&count, all + o + 4, 4);
      o += 28;
      if(count > (end - o) / 16) break;
      for(at = size = 0; count; count--, o += 16) {
        memcpy(a, all + o, 16);
        if(a[1] == 9 && a[2] < head[NAMES + 1]) mine |= !strcmp((char *)all + head[NAMES] + a[2] + 4, name);
        if(a[1] == 8 && a[3] > size) at = a[2], size = a[3];
      }
      if(!mine) size = 0;
    }
    if(size > 8 && size <= MOST && (got = big_new(size)) && pread(file, got, size, (off_t)head[PICTURES] + at) != (ssize_t)size) size = 0;
  }
  if(file >= 0) close(file);
  if(got && size > 8 && !memcmp(got, "\x89PNG", 4)) answer(fd, 200, "image/png", got, size);
  else answer_error(fd, 404, "No icon.");
  big_free(got);
  big_free(all);
}

/* `op`: 'L' the user's sets, 'R' one set's trophies, 'I' is `trophy`'s picture (-1: the set's), 'D' unlocks `trophy` (-1: all of the set). */
static void
use_trophies(int fd, char op, int user, const char *set, int ps5, int trophy) {
  char text[80];
  const char *why = "";
  size_t size = 0;
  if(!is_user(user)) answer_error(fd, 404, "This profile no longer exists.");
  else if(op != 'L' && (!is_set(set) || trophy < -1 || trophy > 4095)) answer_error(fd, 400, "Invalid request.");
  else {
    snprintf(text, sizeof(text), "%c %d %d %s %d", op, user, ps5, op == 'L' ? "-" : set, trophy);
    char *got = ask_module(text, &size, &why);
    if(op != 'I') note("trophies %s: %s", text, got ? "answered" : why);
    if(!got) answer_error(fd, 503, why);
    else if(op == 'I') {
      if(size > 8 && !memcmp(got, "\x89PNG", 4)) answer(fd, 200, "image/png", got, size);
      else answer_error(fd, 404, "No icon.");
    }
    else answer(fd, strncmp(got, "{\"erro\"", 7) ? 200 : 409, "application/json; charset=utf-8", got, size);
    big_free(got);
  }
}

/* The body of a request (big_free), whose first bytes came with its head; NULL when it didn't all come. */
static uint8_t *
body_of(int fd, const char *first, size_t have, size_t size) {
  uint8_t *body = big_new(size + 1);
  if(!body) return NULL;
  if(have > size) have = size;
  memcpy(body, first, have);
  while(have < size) {
    ssize_t n = recv(fd, body + have, size - have, 0);
    if(n <= 0) {
      big_free(body);
      return NULL;
    }
    have += (size_t)n;
  }
  body[size] = 0;
  return body;
}

/* The value of `name` in the address's query, with its %xx undone; "" without one. */
static void
value(const char *path, const char *name, char *out, size_t cap) {
  size_t len = strlen(name), n = 0;
  const char *p = strchr(path, '?');
  while(p && (strncmp(p + 1, name, len) || p[1 + len] != '=')) p = strchr(p + 1, '&');
  if(p) for(p += len + 2; *p && *p != '&' && n + 1 < cap; p++) {
    unsigned byte;
    if(*p == '%' && p[1] && p[2] && sscanf(p + 1, "%2x", &byte) == 1) {
      out[n++] = (char)byte;
      p += 2;
    } else out[n++] = *p;
  }
  out[n] = 0;
}

static void
serve(const visitor_t *v) {
  char head[8192], method[8], path[256], id[16], number[16], icon[16], name[32], game[16], kind[8], giver[16], backup[BACKUP_ID], looks[4], set[16], trophy[8], reply[16];
  size_t got = 0;
  char *end = NULL;
  while(!end && got < sizeof(head) - 1) {
    ssize_t n = recv(v->fd, head + got, sizeof(head) - 1 - got, 0);
    if(n <= 0) return;
    got += (size_t)n;
    head[got] = 0;
    end = strstr(head, "\r\n\r\n");
  }
  if(!end || sscanf(head, "%7s %255s", method, path) != 2) {
    answer_error(v->fd, 400, "Invalid request.");
    return;
  }
  size_t before = (size_t)(end + 4 - head);
  end[2] = 0;
  const char *length = strcasestr(head, "\r\ncontent-length:");
  long size = length ? strtol(length + 17, NULL, 10) : 0;
  int is = strcspn(path, "?");
#define AT(m, p) (!strcmp(method, m) && is == (int)strlen(p) && !strncmp(path, p, strlen(p)))
  value(path, "foto", id, sizeof(id));
  value(path, "usuario", number, sizeof(number));
  value(path, "icone", icon, sizeof(icon));
  value(path, "nome", name, sizeof(name));
  value(path, "jogo", game, sizeof(game));
  value(path, "tipo", kind, sizeof(kind));
  value(path, "de", giver, sizeof(giver));
  value(path, "backup", backup, sizeof(backup));
  value(path, "perfil", looks, sizeof(looks));
  value(path, "conjunto", set, sizeof(set));
  value(path, "trofeu", trophy, sizeof(trophy));
  value(path, "pedido", reply, sizeof(reply));
  int user = (int)strtol(number, NULL, 10), from = (int)strtol(giver, NULL, 10), ps4 = !strcmp(kind, "ps4");

  if(!strcmp(method, "GET")) {
    if(AT("GET", "/")) answer(v->fd, 200, "text/html; charset=utf-8", page_html, (size_t)(page_html_end - page_html));
    else if(AT("GET", "/api/estado")) answer_state(v->fd);
    else if(AT("GET", "/api/original")) answer_original(v->fd, user);
    else if((AT("GET", "/api/foto") || AT("GET", "/api/mini")) && is_photo(id)) {
      char file[128];
      photo_path(file, sizeof(file), id, path[5] == 'm');
      answer_file(v->fd, file);
    } else if(AT("GET", "/api/saves") && v->near) answer_saves(v->fd, user);
    else if(AT("GET", "/api/backups") && v->near) answer_backups(v->fd);
    else if(AT("GET", "/api/trofeus") && v->near) use_trophies(v->fd, 'L', user, "", 0, 0);
    else if(AT("GET", "/api/trofeus/lista") && v->near) use_trophies(v->fd, 'R', user, set, !ps4, 0);
    else if(AT("GET", "/api/trofeus/icone") && *trophy && v->near) use_trophies(v->fd, 'I', user, set, !ps4, (int)strtol(trophy, NULL, 10));
    else if(AT("GET", "/api/trofeus/tipo")) answer_grade(v->fd, (int)strtol(trophy, NULL, 10));
    else if(AT("GET", "/api/capa")) {
      char file[512];
      if(saves_picture(v->near && is_user(user) ? user : 0, game, ps4, file, sizeof(file))) answer_error(v->fd, 404, "No cover.");
      else answer_file(v->fd, file);
    } else answer_error(v->fd, 404, "Not found.");
    return;
  }
  /* A page of another site can't send this header without asking first, which nothing here allows. */
  if(strcmp(method, "POST") || !strcasestr(head, "\r\nx-veyra: 1\r\n")) {
    answer_error(v->fd, 403, "Request refused.");
    return;
  }
  if(AT("POST", "/api/foto")) {
    if(size < 1 || size > MOST_BODY) {
      answer_error(v->fd, 413, "The file is too big. The limit is 32 MB.");
      return;
    }
    uint8_t *body = body_of(v->fd, head + before, got - before, (size_t)size);
    if(body) {
      const char *const names[] = {"x", "y", "lado"};
      int part[3];
      for(int i = 0; i < 3; i++) {
        value(path, names[i], number, sizeof(number));
        part[i] = *number ? (int)strtol(number, NULL, 10) : i < 2 ? 5000 : 10000;
      }
      take_photo(v->fd, body, (size_t)size, &(photo_cut_t){part[0], part[1], part[2]});
    }
    else answer_error(v->fd, 400, "The picture didn't arrive whole. Send it again.");
    big_free(body);
  } else if(!v->near) answer_error(v->fd, 403, "This can only be done in the app on the PS5.");   /* the phone only sends pictures */
  else if(AT("POST", "/api/usar")) use_photo(v->fd, user, id);
  else if(AT("POST", "/api/nome")) use_name(v->fd, user, name);
  else if(AT("POST", "/api/icone")) use_icon(v->fd, user, icon);
  else if(AT("POST", "/api/saves/copiar") && from > 0) use_saves(v->fd, from, user, game, ps4);
  else if(AT("POST", "/api/saves/voltar")) use_saves(v->fd, 0, user, game, ps4);
  else if(AT("POST", "/api/backup/novo")) new_backup(v->fd, user, *looks == '1');
  else if(AT("POST", "/api/backup/guardar")) use_backup(v->fd, 0, user, backup, game, ps4);
  else if(AT("POST", "/api/backup/restaurar")) use_backup(v->fd, 1, user, backup, game, ps4);
  else if(AT("POST", "/api/backup/perfil")) restore_looks(v->fd, user, backup);
  else if(AT("POST", "/api/trofeus/liberar") && *trophy) use_trophies(v->fd, 'D', user, set, !ps4, (int)strtol(trophy, NULL, 10));
  else if(AT("POST", "/api/modulo") && size > 0 && size <= 1 << 20) {
    char *text = (char *)body_of(v->fd, head + before, got - before, (size_t)size);
    if(text && job_answered((unsigned)strtoul(reply, NULL, 10), text, (size_t)size)) big_free(text);
    answer_ok(v->fd);
  } else if(AT("POST", "/api/apagar")) remove_photo(v->fd, id);
  else if(AT("POST", "/api/sair")) {
    quitting = 1;
    answer_ok(v->fd);
  } else answer_error(v->fd, 404, "Not found.");
}

static void *
visit(void *arg) {
  visitor_t v = *(visitor_t *)arg;
  free(arg);
  serve(&v);
  shutdown(v.fd, SHUT_WR);
  close(v.fd);
  __atomic_sub_fetch(&visitors, 1, __ATOMIC_SEQ_CST);
  return NULL;
}

/* Another copy, sent before: asked to end, as this one takes its place. */
static void
replace_other(void) {
  int s = socket(AF_INET, SOCK_STREAM, 0);
  struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons(PORT), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  static const char ask[] = "POST /api/sair HTTP/1.1\r\nHost: ps5\r\nX-Veyra: 1\r\nContent-Length: 0\r\n\r\n";
  char text[256];
  if(s >= 0 && !connect(s, (struct sockaddr *)&to, sizeof(to)) && send(s, ask, sizeof(ask) - 1, MSG_NOSIGNAL) > 0) while(recv(s, text, sizeof(text), 0) > 0);
  if(s >= 0) close(s);
}

static int
web_socket(void) {
  int s = socket(AF_INET, SOCK_STREAM, 0), one = 1;
  struct timeval one_second = {1, 0};
  struct sockaddr_in here = {.sin_family = AF_INET, .sin_port = htons(PORT), .sin_addr.s_addr = htonl(INADDR_ANY)};
  if(s < 0) return -1;
  setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &one_second, sizeof(one_second));   /* (accept looks up at `quitting`) */
  if(bind(s, (struct sockaddr *)&here, sizeof(here)) || listen(s, 16)) {
    close(s);
    return -1;
  }
  return s;
}

/* The system's own log. It has one reader at a time: where a program shares it already, from that one. */
static int
open_said(void) {
  int fd = open(KLOG, O_RDONLY | O_NONBLOCK);
  if(fd >= 0) return fd;
  struct sockaddr_in at = {.sin_family = AF_INET, .sin_port = htons(3232), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  if((fd = socket(AF_INET, SOCK_STREAM, 0)) < 0) return -1;
  if(!connect(fd, (struct sockaddr *)&at, sizeof(at)) && !fcntl(fd, F_SETFL, O_NONBLOCK)) return fd;
  close(fd);
  return -1;
}

/* Ten minutes of the system's log, 4 MB at most, and the app kept attached for as long as this program runs. */
static void
watch_app(void) {
  char part[8192];
  int in = open_said(), out = open(SAID, O_WRONLY | O_CREAT | O_TRUNC, 0644), failed = 0;
  size_t left = 4 << 20;
  double end = seconds() + 600, looked = 0;
  note("system log: %s", in < 0 ? "did not open" : "reading for 10 minutes");
  while(!quitting) {
    ssize_t n = in < 0 ? 0 : read(in, part, sizeof(part));
    if(n > 0 && out >= 0) {
      if((size_t)n > left) n = (ssize_t)left;
      left -= (size_t)n;
      if(write(out, part, (size_t)n) != n) left = 0;
    }
    if(in >= 0 && (!left || seconds() > end)) {
      close(in);
      in = -1;
    }
    if(seconds() - looked > 5 && !game_open() && !own_app_open()) {
      int rc = app_again();
      if(rc && rc != failed) note("app: the folder had been detached%s", rc > 0 ? ", attached again" : " and did not come back");
      failed = rc < 0 ? rc : 0;
      looked = seconds();
    }
    if(n <= 0) usleep(200 * 1000);
  }
  if(in >= 0) close(in);
  if(out >= 0) close(out);
}

/* Apart from the rest: the system's installer takes its time. */
static void *
install_app(void *unused) {
  char text[240];
  int installed = app_install(WORK "/app-instalado.txt"), why = errno, code = 0;
  if(installed == APP_FAILED) {
    snprintf(text, sizeof(text), why == ENOSPC ? "Veyra Manager: not enough space on the PS5 to install the app." : "Veyra Manager: couldn't install the app (error %d).", why);
    show(text);
  } else {
    int shown = app_show(WORK "/app-icone.txt", &code);
    if(shown == APP_FAILED) {
      snprintf(text, sizeof(text), "Veyra Manager: couldn't add the icon under Media (0x%08x). Restart the PS5 and send it again.", (unsigned)code);
      show(text);
    } else if(shown == APP_NEW) show("Veyra Manager installed! The icon is under Media, on the home screen.");
    else if(installed != APP_SAME) show("Veyra Manager updated. If the app is open, close it and open it again.");
  }
  installing = 0;
  if(installed != APP_FAILED) watch_app();
  return unused;
}

static int
run(void) {
  if(enter()) {
    show("Veyra Manager: no permission. Is the PS5 jailbroken?");
    return 1;
  }
  replace_other();
  int module = -1, web = -1;
  for(int i = 0; i < 60 && (module < 0 || web < 0); i++) {   /* the other one may be in the middle of something */
    if(module < 0) module = module_socket();
    if(web < 0) web = web_socket();
    if(module < 0 || web < 0) usleep(500 * 1000);
  }
  if(mkdir(WORK, 0777) && errno != EEXIST) {
    show("Veyra Manager: couldn't write to the PS5. Is there free space?");
    return 1;
  }
  mkdir(PHOTOS, 0777);
  note("firmware %x.%02x, version %s", firmware() >> 8, firmware() & 0xff, VERSION);
  if(module < 0 || web < 0) {
    show("Veyra Manager: couldn't start. Restart the PS5 and send it again.");
    return 1;
  }
  static user_t all[USERS];
  read_registry();
  int in_registry = 0, count = users(all);
  for(int i = 0; i < count; i++) in_registry += place_of(all[i].id) >= 0;
  note("users: %d, %d of them in the registry", count, in_registry);
  read_choices();
  keep_badges(all, count);

  pthread_t keeper, thread;
  pthread_attr_t small;
  pthread_attr_init(&small);
  pthread_attr_setstacksize(&small, 1 << 20);
  installing = 1;
  if(pthread_create(&thread, &small, install_app, NULL)) return 1;
  pthread_detach(thread);
  if(pthread_create(&keeper, &small, keep_module, (void *)(intptr_t)module)) return 1;
  while(!quitting) {
    struct sockaddr_in from;
    socklen_t len = sizeof(from);
    int fd = accept(web, (struct sockaddr *)&from, &len);
    if(fd < 0) {
      if(errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) usleep(100 * 1000);
      continue;
    }
    struct timeval patience = {20, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &patience, sizeof(patience));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &patience, sizeof(patience));
    visitor_t *v = malloc(sizeof(*v));
    if(v) *v = (visitor_t){fd, ntohl(from.sin_addr.s_addr) >> 24 == 127};
    if(!v || __atomic_add_fetch(&visitors, 1, __ATOMIC_SEQ_CST) > 12 || pthread_create(&thread, &small, visit, v)) {
      if(v) __atomic_sub_fetch(&visitors, 1, __ATOMIC_SEQ_CST);
      free(v);
      close(fd);
      continue;
    }
    pthread_detach(thread);
  }
  close(web);
  pthread_join(keeper, NULL);
  close(module);
  for(int i = 0; (i < 40 && __atomic_load_n(&visitors, __ATOMIC_SEQ_CST)) || copying || (installing && i < 180); i++) usleep(500 * 1000);
  note("end: another copy took over");
  return 0;
}

int
main(void) {
  signal(SIGPIPE, SIG_IGN);   /* (the loader may close the connection that is this program's output) */
  sigset_t pipe;              /* and never delivered, in the moment saves.c has it as it was: the threads get this too */
  sigemptyset(&pipe);
  sigaddset(&pipe, SIGPIPE);
  pthread_sigmask(SIG_BLOCK, &pipe, NULL);
  int rc = run();
  leave();
  _exit(rc);
}
