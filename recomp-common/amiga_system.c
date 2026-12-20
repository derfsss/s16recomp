// SPDX-License-Identifier: GPL-3.0-only
// AmigaOS 4: the system checked before anything else starts (amiga_system.h). In C and a file of its own: AmigaOS's
// system headers beside much C++ in one file make gcc 15 (adtools) crash.
//
// - AmigaOS 4.1 Final Edition Update 3 or later, which brings the rest the programs open (AmigaInput, AHI, the TCP/IP
//   stack): version.library's version, which each AmigaOS release updates (version.doc's -Releases- table, which ends
//   at Final Edition Update 2 + HotFix, 53.18; Update 3's is 53.21).
// - mesa.library, for OpenGL, which draws the window: not part of AmigaOS.
// (clib4.library is checked before this, by clib4's own start-up code.)
// Then, for a program started from Workbench, its standard streams are NIL: (below).
#ifdef __amigaos4__
#include "amiga_system.h"

#include <exec/libraries.h>
#include <intuition/intuition.h>
#include <proto/dos.h>
#include <proto/exec.h>
#define __NOLIBBASE__
#define __NOGLOBALIFACE__
#include <proto/intuition.h>
#include <proto/version.h>
#undef __NOGLOBALIFACE__
#undef __NOLIBBASE__

#include <stdio.h>

#define NEEDED_VERSION 53
#define NEEDED_REVISION 21
#define NEEDED_RELEASE "AmigaOS 4.1 Final Edition Update 3"

static void say(const char *program, const char *text) {
    struct Library *base = IExec->OpenLibrary((CONST_STRPTR)"intuition.library", 50);
    struct IntuitionIFace *intuition = base ? (struct IntuitionIFace *)IExec->GetInterface(base, (CONST_STRPTR)"main", 1, NULL) : NULL;
    if (intuition) {
        struct EasyStruct easy = {sizeof(struct EasyStruct), 0, (CONST_STRPTR)program, (CONST_STRPTR)text, (CONST_STRPTR)"OK", NULL, NULL};
        intuition->EasyRequest(NULL, &easy, NULL, TAG_DONE);
        IExec->DropInterface((struct Interface *)intuition);
    } else {
        fprintf(stderr, "%s: %s\n", program, text);
    }
    if (base) {
        IExec->CloseLibrary(base);
    }
}

int amiga_system_ok(const char *program) {
    char text[512];
    struct Library *version = IExec->OpenLibrary((CONST_STRPTR)"version.library", 0);
    const int new_enough = version && (version->lib_Version > NEEDED_VERSION ||
                                       (version->lib_Version == NEEDED_VERSION && version->lib_Revision >= NEEDED_REVISION));
    if (!new_enough) {
        // (the release the system has, in words, where version.library can say: 53.3 and later)
        const char *release = NULL;
        struct VersionIFace *iversion = version && version->lib_Version >= 53 ?
            (struct VersionIFace *)IExec->GetInterface(version, (CONST_STRPTR)"main", 1, NULL) : NULL;
        if (iversion) {
            release = (const char *)iversion->GetReleaseString();
        }
        snprintf(text, sizeof text, "%s needs " NEEDED_RELEASE " or later.\n\nThis system has %s.", program,
                 release ? release : "an older release");
        if (iversion) {
            IExec->DropInterface((struct Interface *)iversion);
        }
        if (version) {
            IExec->CloseLibrary(version);
        }
        say(program, text);
        return 0;
    }
    IExec->CloseLibrary(version);
    struct Library *mesa = IExec->OpenLibrary((CONST_STRPTR)"mesa.library", 0);
    if (!mesa) {
        snprintf(text, sizeof text, "%s needs mesa.library in LIBS:, for OpenGL.\n\nIt was not found.", program);
        say(program, text);
        return 0;
    }
    IExec->CloseLibrary(mesa);
    // (started from Workbench, with no Shell: clib4 makes a console window the program's streams, both its stdio and
    // its DOS Input(), Output() and ErrorOutput(), and the window opens the first time either is used, an empty
    // "Output" window at start-up or when covers were downloaded. There is no one to read it: NIL: for both. clib4
    // puts back the streams it replaced as the program ends. From a Shell they stay as they are.)
    if (!IDOS->Cli()) {
        freopen("NIL:", "r", stdin);
        freopen("NIL:", "w", stdout);
        freopen("NIL:", "w", stderr);
        const BPTR in = IDOS->Open((CONST_STRPTR)"NIL:", MODE_OLDFILE);
        const BPTR out = IDOS->Open((CONST_STRPTR)"NIL:", MODE_NEWFILE);
        const BPTR err = IDOS->Open((CONST_STRPTR)"NIL:", MODE_NEWFILE);
        if (in) {
            IDOS->SelectInput(in);
        }
        if (out) {
            IDOS->SelectOutput(out);
        }
        if (err) {
            IDOS->SelectErrorOutput(err);
        }
    }
    return 1;
}
#endif
