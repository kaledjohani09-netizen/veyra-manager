/* Trophies: listed and unlocked by the console's own functions, which only a program like the home screen may call. So
   this runs in modulo.c, asked by servico.c. The functions, their names and what they fill in were found by AniketosHEN 2.0
   (source/shellui/.../trophy_tools.cpp, GPL-3.0). PS5 games' trophies are libSceNpTrophy2's, PS4 games' libSceNpTrophy's.
   SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { SETS_MOST = 600, TROPHIES_MOST = 512, PLAYED_PAGE = 32 };

/* Of a set, "NPWR12345_00": as the PS5 functions take it. */
typedef struct { char data[9], end; uint8_t number; char unused; } comm_t;
typedef struct { int32_t op, id; } unlock_t;   /* op 1: the whole set; 3: one */
typedef struct { uint32_t groups, trophies, platinum, gold, silver, bronze, platforms; char name[128]; } set5_t;
typedef struct { char id[33], name[128], about[1024], icon[128]; uint32_t platforms, groups; int32_t trophies; } set4_t;
typedef struct { int32_t id, grade, group; uint8_t hidden, reward, background, unused; int32_t kind; uint64_t target; char name[128], about[1024]; } trophy5_t;
typedef struct { int32_t id, group; char name[128], about[1024], icon[128]; int32_t grade; uint8_t hidden; } trophy4_t;
typedef struct { comm_t comm; uint32_t earned[4]; uint64_t updated, updated_uc; } played5_t;
typedef struct { char id[33]; int32_t earned[4]; uint64_t updated, updated_uc; } played4_t;
_Static_assert(sizeof(comm_t) == 12 && offsetof(trophy5_t, name) == 32 && sizeof(played5_t) == 48 && sizeof(played4_t) == 72, "layouts");
enum { EARNED5 = 48, EARNED4 = 4 };   /* where a trophy's data says that the user has it */

/* [1]: PS5 games', [0]: PS4 games'. */
static struct trophy_calls {
  int (*open)(int *handle), (*close)(int handle);
  int (*begin)(int *context, int user, const void *set, uint64_t zero), (*end)(int context);
  int (*set_details)(int handle, int context, void *out), (*trophy_details)(int handle, int context, int trophy, void *out);
  int (*trophy_data)(int handle, int context, int trophy, void *out);
  int (*unlock)(int handle, int context, const unlock_t *what, int32_t *platinum);   /* (the PS5 one takes three: the fourth is passed over) */
  int (*played5)(int handle, int user, uint64_t from, void *out, uint64_t *count);
  int (*played4)(int handle, int user, uint64_t from, void *out, uint64_t room, uint64_t *count);
  /* Pictures. Not every system version may have these: the rest works without them. A PS4 set's `icon` has a handle of its own. */
  int (*icon)(int handle, const char *address, void *out, uint64_t room, size_t *size);
  int (*set_address)(const comm_t *set, char *out, size_t room), (*trophy_address)(const comm_t *set, int trophy, char *out, size_t room);
  int (*icon_open)(int *handle), (*icon_close)(int handle);
} trophy_calls[2];

typedef struct { char *text; size_t n, cap; } page_t;
typedef struct { int ps5, handle, context, error; comm_t comm; } session_t;

static void put(page_t *p, const char *format, ...) __attribute__((format(printf, 2, 3)));
static void
put(page_t *p, const char *format, ...) {
  va_list ap;
  va_start(ap, format);
  int n = vsnprintf(p->text + p->n, p->cap - p->n, format, ap);
  va_end(ap);
  if(n > 0) p->n = p->n + (size_t)n < p->cap ? p->n + (size_t)n : p->cap - 1;
}

/* A text of at most `most` bytes, as JSON: what isn't whole UTF-8 becomes "?". */
static void
put_text(page_t *p, const char *text, size_t most) {
  size_t len = strnlen(text, most);
  put(p, "\"");
  for(size_t i = 0; i < len;) {
    unsigned char c = (unsigned char)text[i];
    size_t size = c < 0x80 ? 1 : c >= 0xc2 && c < 0xe0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : c >= 0xf0 && c < 0xf5 ? 4 : 0;
    int whole = size && i + size <= len;
    for(size_t k = 1; whole && k < size; k++) whole = ((unsigned char)text[i + k] & 0xc0) == 0x80;
    if(!whole) put(p, "?");
    else if(c < 0x20) put(p, " ");
    else put(p, "%s%.*s", c == '"' || c == '\\' ? "\\" : "", (int)size, text + i);
    i += whole ? size : 1;
  }
  put(p, "\"");
}

static void
put_error(page_t *p, const char *why, int code) {
  p->n = 0;
  put(p, "{\"erro\":\"%s (0x%08x)\"}", why, (unsigned)code);
}

