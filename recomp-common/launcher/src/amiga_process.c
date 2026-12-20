// SPDX-License-Identifier: GPL-3.0-only
// AmigaOS 4: running a program and waiting for it, for game_process.cpp. In C and a file of its own: AmigaOS's system
// headers beside that much C++ in one file make gcc 15 (adtools) crash.
//
// Each program runs through a shell started with dos.library's SystemTags, as dos.doc describes (and UltraCombo does
// for its compiler): a handle of its own for each stream (they must never share one), a big stack, no DOS requesters
// (problems go to the log) and the folder given as its current directory.
#include "amiga_process.h"

#include <dos/dostags.h>
#include <proto/dos.h>
#include <proto/exec.h>
#define __NOLIBBASE__
#define __NOGLOBALIFACE__
#include <proto/wb.h>
#undef __NOGLOBALIFACE__
#undef __NOLIBBASE__

int amiga_exists(const char *path) {
    BPTR lock = IDOS->Lock(path, SHARED_LOCK);
    if (!lock) {
        return 0;
    }
    IDOS->UnLock(lock);
    return 1;
}

int amiga_run(const char *command, const char *folder, const char *output, const char *errors, long *dos_error) {
    BPTR dir = folder && *folder ? IDOS->Lock(folder, SHARED_LOCK) : ZERO;
    BPTR in = IDOS->Open("NIL:", MODE_OLDFILE);
    BPTR out = IDOS->Open(output && *output ? output : "NIL:", MODE_NEWFILE);
    BPTR err = IDOS->Open(errors && *errors ? errors : "NIL:", MODE_NEWFILE);
    int32 code = -1;
    if (in && out && err) {
        // (NP_ConsolePort NULL: the new process has no console of its own, rather than the launcher's, which clib4
        // makes an output window for a program started from Workbench: anything that opened "*" or CONSOLE: there,
        // the shell or the game, opened that window)
        // (NP_OwnerUID 0: a new process takes its parent's pr_UID, and clib4.library keeps each program's context
        // there, so the game's clib4 sees the launcher's until its own is made. Without this, four games asked for
        // --list-features at once filled the launcher's output window with their lists, and the launcher crashed)
        code = IDOS->SystemTags(command, SYS_Input, in, SYS_Output, out, SYS_Error, err,
                                SYS_StackSize, 4 * 1024 * 1024, SYS_WindowPtr, (APTR)-1, NP_OwnerUID, 0,
                                NP_ConsolePort, NULL,
                                dir ? SYS_CurrentDir : TAG_IGNORE, dir, TAG_DONE);
        if (code == -1 && dos_error) {
            *dos_error = IDOS->IoErr();
        }
    } else if (dos_error) {
        *dos_error = IDOS->IoErr();
    }
    if (code == -1 && dir) {
        IDOS->UnLock(dir); // (the shell did not start: the lock is still ours)
    }
    if (in) {
        IDOS->Close(in);
    }
    if (out) {
        IDOS->Close(out);
    }
    if (err) {
        IDOS->Close(err);
    }
    return (int)code;
}

int amiga_program_folder(char *buffer, long size) {
    BPTR dir = IDOS->GetProgramDir();
    return dir && IDOS->NameFromLock(dir, buffer, size) ? 1 : 0;
}

int amiga_show(const char *path) {
    // (workbench.library opened here, for the moment it is needed: a drawer's window, or a file with its default tool)
    struct Library *base = IExec->OpenLibrary("workbench.library", 44);
    if (!base) {
        return 0;
    }
    struct WorkbenchIFace *wb = (struct WorkbenchIFace *)IExec->GetInterface(base, "main", 1, NULL);
    int shown = 0;
    if (wb) {
        shown = wb->OpenWorkbenchObject(path, TAG_DONE) ? 1 : 0;
        IExec->DropInterface((struct Interface *)wb);
    }
    IExec->CloseLibrary(base);
    return shown;
}
