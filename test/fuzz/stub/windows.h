#ifndef FUZZ_WINDOWS_STUB_H
#define FUZZ_WINDOWS_STUB_H

#include <stdio.h>
#include <string.h>

#define MOVEFILE_REPLACE_EXISTING 0x00000001U
#define MOVEFILE_WRITE_THROUGH   0x00000008U

static int MoveFileExA(const char *from, const char *to,
                       unsigned long flags)
{
    (void)flags;
    return rename(from, to) == 0;
}

#endif
