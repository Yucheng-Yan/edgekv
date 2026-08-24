#define WAL_LINE_MAX 512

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

static void die(const char *what)
{
	fprintf(stderr, "FATAL: wal: %s: %s\n", what, strerror(errno));
	_exit(1);
}

void wal_commit(Wal *w, CmdOp op, const char *key, const char *val)
{
	char buf[WAL_LINE_MAX];
	int n;

	if (op == CMD_SET)
		n = snprintf(buf, sizeof buf, "SET %s %s\n", key, val);
	else
		n = snprintf(buf, sizeof buf, "DEL %s\n", key);

	if (n < 0 || n >= (int)sizeof buf)
		die("snprintf");

	size_t left = (size_t)n;
	const char *p = buf;

	while(left > 0) {
		ssize_t written = write(w->fd, p, left);
		if (written < 0) {
			if (errno == EINTR)
				continue;
			die("write");
		}
		p += written;
		left -= (size_t)written;
	}

	if (fsync(w->fd) < 0)
		die("fsync");
	

}

int wal_replay(const char *path, WalApplyFn apply, void *ctx)
{
	FILE *fptr;

	fptr = fopen(path, "r");

	if (fptr == NULL)
		return (errno == ENOENT) ? 0 : -1;

	char log[WAL_LINE_MAX];

	off_t valid_bytes = 0;


	while (fgets(log, sizeof(log), fptr)) {
		size_t len = strlen(log);

		if (log[len - 1] != '\n')
		   break;

		valid_bytes += (off_t)len;

		log[len - 1] = '\0';

		Command cmd;
		if (cmd_parse_line(log, &cmd) < 0) {
			fclose(fptr);
			return -1;
		}

		int rc = apply(ctx, cmd.op, cmd.key, cmd.val);

		cmd_free(&cmd);
		if (rc < 0) { fclose(fptr); return -1; }
	}

	fclose(fptr);
	
	if (truncate(path, valid_bytes) < 0)
		return -1;

	return 0;

}
