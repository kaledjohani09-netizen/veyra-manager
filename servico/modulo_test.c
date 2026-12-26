/* On the PC: what of the test doesn't need a console. SPDX-License-Identifier: GPL-3.0-or-later */
#include <assert.h>
#include <pthread.h>
#include <signal.h>
#include <ucontext.h>

#include "modulo.c"
#include "entrada.h"

/* Functions to put a jump on, starting as compiled code does: a frame, a read relative to the code, a branch, a call. */
long counter = 5;
__attribute__((used)) static long twice(long x) { return 2 * x; }
long subject(long x, long y);
__asm__(".text\n.balign 16\nsubject:\n push %rbp\n mov %rsp, %rbp\n mov counter(%rip), %rax\n test %rdi, %rdi\n je 1f\n"
        " add %rsi, %rax\n add %rdi, %rax\n1: pop %rbp\n ret\n.balign 16\n");
long caller(long x);
__asm__(".balign 16\ncaller:\n sub $8, %rsp\n call twice\n add $1, %rax\n add $8, %rsp\n ret\n.balign 16\n");

static long (*subject_was)(long, long), (*caller_was)(long);
static long subject_now(long x, long y) { return 1000 + subject_was(x, y); }
static long caller_now(long x) { return 1000 + caller_was(x); }

static void *(*got_start)(void *);
static void *got_arg;
static int aligned, stopped;
static int
fake_create(pthread_t *t, const pthread_attr_t *a, void *(*start)(void *), void *arg) {
  assert(t && !a);
  aligned = (uintptr_t)__builtin_frame_address(0) % 16 == 0;
  *t = 1;
  got_start = start;
  got_arg = arg;
  return 0;
}
static int waited;
static void fake_wait(unsigned us) { assert(us == 500000 && (uintptr_t)__builtin_frame_address(0) % 16 == 0); waited++; }
static void *fake_module(void *arg) { assert(arg == (void *)0x5678 && waited == 3 && (uintptr_t)__builtin_frame_address(0) % 16 == 0); return (void *)0x99; }
/* servico.c's part at the breakpoint: here, back to the caller. */
static void
at_breakpoint(int s, siginfo_t *i, void *context) {
  (void)s; (void)i;
  greg_t *r = ((ucontext_t *)context)->uc_mcontext.gregs;
  stopped = r[REG_RAX] == 0;
  r[REG_RSP] += 24;
  r[REG_RIP] = *(greg_t *)r[REG_RSP];
  r[REG_RSP] += 8;
}

