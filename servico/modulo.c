/* The part that runs inside the home screen (SceShellUI), put there by servico.c: a user's picture is loaded from the
   animated PNG chosen for them, with the option that makes the console's own image box play it. Nothing of the console's
   changes on disk, and it is gone with the home screen's process. Trophies are seen to from here too (trofeus.h).
   SPDX-License-Identifier: GPL-3.0-or-later

   How the home screen loads and plays these pictures was found by LiveShell Engine (ZiZc3, GPL-3.0): this follows its
   src/liveshell_shellui.cpp. The jump over a function's start follows AniketosHEN 2.0's and OnionHEN's detour library
   (GPL-3.0), whose instruction mover is in terceiros/. */

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include <aniketos/hotpatch.h>
#include <aniketos/x64_relocator.h>

typedef void *Obj;

/* Filled in by servico.c in its copy of this program, found by the mark. */
volatile struct {
  char mark[16];
  int32_t port, web;   /* web: where servico.c takes a job's answer */
} config = {"VEYRA-MODULO-01", 0, 0};

#define PHOTOS "/veyra-manager/fotos/"   /* in the path of every picture of ours, and of no other */

static void say(char kind, const char *format, ...) __attribute__((format(printf, 2, 3)));

#include "trofeus.h"

/* ---- texts ---- */

/* The user whose picture this address is ("profilecache:image/face/default?userid=<id>&size=m"), or 0. */
static long
face_user(const char *text) {
  const char *face = strstr(text, "profilecache:image/face/");
  const char *id = face ? strstr(face, "userid") : NULL;
  if(!id) return 0;
  id += 6;
  if(*id == '=') id++;
  else if(!strncmp(id, "%3d", 3) || !strncmp(id, "%3D", 3)) id += 3;
  else return 0;
  return strtol(id, NULL, 0);
}

/* The JSON `text` with another value for its "uri": 0 when done. */
static int
with_uri(const char *text, const char *uri, char *out, size_t cap) {
  const char *key = strstr(text, "\"uri\"");
  const char *from = key ? strchr(key + 5, '"') : NULL;
  const char *to = from ? strchr(from + 1, '"') : NULL;
  if(!to) return -1;
  int n = snprintf(out, cap, "%.*s%s%s", (int)(from + 1 - text), text, uri, to);
  return n > 0 && (size_t)n < cap ? 0 : -1;
}

/* ---- who has which picture ---- */

enum { USERS = 16, PATH = 96 };
typedef struct { long user; char path[PATH]; } choice_t;

/* The service's "U" message: a line "<user id> <path>" for each user with a picture. */
static int
read_choices(const char *text, choice_t *out) {
  int n = 0;
  while(*text && n < USERS) {
    char *end;
    long user = strtol(text, &end, 10);
    const char *stop = strchr(end, '\n');
    if(user <= 0 || end == text || *end != ' ' || !stop) break;
    size_t len = (size_t)(stop - end - 1);
    if(len && len < PATH) {
      out[n].user = user;
      memcpy(out[n].path, end + 1, len);
      out[n++].path[len] = 0;
    }
    text = stop + 1;
  }
  return n;
}

/* ---- a jump at the start of a function ---- */

enum { JUMP = 14, PAGE = 0x4000 };

#ifdef __PROSPERO__
#include <ps5/kernel.h>
static int (*p_mprotect)(void *, size_t, int);

static int
make_writable(uintptr_t at, size_t len) {
  uintptr_t start = at & ~(uintptr_t)(PAGE - 1), end = (at + len + PAGE - 1) & ~(uintptr_t)(PAGE - 1);
  int all = PROT_READ | PROT_WRITE | PROT_EXEC;
  if(p_mprotect && p_mprotect((void *)start, end - start, all) >= 0) return 0;
  return kernel_mprotect(getpid(), (intptr_t)start, end - start, all);
}
#else   /* on the PC, for modulo_test.c */
static int
make_writable(uintptr_t at, size_t len) {
  uintptr_t start = at & ~(uintptr_t)4095, end = (at + len + 4095) & ~(uintptr_t)4095;
  return mprotect((void *)start, end - start, PROT_READ | PROT_WRITE | PROT_EXEC);
}
#endif

