// SPDX-License-Identifier: GPL-3.0-only
// AmigaOS 4: running a program and waiting for it (amiga_process.c), for game_process.cpp
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// Whether a file or folder is there
int amiga_exists(const char *path);
// Runs `command` (a shell command line) in `folder` (NULL: the current one), its output to the file `output` and its
// errors to `errors` (NULL: nowhere), and waits for it: its return code, or -1 if it did not start (then *dos_error)
int amiga_run(const char *command, const char *folder, const char *output, const char *errors, long *dos_error);
// The full name of the folder the program was started from ("RAM:CPS2Recomp"), not PROGDIR:, which is each
// program's own: 0 if it could not be had
int amiga_program_folder(char *buffer, long size);
// Shows a folder in a Workbench drawer window, or opens a file with its default tool: 0 if it could not
int amiga_show(const char *path);

#ifdef __cplusplus
}
#endif
