#include "wal.h"

#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>

struct Wal { int fd; };


Wal *wal_open(const char *path)
{
}

void wal_close(Wal *w)
{
}

void wal_commit(Wal *w, CmdOp op, const char *key, const char *val)
{
}

int wal_replay(const char *path, WalApplyFn apply, void *ctx)
{
}