static int
session_open(session_t *s, int ps5, const char *set, int user) {
  const struct trophy_calls *c = &trophy_calls[ps5];
  char title[40] = "";
  comm_t comm = {0};
  *s = (session_t){.ps5 = ps5, .handle = -1, .context = -1, .error = -1};
  if(!c->open || strlen(set) != 12) return -1;
  if((s->error = c->open(&s->handle))) return -1;
  memcpy(comm.data, set, 9);
  comm.number = (uint8_t)((set[10] - '0') * 10 + set[11] - '0');
  s->comm = comm;
  snprintf(title, sizeof(title), "%s", set);
  if(!(s->error = c->begin(&s->context, user, ps5 ? (const void *)&comm : title, 0))) return 0;
  c->close(s->handle);
  return -1;
}

static void
session_close(const session_t *s) {
  trophy_calls[s->ps5].end(s->context);
  trophy_calls[s->ps5].close(s->handle);
}

/* More room than any of them needs, should a system version's be larger. */
static union { set5_t set5; set4_t set4; trophy5_t trophy5; trophy4_t trophy4; uint8_t room[8192]; } details;

/* How many trophies a set has, or -1; its name stays in `details`. */
static int
set_size(session_t *s, const char **name) {
  memset(&details, 0, sizeof(details));
  if((s->error = trophy_calls[s->ps5].set_details(s->handle, s->context, &details))) return -1;
  *name = s->ps5 ? details.set5.name : details.set4.name;
  int n = s->ps5 ? (int)details.set5.trophies : details.set4.trophies;
  return n < 0 ? 0 : n < TROPHIES_MOST ? n : TROPHIES_MOST;
}

/* 1: the user has it, 0: not yet, -1: not known. */
static int
has_trophy(const session_t *s, int id) {
  uint8_t data[256] = {0};
  if(trophy_calls[s->ps5].trophy_data(s->handle, s->context, id, data)) return -1;
  return data[s->ps5 ? EARNED5 : EARNED4] != 0;
}

/* Its grade: 1 platinum, 2 gold, 3 silver, 4 bronze; 0 when there is no such trophy. The rest stays in `details`. */
static int
trophy_grade(const session_t *s, int id) {
  memset(&details, 0, sizeof(details));
  if(trophy_calls[s->ps5].trophy_details(s->handle, s->context, id, &details)) return 0;
  return s->ps5 ? details.trophy5.grade : details.trophy4.grade;
}

typedef struct { char id[13]; uint8_t ps5; int earned; uint64_t updated; } played_t;

static void
list_sets(int user, page_t *p) {
  static played_t all[SETS_MOST];
  static union { played5_t p5[PLAYED_PAGE * 2]; played4_t p4[PLAYED_PAGE * 2]; } page;
  int n = 0, any = 0, error = -1;
  for(int ps5 = 1; ps5 >= 0; ps5--) {
    const struct trophy_calls *c = &trophy_calls[ps5];
    int handle;
    if(!c->open || c->open(&handle)) continue;
    for(uint64_t from = 0, count; n < SETS_MOST; from += count) {
      memset(&page, 0, sizeof(page));
      count = ps5 ? PLAYED_PAGE : 0;
      int rc = ps5 ? c->played5(handle, user, from, page.p5, &count) : c->played4(handle, user, from, page.p4, PLAYED_PAGE, &count);
      if(rc) {
        if(!from) error = rc;
        break;
      }
      any = 1;
      if(count > PLAYED_PAGE) count = PLAYED_PAGE;
      for(uint64_t i = 0; i < count && n < SETS_MOST; i++) {
        played_t one = {.ps5 = (uint8_t)ps5};
        if(ps5) snprintf(one.id, sizeof(one.id), "%.9s_%02u", page.p5[i].comm.data, page.p5[i].comm.number % 100u);
        else snprintf(one.id, sizeof(one.id), "%.12s", page.p4[i].id);
        for(int k = 0; k < 4; k++) one.earned += ps5 ? (int)page.p5[i].earned[k] : page.p4[i].earned[k];
        one.updated = ps5 ? page.p5[i].updated : page.p4[i].updated;
        int at = n++;   /* the last played first */
        for(; at && all[at - 1].updated < one.updated; at--) all[at] = all[at - 1];
        all[at] = one;
      }
      if(count < PLAYED_PAGE) break;
    }
    c->close(handle);
  }
  if(!any) {
    put_error(p, "The PS5 didn't show this profile's trophies. Switch to it on the user switching screen and try again.", error);
    return;
  }
  put(p, "{\"conjuntos\":[");
  for(int i = 0; i < n && p->n + 1024 < p->cap; i++) {
    session_t s;
    const char *name = "";
    int total = 0;
    put(p, "%s{\"id\":", i ? "," : "");
    put_text(p, all[i].id, sizeof(all[i].id));
    put(p, ",\"ps5\":%s,\"tem\":%d,\"nome\":", all[i].ps5 ? "true" : "false", all[i].earned);
    int open = !session_open(&s, all[i].ps5, all[i].id, user);
    if(open && (total = set_size(&s, &name)) < 0) total = 0;
    put_text(p, name, 128);
    put(p, ",\"total\":%d}", total);
    if(open) session_close(&s);
  }
  put(p, "]}");
}

