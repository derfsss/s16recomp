// SPDX-License-Identifier: GPL-3.0-only
// AmigaOS 4: an ARexx port for the game and the launcher (amiga_rexx.c). Elsewhere these do nothing. The commands are
// each program's own: the game's in port/frontend_sdl.cpp, the launcher's in launcher/src/main.cpp.
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// Runs one command: its first word, in capitals, and the rest ("" when none). Sets *rc (0 done, 5 not now, 10 an
// error or not known) and gives the result for scripts that ask (OPTIONS RESULTS), or NULL.
typedef const char *(*amiga_rexx_fn)(void *user, const char *command, const char *argument, int *rc);

#ifdef __amigaos4__
// Opens a public port named `name` in capitals without spaces ("ffight" -> FFIGHT; FFIGHT.1 ... when that is taken)
void amiga_rexx_open(const char *name);
// The port's name, "" when there is none
const char *amiga_rexx_name(void);
// Answers the ARexx messages waiting, each with `fn`
void amiga_rexx_poll(amiga_rexx_fn fn, void *user);
// Closes the port before the program ends (which closes it too)
void amiga_rexx_close(void);
#else
static inline void amiga_rexx_open(const char *name) { (void)name; }
static inline const char *amiga_rexx_name(void) { return ""; }
static inline void amiga_rexx_poll(amiga_rexx_fn fn, void *user) { (void)fn; (void)user; }
static inline void amiga_rexx_close(void) {}
#endif

#ifdef __cplusplus
}
#endif
