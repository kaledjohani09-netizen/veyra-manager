/* The users' saves: listed, copied from one user to another, and put back. See saves.c. SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stddef.h>
#include <stdint.h>

enum { SAVES_MOST = 512 << 10 };
/* The games `user` has saves of, as JSON; `ids`: every user, for who else has them. Returns the length. */
size_t saves_list(int user, const int *ids, int count, char *out, size_t cap);
/* The account that the user's own saves are of, for when the registry doesn't tell: 0 when there is one. */
int saves_account(int user, uint64_t *account);
/* All of `from`'s saves of a game, over those of `to`, whose own are kept first and put back when anything fails.
   `account`: that of `to`. 0, or -1 with the reason in `why`. */
int saves_copy(int from, int to, const char *title, int ps4, uint64_t account, const char **why);
/* The saves `user` had before the last copy to them. */
int saves_undo(int user, const char *title, int ps4, const char **why);
/* The picture of a game, else (`user`: 0 for nobody) the newest of those that their saves of it have: 0 when there is one. */
int saves_picture(int user, const char *title, int ps4, char *out, size_t cap);

/* Backups on a USB drive: <usb>/VeyraManager/<id>/, the id being when it was made (UTC). */
enum { BACKUP_ID = 24, BACKUP_PATH = 128 };
/* A new one, with nothing in it yet but whose it is. `folder`: where it is. */
int backup_new(int user, uint64_t account, const char *name, char id[BACKUP_ID], char folder[BACKUP_PATH], const char **why);
/* The folder of one, and the name its user had: 0 when it is there. */
int backup_find(const char *id, char folder[BACKUP_PATH], char name[64]);
/* A game's saves of `user` into it; and out of it to `user`, as saves_copy does it. */
int backup_put(int user, const char *title, int ps4, const char *id, const char **why);
int backup_get(int user, const char *title, int ps4, uint64_t account, const char *id, const char **why);
/* Those on the drive, newest first, as JSON. */
size_t backup_list(char *out, size_t cap);

/* servico.c's */
int flushed(int fd);
int readable(const char *name);
void note(const char *format, ...) __attribute__((format(printf, 1, 2)));
void quoted(char *out, size_t cap, const char *text);
uint8_t *load(const char *path, size_t most, size_t *size);
int exists(const char *path);
int write_over(const char *path, const char *data, size_t size);