static void
list_trophies(session_t *s, page_t *p) {
  const char *name;
  int count = set_size(s, &name), n = 0;
  if(count < 0) {
    put_error(p, "The PS5 didn't show this game's trophies.", s->error);
    return;
  }
  put(p, "{\"trofeus\":[");
  for(int id = 0; id < count && p->n + 4096 < p->cap; id++) {
    int grade = trophy_grade(s, id);
    if(!grade) continue;
    put(p, "%s{\"id\":%d,\"grau\":%d,\"nome\":", n++ ? "," : "", id, grade);
    put_text(p, s->ps5 ? details.trophy5.name : details.trophy4.name, 128);
    put(p, ",\"texto\":");
    put_text(p, s->ps5 ? details.trophy5.about : details.trophy4.about, 1024);
    int hidden = s->ps5 ? details.trophy5.hidden : details.trophy4.hidden;   /* (its name and text are shown all the same) */
    put(p, ",\"oculto\":%s,\"tem\":%s}", hidden ? "true" : "false", has_trophy(s, id) == 1 ? "true" : "false");
  }
  put(p, "]}");
}

/* The picture of a trophy, or of the set (-1): the answer is the PNG itself. */
static void
read_icon(const session_t *s, int trophy, page_t *p) {
  const struct trophy_calls *c = &trophy_calls[s->ps5];
  char address[512] = "";
  int handle = s->handle, rc = -1;
  size_t size = 0;
  if(s->ps5) {
    if(trophy < 0 && c->set_address) rc = c->set_address(&s->comm, address, sizeof(address));
    if(trophy >= 0 && c->trophy_address) rc = c->trophy_address(&s->comm, trophy, address, sizeof(address));
  } else {
    memset(&details, 0, sizeof(details));
    rc = trophy < 0 ? c->set_details(s->handle, s->context, &details) : c->trophy_details(s->handle, s->context, trophy, &details);
    snprintf(address, sizeof(address), "%.128s", trophy < 0 ? details.set4.icon : details.trophy4.icon);
    if(!rc && (!c->icon_open || !c->icon_close)) rc = -1;
    if(!rc) rc = c->icon_open(&handle);
  }
  if(!rc) {
    rc = c->icon && *address ? c->icon(handle, address, p->text, p->cap - 1, &size) : -1;
    if(!s->ps5) c->icon_close(handle);
  }
  if(rc || size < 8 || size >= p->cap || memcmp(p->text, "\x89PNG", 4)) put_error(p, "No icon.", rc);
  else p->n = size;
}

static int
unlock(const session_t *s, int op, int id) {
  int32_t platinum = -1;
  return trophy_calls[s->ps5].unlock(s->handle, s->context, &(unlock_t){op, id}, &platinum);
}

/* `trophy` -1: all of them, at once, and then one by one those still missing: the platinum last. */
static void
unlock_trophies(session_t *s, int trophy, page_t *p) {
  const char *name;
  int count = set_size(s, &name), left = 0, error = count < 0 ? s->error : 0;
  if(count >= 0 && trophy >= 0) {
    if(trophy >= count || !trophy_grade(s, trophy)) error = -1;
    else if(has_trophy(s, trophy) != 1) {
      error = unlock(s, 3, trophy);
      left = has_trophy(s, trophy) == 0;
    }
  } else if(count >= 0) {
    unlock(s, 1, 0);
    for(int platinum = 0; platinum < 2; platinum++)
      for(int id = 0; id < count; id++) {
        int grade = trophy_grade(s, id);
        if(!grade || (grade == 1) != platinum || has_trophy(s, id)) continue;
        int rc = unlock(s, 3, id);
        if(rc && !error) error = rc;
      }
    for(int id = 0; id < count; id++) left += trophy_grade(s, id) && !has_trophy(s, id);
    if(!left) error = 0;
  }
  if(error || left) put_error(p, trophy < 0 ? "The PS5 didn't unlock all the trophies." : "The PS5 refused to unlock this trophy.", error);
  else put(p, "{}");
}

/* "<op> <user> <ps5> <set> <trophy>": L lists the user's sets, R reads one, D unlocks, I is a picture. The answer goes into `p`: JSON, or a
   PNG for I. */
static void
trophy_job(const char *text, page_t *p) {
  char op, set[16];
  int user, ps5, trophy;
  session_t s;
  p->n = 0;
  if(sscanf(text, " %c %d %d %15s %d", &op, &user, &ps5, set, &trophy) != 5 || (ps5 != 0 && ps5 != 1)) put_error(p, "Invalid request.", 0);
  else if(!trophy_calls[0].open && !trophy_calls[1].open) put_error(p, "This version of the PS5's system doesn't have the trophy functions the app uses.", 0);
  else if(op == 'L') list_sets(user, p);
  else if(session_open(&s, ps5, set, user)) put_error(p, "The PS5 didn't open this game's trophies.", s.error);
  else {
    if(op == 'D') unlock_trophies(&s, trophy, p);
    else if(op == 'I') read_icon(&s, trophy, p);
    else list_trophies(&s, p);
    session_close(&s);
  }
}
