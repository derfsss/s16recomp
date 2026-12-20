// SPDX-License-Identifier: GPL-3.0-only
// AmigaOS 4: what the game and the launcher need of the system, checked first thing in main (amiga_system.c).
// Elsewhere it does nothing.
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#ifdef __amigaos4__
// 1: the system has what `program` needs (and, started from Workbench, its standard streams are now NIL:, so no
// output window opens). 0: a requester has said what is missing, and the program should end
int amiga_system_ok(const char *program);
#else
static inline int amiga_system_ok(const char *program) { (void)program; return 1; }
#endif

#ifdef __cplusplus
}
#endif
