/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#define TITLE "PPSA97243"
#ifndef DATA   /* (test.py has its own) */
#define DATA "/data"
#endif
enum { APP_FAILED = -1, APP_SAME, APP_NEW, APP_UPDATED };
/* `known`: a file that says which app was installed last. errno says why it failed. */
int app_install(const char *known);
/* The app among the console's media apps: attached, which lasts until the console restarts, and with an icon, which stays.
   APP_NEW when the icon wasn't there. `known` as above; `code`: what the console said when it failed. */
int app_show(const char *known, int *code);
/* Attached again if something took it off since: 1 when it had, 0 when it was there, -1 when it could not. */
int app_again(void);
