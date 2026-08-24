#include "wal.h"

#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>

#define WAL_LINE_MAX 512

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

/* --- test hooks -----------------------------------------------------------
 *
 * Read once and cached, so the normal path costs one comparison against NULL
 * rather than a getenv() per write — which would show up in the throughput
 * numbers once fsync is switched off and there is nothing left to hide behind.
 *
 * These are switches for the crash tests, not features. Nothing in the normal
 * path reaches them unless the environment asks. */
static const char *fault_mode(void)
{
	static const char *mode;
	static int loaded;
	if (!loaded) {
		mode = getenv("EDGEKV_FAULT");
		loaded = 1;
	}
	return mode;
}

static int fault_is(const char *name)
{
	const char *m = fault_mode();
	return m != NULL && strcmp(m, name) == 0;
}

/* Flush one file descriptor all the way to stable storage.
 *
 * fsync() is NOT the same thing on every platform. On Linux it is what this
 * project needs: the kernel does not return until the device has acknowledged
 * the write. On macOS it only pushes the data as far as the drive's own
 * controller, which may still be holding it in a volatile cache — a power cut
 * there loses data that fsync() already reported as safe. Apple's answer is
 * fcntl(F_FULLFSYNC), which asks the drive to actually commit to the platter.
 *
 * So the guarantee at the top of this file ("once wal_commit() returns, the
 * record is on stable storage") is only true on macOS if this branch exists.
 * The cost is honest rather than hidden: F_FULLFSYNC is substantially slower
 * than fsync() precisely because it is doing more.
 *
 * RETURNS: 0 on success, -1 on failure with errno set — same shape as fsync(). */
static int durable_flush(int fd)
{
#ifdef __APPLE__
	return fcntl(fd, F_FULLFSYNC);
#else
	return fsync(fd);
#endif
}

/* Benchmark-only. Setting EDGEKV_NO_FSYNC breaks the project's one guarantee —
 * it exists solely to measure what that guarantee costs, by running the same
 * workload with the fsync removed. Never set it for anything else. */
static int fsync_disabled(void)
{
	static int disabled = -1;
	if (disabled < 0)
		disabled = (getenv("EDGEKV_NO_FSYNC") != NULL);
	return disabled;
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

	/* INJECTION 1 — die with half a record on disk.
	 * Produces the torn tail that replay's missing-'\n' check has to catch,
	 * and that the die-on-failure policy exists to keep at the end of file. */
	if (fault_is("crash_mid_record")) {
		size_t half = left / 2;
		if (half > 0)
			(void)!write(w->fd, p, half);
		_exit(9);
	}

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

	/* INJECTION 2 — die after write() but before fsync().
	 * The bytes are in the page cache and the client was never told anything.
	 * After a kill -9 the kernel still flushes them, so the record survives;
	 * after a machine-level crash it would not. Either outcome is allowed: the
	 * write was never acknowledged, so nothing is claimed about it. What IS
	 * asserted is that everything before it is intact. */
	if (fault_is("crash_before_fsync"))
		_exit(9);

	if (!fsync_disabled() && durable_flush(w->fd) < 0)
		die("fsync");

	/* INJECTION 3 — die after fsync() returns, before the caller can reply.
	 * This is the acknowledgement gap itself: the record IS durable, and the
	 * client will never hear about it. It must be present after restart, and
	 * the test must not require the client to have seen a +OK for it. */
	if (fault_is("crash_after_fsync"))
		_exit(9);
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
