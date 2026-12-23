// SPDX-License-Identifier: GPL-3.0-only
// AmigaOS 4: runs a game for the launcher and gives back its code's memory when it ends.
//
//   <launcher>-run PROGRAM [ARGUMENTS]
//
// AmigaOS 4.1 (up to Final Edition Update 3) keeps the code of a program after it ends, one copy for each different
// file, also when that memory runs out, and has about 240 MB in all for programs' code. A game's is 15 to 35 MB, so after a
// dozen or so different games nothing big started any more ("file is not executable"). Memory elf.library gets from a
// hook of the caller's is given back, so the game is loaded here with elf.library and such a hook. This program is a
// small one of its own, not part of the launcher, because the game runs in its process.
//
// Built with newlib, not clib4: clib4.library keeps one context for a process, which must be the game's.
#include <dos/dosextens.h>
#include <proto/dos.h>
#include <proto/elf.h>
#include <proto/exec.h>

struct ElfIFace *IElf;

static const char version[] __attribute__((used)) = "$VER: recomp-run 1.0 (23.12.2026)";

#define PAGE 65536UL
#define GAME_STACK (4UL * 1024 * 1024)

// The hook's memory: whole pages of its own for each section (elf.library changes the protection of the pages a
// section is in, and what else was there could then not be written), and always from AllocVecTags (elf.library frees
// one of the blocks with FreeVec itself). A section with code is in executable memory.
static ULONG section_memory(struct Hook *hook, Elf32_Handle handle, struct ElfHookMsg *msg) {
    (void)hook;
    (void)handle;
    if (msg->OpCode == ELFCMD_MEM_ALLOC) {
        if (msg->Arg1 > 0xFFFFFFFFUL - PAGE) {
            return 0;
        }
        const uint32 size = msg->Arg1 ? (msg->Arg1 + PAGE - 1) & ~(PAGE - 1) : PAGE;
        const uint32 type = (msg->Arg3 & SWF_EXECINSTR) ? MEMF_EXECUTABLE : MEMF_PRIVATE;
        return (ULONG)IExec->AllocVecTags(size, AVT_Type, type, AVT_Alignment, PAGE, AVT_ClearWithValue, 0, TAG_DONE);
    }
    if (msg->OpCode == ELFCMD_MEM_FREE) {
        IExec->FreeVec((APTR)msg->Arg1); // (which takes NULL too)
    }
    return 0;
}

static struct Hook section_hook = {{0}, (HOOKFUNC)section_memory, 0, 0};

static void complain(const char *what, const char *program) {
    BPTR to = IDOS->ErrorOutput();
    IDOS->FPrintf(to ? to : IDOS->Output(), "%s%s\n", what, program);
}

static int blank(char c) {
    return c == ' ' || c == '\t';
}

// The first word of a command line, as the shell reads it: in quotes, where *" is a quote and ** a star, or up to the
// next space. What follows it is returned; `word` has room for the whole line.
static const char *first_word(const char *line, char *word) {
    while (blank(*line)) {
        line++;
    }
    if (*line == '"') {
        line++;
        while (*line && *line != '\n' && *line != '"') {
            if (*line == '*' && line[1] && line[1] != '\n') {
                line++;
            }
            *word++ = *line++;
        }
        if (*line == '"') {
            line++;
        }
    } else {
        while (*line && *line != '\n' && !blank(*line)) {
            *word++ = *line++;
        }
    }
    *word = 0;
    while (blank(*line)) {
        line++;
    }
    return line;
}

static int32 run(const char *program, const char *arguments, int32 length) {
    int32 code = RETURN_FAIL;
    BPTR file = IDOS->Lock(program, SHARED_LOCK);
    BPTR folder = file ? IDOS->ParentDir(file) : ZERO;
    if (file) {
        IDOS->UnLock(file);
    }
    APTR entry = NULL;
    Elf32_Handle elf = folder ? IElf->OpenElfTags(OET_Filename, program, OET_MEMHook, &section_hook, TAG_DONE) : NULL;
    BPTR segment = ZERO;
    if (elf && IElf->ElfLoadSegTags(elf, ELS_FreeUnneeded, TRUE, ELS_ProgramEntry, &entry, TAG_DONE) == ELF32_NO_ERROR && entry) {
        segment = IDOS->AllocSegList(entry, NULL, 0, PSIKEY_INIT);
    }
    if (segment) {
        // (the game's own name and PROGDIR: while it runs)
        char name[1024];
        const int32 named = IDOS->GetCliProgramName(name, sizeof name);
        IDOS->SetCliProgramName(program);
        BPTR before = IDOS->SetProgramDir(folder);
        code = IDOS->RunCommand(segment, GAME_STACK, arguments, length);
        IDOS->SetProgramDir(before);
        if (named) {
            IDOS->SetCliProgramName(name);
        }
        IDOS->UnLoadSeg(segment);
    } else {
        complain("could not be loaded: ", program);
    }
    if (elf) {
        IElf->CloseElfTags(elf, CET_UnloadSeg, TRUE, CET_CloseAll, TRUE, TAG_DONE);
    }
    if (folder) {
        IDOS->UnLock(folder);
    }
    return code;
}

int main(void) {
    const char *line = IDOS->GetArgStr();
    uint32 length = 0;
    while (line && line[length]) {
        length++;
    }
    // (the program's name and the arguments, each at most the whole line; RunCommand wants a line feed at the end)
    char *program = IExec->AllocVecTags(length + 1, AVT_Type, MEMF_PRIVATE, TAG_DONE);
    char *arguments = IExec->AllocVecTags(length + 2, AVT_Type, MEMF_PRIVATE, TAG_DONE);
    struct Library *base = IExec->OpenLibrary("elf.library", 52);
    IElf = base ? (struct ElfIFace *)IExec->GetInterface(base, "main", 1, NULL) : NULL;
    int32 code = RETURN_FAIL;
    if (program && arguments && IElf) {
        const char *rest = line ? first_word(line, program) : "";
        int32 used = 0;
        while (rest[used]) {
            arguments[used] = rest[used];
            used++;
        }
        if (!used || arguments[used - 1] != '\n') {
            arguments[used++] = '\n';
        }
        arguments[used] = 0;
        if (line && *program) {
            code = run(program, arguments, used);
        } else {
            complain("which program?", "");
        }
    }
    if (IElf) {
        IExec->DropInterface((struct Interface *)IElf);
    }
    if (base) {
        IExec->CloseLibrary(base);
    }
    IExec->FreeVec(arguments);
    IExec->FreeVec(program);
    return code;
}
