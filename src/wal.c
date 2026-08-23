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
	int fd = open(path, O_WRONLY | O_APPEND | O_CREAT, 0644);
	if (fd == -1)
		return NULL;

	Wal *wal = malloc(sizeof(Wal));
	if (wal == NULL) {
		close(fd);
		return NULL;
	}
	wal->fd = fd;

	return wal;
}

void wal_close(Wal *w)
{
	if (w == NULL)
		return;
	close(w->fd);
	free(w);
}

void wal_commit(Wal *w, CmdOp op, const char *key, const char *val)
{
}

int wal_replay(const char *path, WalApplyFn apply, void *ctx)
{
}
