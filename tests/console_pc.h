/* The console's side of servico.c on the PC, for test.py: files say what the home screen does.
   SPDX-License-Identifier: GPL-3.0-or-later */
static void show(const char *text) { note("notice: %s", text); }
static int enter(void) { return 0; }
static void leave(void) {}
static unsigned firmware(void) { return 0x1423; }
static int game_open(void) { return !access(FAKE "/app", F_OK); }
static int own_app_open(void) { return !access(FAKE "/app-nosso", F_OK); }
static int themed(void) { return !access(FAKE "/tema", F_OK); }
static int home_ready(int pid) { return pid > 0; }
/* The registry tells who `become` says, or only those in "registro-so" ("9": nobody). */
static int who_asks;
static void become(int who) { who_asks = who; }
/* Names: "nome-<id>" is what the service of the signed-in user (one of them) says, "registro-<place>" is "<id> <name>". */
static int
line_of(const char *file, char *out, size_t cap) {
  char path[128];
  snprintf(path, sizeof(path), FAKE "/%s", file);
  FILE *f = fopen(path, "r");
  if(!f) return -1;
  size_t n = fread(out, 1, cap - 1, f);
  out[n] = 0;
  fclose(f);
  return 0;
}
static int
signed_in_name(int user, char *out, size_t cap) {
  char file[32];
  snprintf(file, sizeof(file), "nome-%d", user);
  return line_of(file, out, cap);
}
static int
set_signed_in_name(int user, const char *name) {
  char path[128], was[64];
  if(signed_in_name(user, was, sizeof(was))) return -2;
  if(!access(FAKE "/recusa", F_OK)) return -3;
  snprintf(path, sizeof(path), FAKE "/nome-%d", user);
  FILE *f = fopen(path, "w");
  fputs(name, f);
  return fclose(f);
}
static int
refused(void) {
  char only[8];
  return !line_of("registro-so", only, sizeof(only)) && atoi(only) != who_asks;
}
static int
place_name(int at, char *out, size_t cap) {
  char file[32], text[128];
  if(refused()) return -5;
  snprintf(file, sizeof(file), "registro-%d", at);
  if(line_of(file, text, sizeof(text))) return -1;
  snprintf(out, cap, "%s", strchr(text, ' ') + 1);
  return 0;
}
static int
place_user(int at, int *user) {
  char file[32], text[128];
  if(refused()) return -5;
  snprintf(file, sizeof(file), "registro-%d", at);
  if(line_of(file, text, sizeof(text))) return -1;
  *user = atoi(text);
  return 0;
}
static int place_account(int at, uint64_t *account) { if(refused()) return -5; *account = 0x1122334455667700ull + (unsigned)at; return 0; }
static int
set_place_name(int at, const char field[17]) {
  char path[128];
  int user;
  if(field[16] || place_user(at, &user) || !access(FAKE "/recusa", F_OK)) return -1;
  snprintf(path, sizeof(path), FAKE "/registro-%d", at);
  FILE *f = fopen(path, "w");
  fprintf(f, "%d %s", user, field);
  return fclose(f);
}
static int
home_pid(void) {
  int pid = 0;
  FILE *f = fopen(FAKE "/tela", "r");
  if(f) {
    if(fscanf(f, "%d", &pid) != 1) pid = 0;
    fclose(f);
  }
  return pid;
}
static void
event(const char *what, int pid) {
  FILE *f = fopen(FAKE "/eventos", "a");
  fprintf(f, "%s %d\n", what, pid);
  fclose(f);
}
static const char *put_in(pid_t pid) { event("entrou", pid); return NULL; }
static void let_go(int pid) { event("soltou", pid); }
static void
end_home(int pid) {
  event("encerrou", pid);
  FILE *f = fopen(FAKE "/tela", "w");
  fprintf(f, "%d", pid + 1);
  fclose(f);
}
#define NOTICE 1
#define PICTURES_AT FAKE "/figuras.rco"
