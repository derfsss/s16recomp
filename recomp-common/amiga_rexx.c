// SPDX-License-Identifier: GPL-3.0-only
// AmigaOS 4: the ARexx port (amiga_rexx.h). A public message port, read each time round the program's event loop;
// each command is answered at once with a return code (0 done, 10 not known) and, for scripts that ask
// (OPTIONS RESULTS), a result.
#include "amiga_rexx.h"

#ifdef __amigaos4__
#include <ctype.h>
#include <proto/dos.h>
#include <proto/exec.h>
#define __NOLIBBASE__
#define __NOGLOBALIFACE__
#include <proto/rexxsyslib.h>
#undef __NOLIBBASE__
#undef __NOGLOBALIFACE__
#include <rexx/errors.h>
#include <rexx/storage.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct MsgPort *port;
static char port_name[40];
static struct Library *RexxSysBase;
struct RexxSysIFace *IRexxSys;

static void amiga_rexx_close(void) {
    if (!port) {
        return;
    }
    // (nothing can arrive while forbidden: what is waiting is turned away, then the port freed, which takes it off
    // the public list)
    IExec->Forbid();
    struct Message *message;
    while ((message = IExec->GetMsg(port))) {
        ((struct RexxMsg *)message)->rm_Result1 = RC_FATAL;
        ((struct RexxMsg *)message)->rm_Result2 = 0;
        IExec->ReplyMsg(message);
    }
    IExec->FreeSysObject(ASOT_PORT, port);
    IExec->Permit();
    port = NULL;
    port_name[0] = 0;
    IExec->DropInterface((struct Interface *)IRexxSys);
    IExec->CloseLibrary(RexxSysBase);
    IRexxSys = NULL;
    RexxSysBase = NULL;
}

void amiga_rexx_open(const char *name) {
    RexxSysBase = IExec->OpenLibrary((CONST_STRPTR)"rexxsyslib.library", 45);
    IRexxSys = RexxSysBase ? (struct RexxSysIFace *)IExec->GetInterface(RexxSysBase, (CONST_STRPTR)"main", 1, NULL) : NULL;
    if (!IRexxSys) {
        IExec->CloseLibrary(RexxSysBase);
        RexxSysBase = NULL;
        return;  // (no ARexx: no port)
    }
    char base[32];
    size_t length = 0;
    for (const char *at = name; *at && length < sizeof base - 1; at++) {
        if (isalnum((unsigned char)*at)) {
            base[length++] = (char)toupper((unsigned char)*at);
        }
    }
    base[length] = 0;
    // (another copy may be running: the next free name)
    for (int copy = 0; copy < 10 && !port; copy++) {
        if (copy) {
            snprintf(port_name, sizeof port_name, "%s.%d", base, copy);
        } else {
            snprintf(port_name, sizeof port_name, "%s", base);
        }
        IExec->Forbid();
        const int taken = IExec->FindPort((CONST_STRPTR)port_name) != NULL;
        if (!taken) {
            port = IExec->AllocSysObjectTags(ASOT_PORT, ASOPORT_Name, port_name, ASOPORT_Public, TRUE, TAG_DONE);
        }
        IExec->Permit();
    }
    if (port) {
        // (said only in a Shell: started from Workbench there is none, and the line would open an output window)
        if (IDOS->Cli()) {
            fprintf(stderr, "ARexx port: %s\n", port_name);
        }
        atexit(amiga_rexx_close);  // (a public port is never left behind)
    } else {
        port_name[0] = 0;
        IExec->DropInterface((struct Interface *)IRexxSys);
        IExec->CloseLibrary(RexxSysBase);
        IRexxSys = NULL;
        RexxSysBase = NULL;
    }
}

const char *amiga_rexx_name(void) { return port_name; }

void amiga_rexx_poll(amiga_rexx_fn fn, void *user) {
    if (!port) {
        return;
    }
    struct RexxMsg *message;
    while ((message = (struct RexxMsg *)IExec->GetMsg(port))) {
        if (!IRexxSys->IsRexxMsg(message) || (message->rm_Action & RXCODEMASK) != RXCOMM) {
            IExec->ReplyMsg((struct Message *)message);
            continue;
        }
        char line[256];
        snprintf(line, sizeof line, "%s", message->rm_Args[0] ? (const char *)message->rm_Args[0] : "");
        char *command = line;
        while (*command == ' ' || *command == '\t') {
            command++;
        }
        char *argument = command;
        for (; *argument && *argument != ' ' && *argument != '\t'; argument++) {
            *argument = (char)toupper((unsigned char)*argument);
        }
        if (*argument) {
            *argument++ = 0;
        }
        while (*argument == ' ' || *argument == '\t') {
            argument++;
        }
        char *end = argument + strlen(argument);
        while (end > argument && (end[-1] == ' ' || end[-1] == '\t')) {
            *--end = 0;
        }
        int code = RC_ERROR;
        const char *result = fn(user, command, argument, &code);
        message->rm_Result1 = code;
        message->rm_Result2 = 0;
        if (code == RC_OK && result && (message->rm_Action & RXFF_RESULT)) {
            message->rm_Result2 = (int32)IRexxSys->CreateArgstring((CONST_STRPTR)result, strlen(result));
        }
        IExec->ReplyMsg((struct Message *)message);
    }
}
#else
typedef int amiga_rexx_unused;  // (ISO C wants something in every file)
#endif