/* A page for the moved instructions, close enough for their 32-bit distances. */
static uint8_t *
page_near(uintptr_t target) {
  const intptr_t step = 64 << 20;
  for(int i = 0; i <= 62; i++) {
    uintptr_t hint = target + (uintptr_t)((i + 1) / 2 * (i % 2 ? step : -step));
    void *page = mmap((void *)hint, PAGE, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if(page == MAP_FAILED) page = mmap((void *)hint, PAGE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if(page == MAP_FAILED) continue;
    intptr_t far = (intptr_t)((uintptr_t)page - target);
    if(far > -0x7ff00000L && far < 0x7ff00000L && !make_writable((uintptr_t)page, PAGE)) return page;
    munmap(page, PAGE);
  }
  return NULL;
}

/* From now on calls to `at` go to `hook`; `*original` runs what was there. NULL when done, else what went wrong, with
   nothing changed. */
static const char *
detour(uintptr_t at, void *hook, void **original) {
  struct aniketos_x64_atomic_patch patch;
  struct aniketos_x64_relocate_result moved;
  if(!at) return "funcao nao encontrada";
  if(at % ANIKETOS_X64_ATOMIC_PATCH_SIZE) return "funcao desalinhada";
  if(make_writable(at, 32)) return "memoria protegida";
  if(!memcmp((void *)at, "\xff\x25\0\0\0", 6)) return "ja alterada por outro app";
  if(!aniketos_x64_build_atomic_patch(at, (const uint8_t *)at, (uintptr_t)hook, &patch)) return "salto";
  uint8_t *page = page_near(at);
  if(!page) return "sem memoria por perto";
  if(!aniketos_x64_relocate((const uint8_t *)at, at, page, (uintptr_t)page, JUMP, ANIKETOS_X64_TRAMPOLINE_CAPACITY, &moved)) {
    munmap(page, PAGE);
    return aniketos_x64_relocate_error_string(moved.error);
  }
  *original = page;
  uint64_t was[2], now[2];
  memcpy(was, patch.expected, 16);
  memcpy(now, patch.desired, 16);
  unsigned char done;
  __asm__ volatile("lock; cmpxchg16b %1; sete %0" : "=q"(done), "+m"(*(volatile __int128 *)at), "+a"(was[0]), "+d"(was[1])
                   : "b"(now[0]), "c"(now[1]) : "cc", "memory");
  if(done) return NULL;
  *original = NULL;
  munmap(page, PAGE);
  return "mudou durante a troca";
}

#ifdef __PROSPERO__
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>

/* To servico.c, which writes the log (the home screen may write very little to disk) and says who has which picture.
   Connected, so that nothing but the service is heard. */
static int line = -1;

static void
say(char kind, const char *format, ...) {
  char text[1024] = {kind};
  va_list ap;
  va_start(ap, format);
  int n = vsnprintf(text + 1, sizeof(text) - 1, format, ap);
  va_end(ap);
  if(n < 0) return;
  if(n > (int)sizeof(text) - 2) n = (int)sizeof(text) - 2;
  send(line, text, (size_t)n + 1, MSG_DONTWAIT);
}

/* ---- Mono, which runs the home screen ---- */

#define MONO(X) \
  X(Obj, mono_get_root_domain, (void)) \
  X(Obj, mono_thread_attach, (Obj domain)) \
  X(Obj, mono_domain_assembly_open, (Obj domain, const char *path)) \
  X(Obj, mono_assembly_get_image, (Obj assembly)) \
  X(int, mono_image_get_table_rows, (Obj image, int table)) \
  X(Obj, mono_class_get, (Obj image, uint32_t token)) \
  X(const char *, mono_class_get_name, (Obj klass)) \
  X(Obj, mono_class_get_parent, (Obj klass)) \
  X(Obj, mono_class_get_method_from_name, (Obj klass, const char *name, int count)) \
  X(Obj, mono_class_get_property_from_name, (Obj klass, const char *name)) \
  X(Obj, mono_property_get_get_method, (Obj property)) \
  X(Obj, mono_property_get_set_method, (Obj property)) \
  X(Obj, mono_object_get_class, (Obj object)) \
  X(Obj, mono_object_new, (Obj domain, Obj klass)) \
  X(void *, mono_object_unbox, (Obj object)) \
  X(Obj, mono_object_to_string, (Obj object, Obj *exception)) \
  X(Obj, mono_string_new, (Obj domain, const char *text)) \
  X(Obj, mono_runtime_invoke, (Obj method, Obj object, void **args, Obj *exception)) \
  X(void *, mono_compile_method, (Obj method)) \
  X(uint32_t, mono_gchandle_new, (Obj object, int pinned))
#define X(type, name, args) static type (*name) args;
MONO(X)
#undef X

static Obj domain;

/* A System.String as ASCII, without asking Mono: this sees every picture the home screen loads. */
static size_t
ascii(Obj string, char *out, size_t cap) {
  size_t n = 0;
  if(string) {
    int32_t len = *(const int32_t *)((const char *)string + 16);
    const uint16_t *c = (const uint16_t *)((const char *)string + 20);
    for(int32_t i = 0; i < len && n + 1 < cap; i++) out[n++] = c[i] < 0x80 ? (char)c[i] : '?';
  }
  out[n] = 0;
  return n;
}

static Obj
find_class(const char *dll, const char *name) {
  char path[160];
  snprintf(path, sizeof(path), "/system_ex/common_ex/lib/%s.dll", dll);
  Obj assembly = mono_domain_assembly_open(domain, path);
  Obj image = assembly ? mono_assembly_get_image(assembly) : NULL;
  int rows = image ? mono_image_get_table_rows(image, 2) : 0;
  for(int i = 2; i <= rows; i++) {
    Obj klass = mono_class_get(image, 0x02000000u | (uint32_t)i);
    const char *n = klass ? mono_class_get_name(klass) : NULL;
    if(n && !strcmp(n, name)) return klass;
  }
  say('L', "%s em %s: nao encontrado (%d classes)", name, dll, rows);
  return NULL;
}

static Obj
method_of(Obj klass, const char *name, int count) {
  Obj m = NULL;
  for(; klass && !m; klass = mono_class_get_parent(klass)) m = mono_class_get_method_from_name(klass, name, count);
  return m;
}

static Obj
property_of(Obj klass, const char *name) {
  Obj p = NULL;
  for(; klass && !p; klass = mono_class_get_parent(klass)) p = mono_class_get_property_from_name(klass, name);
  return p;
}

/* Whether it ran without an exception; `result` may be NULL. */
static int
run(const char *what, Obj method, Obj object, void **args, Obj *result) {
  Obj exception = NULL, inner = NULL, r;
  if(!method) {
    say('L', "%s: nao existe", what);
    return 0;
  }
  r = mono_runtime_invoke(method, object, args, &exception);
  if(result) *result = exception ? NULL : r;
  if(!exception) return 1;
  char text[600];
  Obj string = mono_object_to_string(exception, &inner);
  ascii(inner ? NULL : string, text, sizeof(text));
  say('L', "%s: excecao %s", what, text);
  return 0;
}

static int
set(Obj object, const char *name, void *value) {
  Obj p = property_of(mono_object_get_class(object), name);
  return run(name, p ? mono_property_get_set_method(p) : NULL, object, &value, NULL);
}

static Obj
instance_of(Obj klass) {
  Obj p = klass ? property_of(klass, "Instance") : NULL, r = NULL;
  if(p) run("Instance", mono_property_get_get_method(p), NULL, NULL, &r);
  return r;
}

/* ---- the picture ---- */

static struct {
  long user;
  const char *volatile shown;   /* ours, once decoded: takes the place of the user's own. Never freed: other threads read it */
  char want[PATH], tried[PATH];
  Obj decoder;
  unsigned since;
} slots[USERS];

static const char *
shown_for(long user) {
  for(int i = 0; user && i < USERS; i++) if(slots[i].user == user) return slots[i].shown;
  return NULL;
}

/* From the thread that listens to the one that owns the screen. */
static choice_t inbox[USERS];
static int inbox_count;
static volatile int inbox_full;

static volatile unsigned ticks;
static Obj options_class, json_parse;

/* `option` (may be NULL) or a copy of it, with the animation on. */
static Obj
animated(Obj option) {
  Obj o = NULL;
  uint8_t yes = 1;
  int mode = 2;   /* ProgressiveDecode */
  if(option) run("ImageOptions.Clone", method_of(mono_object_get_class(option), "Clone", 0), option, NULL, &o);
  if(!o) {
    o = mono_object_new(domain, options_class);
    if(!o || !run("ImageOptions()", mono_class_get_method_from_name(options_class, ".ctor", 0), o, NULL, NULL)) return NULL;
  }
  if(!set(o, "IsAnimatedImage", &yes)) return NULL;
  set(o, "AnimationDecodeMode", &mode);
  return o;
}

/* As AniketosHEN does on 14.x: the image box is told to play, and to start again at the end. */
static void
keep_playing(Obj box) {
  static const char *const names[] = {"Loop", "Autoplay"};
  static int said;
  uint8_t yes = 1;
  for(int i = 0; i < 2; i++) {
    int has = property_of(mono_object_get_class(box), names[i]) != NULL, ok = has && set(box, names[i], &yes);
    if(said < 6) {
      said++;
      say('L', "%s.%s: %s", mono_class_get_name(mono_object_get_class(box)), names[i], ok ? "ok" : has ? "falhou" : "nao existe");
    }
  }
}

/* ImageAsset.LoadAsync(uri, action, option): every picture goes through it. */
static Obj (*load_original)(Obj, Obj, Obj);

static Obj
load_hook(Obj uri, Obj action, Obj option) {
  char text[256];
  ascii(uri, text, sizeof(text));
  const char *mine = shown_for(face_user(text));
  if(mine || strstr(text, PHOTOS)) {
    Obj o = animated(option), ours = mine ? mono_string_new(domain, mine) : uri;
    if(o && ours) return load_original(ours, action, o);
  }
  static int said;
  if(said < 10 && strstr(text, "verified")) said++, say('L', "icone pedido: %.300s", text);   /* (whether the tick after a name shows) */
  return load_original(uri, action, option);
}

/* ReactImageBox.set_Source(JObject): the address is changed here too, as the image cache answers for the console's own
   without loading anything. */
static void (*source_original)(Obj, Obj);

static void
source_hook(Obj self, Obj source) {
  char text[1024], changed[1400];
  Obj exception = NULL, parsed = NULL;
  const char *mine = NULL;
  if(source && json_parse) {
    Obj string = mono_object_to_string(source, &exception);
    int whole = !exception && ascii(string, text, sizeof(text)) < sizeof(text) - 1;
    if(whole) mine = shown_for(face_user(text));
    if(mine && !with_uri(text, mine, changed, sizeof(changed))) {
      void *args[1] = {mono_string_new(domain, changed)};
      run("JObject.Parse", json_parse, NULL, args, &parsed);
    }
  }
  source_original(self, parsed ? parsed : source);
  if(parsed) keep_playing(self);
}

static int
hook(const char *dll, const char *klass, const char *name, int count, void *to, void **original) {
  Obj k = find_class(dll, klass), m = k ? mono_class_get_method_from_name(k, name, count) : NULL;
  uintptr_t at = m ? (uintptr_t)mono_compile_method(m) : 0;
  pid_t pid = getpid();
  uint64_t own = kernel_get_ucred_authid(pid);
  kernel_set_ucred_authid(pid, 0x4800000000010003l);
  const char *why = detour(at, to, original);
  if(own) kernel_set_ucred_authid(pid, own);
  say('L', "gancho %s.%s: %s", klass, name, why ? why : "ok");
  return why ? -1 : 0;
}

/* An image box nobody sees decodes the picture first, and says how many frames the console found in it.
   ponytail: each one stays in memory until the home screen restarts; let go of them if people change pictures all day. */
static Obj
start_decoding(const char *path) {
  int fd = open(path, O_RDONLY);
  char c;
  int readable = fd >= 0 && read(fd, &c, 1) == 1;
  if(fd >= 0) close(fd);
  if(!readable) {
    say('L', "a tela inicial nao consegue ler %s", path);
    return NULL;
  }
  Obj klass = find_class("Sce.PlayStation.PUI", "ImageBox"), o, box;
  if(!klass || !(box = mono_object_new(domain, klass))) return NULL;
  mono_gchandle_new(box, 1);
  if(!run("ImageBox()", mono_class_get_method_from_name(klass, ".ctor", 0), box, NULL, NULL) || !(o = animated(NULL))) return NULL;
  keep_playing(box);
  uint8_t yes = 1;
  void *args[4] = {mono_string_new(domain, path), NULL, o, &yes};
  return run("ImageBox.LoadAsync", method_of(klass, "LoadAsync", 4), box, args, NULL) ? box : NULL;
}

static int
frames_found(Obj decoder) {
  Obj p = property_of(mono_object_get_class(decoder), "FrameCount"), r = NULL;
  if(!p || !run("FrameCount", mono_property_get_get_method(p), decoder, NULL, &r) || !r) return -1;
  return *(int *)mono_object_unbox(r);
}

/* What the console does itself when a user's picture changes: those on the screen are loaded again. */
static void
reload_pictures(int user) {
  Obj klass = find_class("Sce.Vsh.ShellUI.ProfileCache", "ProfileCacheManager"), manager = instance_of(klass);
  void *args[1] = {&user};
  int ok = manager && run("NotifyUpdateProfileCacheVersion", method_of(klass, "NotifyUpdateProfileCacheVersion", 1), manager, args, NULL);
  if(!ok) say('L', "aviso de foto nova: falhou");
}

static void
take_choices(void) {
  if(!__atomic_load_n(&inbox_full, __ATOMIC_ACQUIRE)) return;
  for(int i = 0; i < USERS; i++) *slots[i].want = 0;
  for(int n = 0; n < inbox_count; n++) {
    int at = -1;
    for(int i = 0; i < USERS && at < 0; i++) if(slots[i].user == inbox[n].user) at = i;
    for(int i = 0; i < USERS && at < 0; i++) if(!slots[i].user) at = i;
    if(at < 0) continue;
    strcpy(slots[at].want, inbox[n].path);
    slots[at].user = inbox[n].user;
  }
  __atomic_store_n(&inbox_full, 0, __ATOMIC_RELEASE);
}

/* Each user's picture brought to what was asked for: decoded out of sight, then shown everywhere at once. */
static void
follow_choices(unsigned now) {
  for(int i = 0; i < USERS; i++) {
    int user = (int)slots[i].user;
    const char *shown = slots[i].shown;
    if(!user || !strcmp(slots[i].want, shown ? shown : "")) {
      *slots[i].tried = 0;
      slots[i].decoder = NULL;
      continue;
    }
    if(!*slots[i].want) {
      slots[i].shown = NULL;
      reload_pictures(user);
      say('S', "%d", user);
    } else if(strcmp(slots[i].want, slots[i].tried)) {
      strcpy(slots[i].tried, slots[i].want);
      slots[i].since = now;
      slots[i].decoder = start_decoding(slots[i].want);
      if(!slots[i].decoder) say('F', "%d", user);
    } else if(slots[i].decoder) {
      int n = frames_found(slots[i].decoder);
      if(n <= 1 && now - slots[i].since < 300) continue;
      char *path = n > 1 ? strdup(slots[i].want) : NULL;
      slots[i].decoder = NULL;
      if(!path) {
        say('F', "%d", user);
        continue;
      }
      slots[i].shown = path;
      reload_pictures(user);
      say('A', "%d %d", user, n);
    }
  }
}

/* Application.Update(), once per frame, on the thread that owns the screen: everything above runs from here. */
static void (*update_original)(Obj);

static void
update_hook(Obj self) {
  static int on;
  update_original(self);
  unsigned now = ++ticks;
  if(now == 120) {
    Obj json;
    options_class = find_class("Sce.PlayStation.PUI", "ImageOptions");
    json = find_class("Newtonsoft.Json.PlayStation", "JObject");
    json_parse = json ? mono_class_get_method_from_name(json, "Parse", 1) : NULL;
    on = options_class && !hook("Sce.PlayStation.PUI", "ImageAsset", "LoadAsync", 3, (void *)load_hook, (void **)&load_original);
    if(on) hook("ReactNative.PUI", "ReactImageBox", "set_Source", 1, (void *)source_hook, (void **)&source_original);
    say(on ? 'P' : 'E', on ? "pronto" : "ImageAsset.LoadAsync");
  } else if(on && now % 15 == 0) {
    take_choices();
    follow_choices(now);
  }
}

static const char *
start(void) {
  pid_t pid = getpid();
  uint32_t kernel = 0, mono = 0;
  if(kernel_dynlib_handle(pid, "libkernel_sys.sprx", &kernel) || kernel_dynlib_handle(pid, "libmonosgen-2.0.sprx", &mono)) return "bibliotecas";
  p_mprotect = (int (*)(void *, size_t, int))kernel_dynlib_dlsym(-1, kernel, "sceKernelMprotect");
  int missing = 0;
#define X(type, name, args) \
  if(!(name = (type (*) args)kernel_dynlib_dlsym(-1, mono, #name))) { \
    say('L', "falta %s", #name); \
    missing = 1; \
  }
  MONO(X)
#undef X
  if(missing) return "funcoes do Mono";
  if(!(domain = mono_get_root_domain())) return "dominio do Mono";
  mono_thread_attach(domain);
  return hook("Sce.PlayStation.PUI", "Application", "Update", 0, (void *)update_hook, (void **)&update_original) ? "Application.Update" : NULL;
}

/* ---- trophies ---- */

/* Each system's functions; one that lacks any stays without `open`, and unused. */
static void
find_trophy_calls(void) {
  static const char *const names[2][10] = {
    {"sceNpTrophySystemCreateHandle", "sceNpTrophySystemDestroyHandle", "sceNpTrophySystemCreateContext", "sceNpTrophySystemDestroyContext",
     "sceNpTrophySystemWrapGetTitleDetails", "sceNpTrophySystemWrapGetTrophyDetails", "sceNpTrophySystemWrapGetTrophyData",
     "sceNpTrophySystemWrapDebugUnlockTrophy", NULL, "sceNpTrophySystemWrapGetPlayedTrophyTitles"},
    {"sceNpTrophy2SystemCreateHandle", "sceNpTrophy2SystemDestroyHandle", "sceNpTrophy2SystemCreateContext", "sceNpTrophy2SystemDestroyContext",
     "sceNpTrophy2SystemGetTrophyTitleDetails", "sceNpTrophy2SystemGetTrophyDetails", "sceNpTrophy2SystemGetTrophyData",
     "sceNpTrophy2SystemDebugUnlockTrophy", "sceNpTrophy2SystemListPlayedTitles", NULL}};
  static int done;
  if(done++) return;
  pid_t pid = getpid();
  uint64_t own = kernel_get_ucred_authid(pid);
  kernel_set_ucred_authid(pid, 0x4800000000010003l);
  for(int ps5 = 0; ps5 < 2; ps5++) {
    struct trophy_calls *c = &trophy_calls[ps5];
    void **const to[10] = {(void **)&c->open, (void **)&c->close, (void **)&c->begin, (void **)&c->end, (void **)&c->set_details, (void **)&c->trophy_details,
                           (void **)&c->trophy_data, (void **)&c->unlock, (void **)&c->played5, (void **)&c->played4};
    uint32_t library = 0;
    int missing = kernel_dynlib_handle(pid, ps5 ? "libSceNpTrophy2.sprx" : "libSceNpTrophy.sprx", &library) != 0;
    if(missing) say('L', "trofeus de PS%d: sem a biblioteca", ps5 ? 5 : 4);
    for(int i = 0; i < 10 && !missing; i++) {
      if(!names[ps5][i]) continue;
      intptr_t at = kernel_dynlib_dlsym(-1, library, names[ps5][i]);
      if(at > 0) *to[i] = (void *)at;
      else {
        say('L', "falta %s", names[ps5][i]);
        missing = 1;
      }
    }
    if(missing) memset(c, 0, sizeof(*c));
    const struct { const char *name; void **to; } pictures[] = {
      {ps5 ? "sceNpTrophy2SystemGetTrpIconByUri" : "sceNpTrophyIntGetTrpIconByUri", (void **)&c->icon},
      {ps5 ? "sceNpTrophy2SystemBuildTitleIconUri" : "sceNpTrophyIntCreateHandle", ps5 ? (void **)&c->set_address : (void **)&c->icon_open},
      {ps5 ? "sceNpTrophy2SystemBuildTrophyIconUri" : "sceNpTrophyIntDestroyHandle", ps5 ? (void **)&c->trophy_address : (void **)&c->icon_close}};
    for(int i = 0; i < 3 && !missing; i++) {
      intptr_t at = kernel_dynlib_dlsym(-1, library, pictures[i].name);
      if(at > 0) *pictures[i].to = (void *)at;
      else say('L', "falta %s", pictures[i].name);
    }
  }
  if(own) kernel_set_ucred_authid(pid, own);
}

static int
send_all(int s, const char *data, size_t size) {
  while(size) {
    ssize_t n = send(s, data, size, 0);
    if(n <= 0) return -1;
    data += n;
    size -= (size_t)n;
  }
  return 0;
}

static int hurry;   /* beats that come sooner: after a job there are often more, such as a picture for each trophy */

/* "<number> <what trophy_job takes>". The answer is too long for a datagram: by HTTP, as the app and the phone do. */
static void
do_job(const char *text) {
  static page_t page;
  static int refused;
  char *what, head[200], done[64];
  unsigned long id = strtoul(text, &what, 10);
  if(!page.text) {
    void *room = mmap(NULL, 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if(room == MAP_FAILED) return;
    page.text = room;
    page.cap = 1 << 20;
  }
  find_trophy_calls();
  int picture = !strncmp(what, " I", 2);
  if(!picture) say('L', "trofeus, pedido %s", text);
  trophy_job(what, &page);
  if(!picture || (*page.text == '{' && refused++ < 10)) say('L', "trofeus, resposta de %zu bytes: %.120s%s%s", page.n, page.text, picture ? " a" : "", picture ? what : "");
  hurry = 100;
  struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons((uint16_t)config.web), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  struct timeval wait = {10, 0};
  int s = socket(AF_INET, SOCK_STREAM, 0), n = snprintf(head, sizeof(head), "POST /api/modulo?pedido=%lu HTTP/1.1\r\nHost: ps5\r\nX-Veyra: 1\r\nContent-Length: %zu\r\n\r\n", id, page.n);
  if(s < 0) return;
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof(wait));
  setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &wait, sizeof(wait));
  setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &(int){1}, sizeof(int));   /* (it would end the home screen) */
  if(connect(s, (struct sockaddr *)&to, sizeof(to)) || send_all(s, head, (size_t)n) || send_all(s, page.text, page.n)) say('L', "trofeus: resposta nao enviada");
  else while(recv(s, done, sizeof(done), 0) > 0);
  close(s);
}

static void
listen_for_choices(void) {
  char text[2048];
  ssize_t n = recv(line, text, sizeof(text) - 1, 0);   /* waits half a second at most */
  if(n <= 0) {
    usleep(500 * 1000);   /* (at once when no service runs) */
    return;
  }
  text[n] = 0;
  if(*text == 'J') do_job(text + 1);
  if(*text != 'U' || __atomic_load_n(&inbox_full, __ATOMIC_ACQUIRE)) return;
  inbox_count = read_choices(text + 1, inbox);
  __atomic_store_n(&inbox_full, 1, __ATOMIC_RELEASE);
}

int
main(void) {
  struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons((uint16_t)config.port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  struct timeval half = {0, 500000};
  line = socket(AF_INET, SOCK_DGRAM, 0);
  setsockopt(line, SOL_SOCKET, SO_RCVTIMEO, &half, sizeof(half));
  connect(line, (struct sockaddr *)&to, sizeof(to));
  say('L', "modulo na tela inicial, processo %d", getpid());
  pid_t pid = getpid();
  uint64_t own = kernel_get_ucred_authid(pid);
  kernel_set_ucred_authid(pid, 0x4800000000010003l);   /* looking up other libraries' functions needs it */
  const char *why = start();
  if(own) kernel_set_ucred_authid(pid, own);
  if(why) say('E', "%s", why);
  /* Never returns: the home screen now runs code of this program. The service answers each of these with an "U". */
  for(;;) {
    say('T', VERSION " %u", ticks);
    listen_for_choices();
    usleep(hurry ? 20 * 1000 : 300 * 1000);
    if(hurry) hurry--;
  }
}
#endif