/* A made-up set of five: 0 is the platinum, 2 doesn't exist, 3 is hidden, 4 is refused while `strict`. */
static int has[5], strict, opened, all_at_once, order[16], orders;
static int f_open(int *h) { opened++; return *h = 7, 0; }
static int f_close(int h) { assert(h == 7); opened--; return 0; }
static int f_end(int c) { assert(c == 9); opened--; return 0; }
static int
f_begin(int *c, int user, const void *set, uint64_t zero) {
  const comm_t *comm = set;
  assert(!zero && !memcmp(comm->data, "NPWR12345", 9) && (comm->end == '_' || (!comm->end && comm->number == 12)));
  if(user != 5) return 0x80551600;
  opened++;
  return *c = 9, 0;
}
static int f_set5(int h, int c, void *out) { assert(h == 7 && c == 9); set5_t *s = out; s->trophies = 5; strcpy(s->name, "Um \"jogo\" \xc3"); return 0; }
static int f_set4(int h, int c, void *out) { assert(h == 7 && c == 9); set4_t *s = out; s->trophies = 5; strcpy(s->name, "Dois"); return 0; }
static int
f_trophy(int h, int c, int id, void *out) {
  assert(h == 7 && c == 9);
  trophy5_t *t = out;
  if(id == 2) return -1;
  t->id = id, t->grade = id ? 4 : 1, t->hidden = id == 3;
  snprintf(t->name, 128, "T%d", id);
  strcpy(t->about, "linha\numa");
  return 0;
}
static int f_data(int h, int c, int id, void *out) { assert(h == 7 && c == 9); if(id == 2) return -1; ((uint8_t *)out)[48] = (uint8_t)has[id]; return 0; }
static int
f_unlock(int h, int c, const unlock_t *what, int32_t *platinum) {
  (void)platinum;
  assert(h == 7 && c == 9);
  if(what->op == 1) {
    all_at_once++;
    return 0x80551601;   /* (it may not work: one by one, then) */
  }
  assert(what->op == 3 && what->id != 2);
  order[orders++] = what->id;
  if(strict && what->id == 4) return 0x80551602;
  has[what->id] = 1;
  return 0;
}
static int
f_played5(int h, int user, uint64_t from, void *out, uint64_t *count) {   /* 40 of them, two pages */
  played5_t *p = out;
  assert(h == 7 && *count == PLAYED_PAGE);
  if(user != 5) return 0x80551603;
  for(*count = 0; from + *count < 40 && *count < PLAYED_PAGE; ++*count, p++) memcpy(p->comm.data, "NPWR12345", 9), p->comm.number = 12, p->earned[3] = 2, p->updated = from + *count;
  return 0;
}
static int
f_played4(int h, int user, uint64_t from, void *out, uint64_t room, uint64_t *count) {
  played4_t *p = out;
  assert(h == 7 && !from && room == PLAYED_PAGE);
  if(user != 5) return 0x80551603;
  strcpy(p->id, "NPWR12345_01"), p->earned[0] = 1, p->updated = 1000;
  return *count = 1, 0;
}
static int f_set_address(const comm_t *set, char *out, size_t room) { assert(set->number == 12); snprintf(out, room, "set"); return 0; }
static int f_address(const comm_t *set, int id, char *out, size_t room) { assert(set->number == 12); if(id == 2) return -1; snprintf(out, room, "t%d", id); return 0; }
static int f_icon(int h, const char *at, void *out, uint64_t room, size_t *size) { assert(h == 7 && room > 100); *size = (size_t)sprintf(out, "%s%s", strcmp(at, "t3") ? "\x89PNG...." : "GIF89a....", at); return 0; }
static const char *
asked(const char *text) {
  static char room[1 << 16];
  page_t p = {room, 0, sizeof(room)};
  trophy_job(text, &p);
  assert(!opened && strlen(room) == p.n);
  return room;
}
static void
test_trophies(void) {
  assert(strstr(asked("L 5 1 - 0"), "erro"));
  trophy_calls[1] = (struct trophy_calls){.open = f_open, .close = f_close, .begin = f_begin, .end = f_end, .set_details = f_set5, .trophy_details = f_trophy, .trophy_data = f_data, .unlock = f_unlock, .played5 = f_played5};
  trophy_calls[0] = (struct trophy_calls){.open = f_open, .close = f_close, .begin = f_begin, .end = f_end, .set_details = f_set4, .trophy_details = f_trophy, .trophy_data = f_data, .unlock = f_unlock, .played4 = f_played4};
  const char *said = asked("L 5 1 - 0"), *at = said;
  int n = 0;
  while((at = strstr(at, "\"id\""))) at++, n++;
  static const char begin[] = "{\"conjuntos\":[{\"id\":\"NPWR12345_01\",\"ps5\":false,\"tem\":1,\"nome\":\"Dois\",\"total\":5},{\"id\":\"NPWR12345_12\",\"ps5\":true,\"tem\":2,"
         "\"nome\":\"Um \\\"jogo\\\" ?\",\"total\":5}";
  assert(n == 41 && !strncmp(said, begin, sizeof(begin) - 1));
  assert(strstr(asked("L 6 1 - 0"), "0x80551603") && strstr(asked("R 6 1 NPWR12345_12 0"), "0x80551600") && strstr(asked("R 5 2 x 0"), "erro") && strstr(asked("R"), "erro"));
  assert(strstr(asked("I 5 1 NPWR12345_12 1"), "erro"));   /* a system without the picture calls */
  trophy_calls[1].icon = f_icon, trophy_calls[1].set_address = f_set_address, trophy_calls[1].trophy_address = f_address;
  assert(!strcmp(asked("I 5 1 NPWR12345_12 1"), "\x89PNG....t1") && !strcmp(asked("I 5 1 NPWR12345_12 -1"), "\x89PNG....set"));
  assert(strstr(asked("I 5 1 NPWR12345_12 2"), "erro") && strstr(asked("I 5 1 NPWR12345_12 3"), "erro") && strstr(asked("I 5 0 NPWR12345_01 1"), "erro"));
  has[1] = 1;
  assert(!strcmp(asked("R 5 1 NPWR12345_12 0"),
                 "{\"trofeus\":[{\"id\":0,\"grau\":1,\"nome\":\"T0\",\"texto\":\"linha uma\",\"oculto\":false,\"tem\":false},"
                 "{\"id\":1,\"grau\":4,\"nome\":\"T1\",\"texto\":\"linha uma\",\"oculto\":false,\"tem\":true},"
                 "{\"id\":3,\"grau\":4,\"nome\":\"T3\",\"texto\":\"linha uma\",\"oculto\":true,\"tem\":false},"
                 "{\"id\":4,\"grau\":4,\"nome\":\"T4\",\"texto\":\"linha uma\",\"oculto\":false,\"tem\":false}]}"));
  assert(!strcmp(asked("D 5 1 NPWR12345_12 3"), "{}") && has[3] && !has[0] && !has[4] && orders == 1 && !all_at_once);   /* only that one */
  assert(!strcmp(asked("D 5 1 NPWR12345_12 3"), "{}") && orders == 1 && strstr(asked("D 5 1 NPWR12345_12 2"), "erro") && strstr(asked("D 5 1 NPWR12345_12 5"), "erro"));
  strict = 1;
  assert(strstr(asked("D 5 1 NPWR12345_12 -1"), "0x80551602") && !has[4]);
  strict = orders = has[0] = 0;
  assert(!strcmp(asked("D 5 1 NPWR12345_12 -1"), "{}") && orders == 2 && order[0] == 4 && order[1] == 0 && all_at_once == 2);   /* the platinum last */
}

int
main(void) {
  char out[200];
  test_trophies();
  assert(face_user("profilecache:image/face/default?userid=439041101&size=m") == 439041101);
  assert(face_user("{\"uri\":\"profilecache:image/face/default?size=ss&userid=7\"}") == 7);
  assert(face_user("profilecache:image/face/default?userid%3D0x1a2b3c4d&size=m") == 0x1a2b3c4d);
  assert(!face_user("profilecache:image/face/default?userids=7") && !face_user("/user/app/PPSA01325/sce_sys/icon0.png?userid=7") && !face_user(""));
  assert(!with_uri("{\n  \"uri\": \"profilecache:x?userid=7\",\n  \"width\": 4\n}", "/a.png", out, sizeof(out)));
  assert(!strcmp(out, "{\n  \"uri\": \"/a.png\",\n  \"width\": 4\n}"));
  assert(with_uri("{\"url\":\"x\"}", "/a.png", out, sizeof(out)) && with_uri("{\"uri\":\"x\"}", "/a.png", out, 8));

  choice_t c[USERS];
  assert(read_choices("7 /a.png\n439041101 /b c.png\n", c) == 2 && c[0].user == 7 && !strcmp(c[1].path, "/b c.png"));
  assert(!read_choices("", c) && !read_choices("7 /cut", c) && !read_choices("x /a\n", c) && !read_choices(" /a\n", c) && !read_choices("0 /p\n", c) && !read_choices("-1 /a\n", c));
  char big[4000];
  int at = sprintf(big, "7 ");
  memset(big + at, 'a', 200), strcpy(big + at + 200, "\n8 /ok\n");
  assert(read_choices(big, c) == 1 && c[0].user == 8);
  for(int i = at = 0; i < 40; i++) at += sprintf(big + at, "%d /a\n", i + 1);
  assert(read_choices(big, c) == USERS);

  assert(subject(1, 2) == 8 && subject(0, 2) == 5 && caller(4) == 9);
  assert(!detour((uintptr_t)subject, (void *)subject_now, (void **)&subject_was));
  assert(!detour((uintptr_t)caller, (void *)caller_now, (void **)&caller_was));
  assert(subject(1, 2) == 1008 && subject(0, 2) == 1005 && caller(4) == 1009);
  assert(detour((uintptr_t)subject, (void *)subject_now, (void **)&caller_was));   /* a second time: refused */
  assert(detour(0, (void *)subject_now, (void **)&caller_was) && caller(4) == 1009);

  struct sigaction act = {.sa_sigaction = at_breakpoint, .sa_flags = SA_SIGINFO};
  sigaction(SIGTRAP, &act, NULL);
  void *page = mmap(NULL, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  memcpy(page, entry_code, (size_t)(entry_end - entry_code));
  void *thread = (char *)page + (entry_thread - entry_code);
  void *call[5] = {(void *)fake_create, thread, (void *)fake_module, (void *)0x5678, (void *)fake_wait};
  ((void (*)(void *))page)(call);
  assert(stopped && aligned && (void *)got_start == thread && got_arg == call);
  pthread_t t;   /* the new thread, for real */
  void *result = NULL;
  assert(!pthread_create(&t, NULL, got_start, got_arg) && !pthread_join(t, &result) && result == (void *)0x99);
  puts("PASS");
}
