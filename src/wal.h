#ifndef EDGEKV_WAL_H
#define EDGEKV_WAL_H

#include "cmd.h"        /* CmdOp */

/* ---------------------------------------------------------------------------
 * wal — persists commands to disk, and rebuilds them from disk on startup.
 *
 * THE LOG IS THE DATABASE. There is no second persistent structure. The
 * in-memory store is volatile, so what survives a restart is this file and
 * nothing else; the store is a derived view, rebuilt by replaying the log from
 * the beginning every time the program starts.
 *
 * WHAT THIS MODULE DOES NOT KNOW: Store, execute(), sockets. How a recovered
 * command gets applied is decided entirely by the caller, through the callback
 * passed to wal_replay(). That is what keeps this module testable without
 * building a Store.
 *
 * FORMAT: one command per line, in its original text form, terminated by '\n'.
 *
 *     SET a 1
 *     DEL b
 *
 * The file is append-only and never modified in the middle. Storing the command
 * verbatim means replay can reuse cmd_parse_line(), and `cat` is a working
 * debugging tool.
 *   CONSEQUENCE FOR CALLERS: keys and values must not contain whitespace. This
 *   is not a new restriction — cmd_parse_line() splits on spaces, so the parser
 *   already guarantees it. Supporting arbitrary bytes would require either
 *   escaping or a length-prefixed binary format; neither is done here.
 *
 * ORDERING — the obligation this module places on its caller:
 *
 *     wal_commit()  ->  execute()  ->  reply to the client
 *
 *   Never the other way round. The reason is not crash safety: memory is
 *   volatile, so after a crash it is rebuilt from the log no matter which came
 *   first. The reason is that writing can FAIL. A log that is ahead of memory
 *   repairs itself on the next replay; memory that is ahead of the log has lost
 *   data permanently, and cannot be rolled back — store_set() frees the old
 *   value before installing the new one.
 *
 * FAILURE POLICY: a failed write is fatal. wal_commit() does not return an
 *   error; it prints to stderr and calls _exit(). Once a write has failed, the
 *   file may hold a partial line, and appending after it would splice the
 *   fragment onto the next record — possibly forming a line that looks
 *   perfectly valid ("SET " + "DEL x\n" reads as SET DEL x). Dying is what
 *   guarantees a partial line can only ever sit at the END of the file, which
 *   is exactly the shape I2 below promises and the only shape replay can
 *   detect. The two ends are one design: the writer dies so the reader's check
 *   stays complete.
 *   The cost is real — one full disk drops every connected client, with no
 *   read-only degradation. That is defensible for a single node with no
 *   replica: the server can no longer honour durability, so continuing to
 *   accept writes would mean lying to clients.
 *
 * OWNERSHIP:
 *   - the handle: wal_open() allocates it, the CALLER holds it and must release
 *     it with wal_close()
 *   - key/val passed to wal_commit(): BORROWED. They are formatted into the
 *     file and forgotten — never copied, never freed. The caller's pointers are
 *     untouched.
 *   - key/val handed to the replay callback: BORROWED, and only valid for the
 *     duration of that call. They point into wal_replay()'s own line buffer.
 *     Anything that must outlive the call has to be copied — which store_set()
 *     does anyway.
 *   Note this is the opposite of Store's "the container copies, the container
 *   frees". The WAL keeps nothing in memory; the bytes it cares about are in
 *   the file.
 *
 * INVARIANTS — all of these must hold whenever any wal_* function returns:
 *   I1. Every line in the log is a complete, well-formed command, except
 *       possibly the last one.
 *   I2. An incomplete line can only ever appear at the very end of the file.
 *   I3. Once wal_commit() returns, that record is on stable storage —
 *       fsync() has returned successfully. This is what lets the caller
 *       acknowledge the write.
 *
 * NOT DONE, deliberately: checkpoints (so startup replays the whole log),
 *   compaction (so the file grows without bound), group commit (so every write
 *   pays a full fsync), checksums (I2 makes truncation self-detecting; bit rot
 *   is left to the filesystem), segment rotation.
 * ------------------------------------------------------------------------- */


/* Opaque handle. struct Wal is defined inside wal.c, so callers cannot reach
 * its fields — the same reason struct Store is hidden. */
typedef struct Wal Wal;

/* Called once for each record recovered from the log, in the order the records
 * were written.
 *
 * ctx is whatever the caller handed to wal_replay(), passed through untouched.
 * wal.c never dereferences it — that is what lets this module stay ignorant of
 * Store. C has no closures, so this parameter is the manual stand-in for the
 * environment a closure would have captured.
 *
 * PRE:  op is CMD_SET or CMD_DEL; key is non-NULL; val is non-NULL only when
 *       op == CMD_SET.
 * BORROWED: key and val point into wal_replay()'s line buffer and are valid
 *       only for the duration of this call. Anything that must outlive it has
 *       to be copied — which store_set() does anyway.
 * RETURNS: 0 to continue replaying; -1 to abort (see wal_replay's return). */
typedef int (*WalApplyFn)(void *ctx, CmdOp op, const char *key, const char *val);


/* Open the log for appending.
 *
 * ORDER: call this AFTER wal_replay(). Replay truncates a damaged tail, and a
 *   write handle opened beforehand would be left pointing past the new end of
 *   file. Integrity first, then start writing.
 *
 * PRE:  path is non-NULL.
 * POST (success): the file exists and appends will land at its end.
 * POST (failure): nothing leaks — in particular no file descriptor is left
 *   open. Both open() and malloc() can fail here; doing the malloc first makes
 *   the cleanup a plain free() instead of a free-plus-close.
 * RETURNS: a handle, or NULL with errno set.
 *
 * NOTE: a missing file is not a failure — it is created (O_CREAT). The first
 *   run of the program has no log yet. */
Wal *wal_open(const char *path);

/* Close the log and release the handle.
 *
 * PRE:  w came from wal_open(), or is NULL.
 * POST: the descriptor is closed and w is freed; w must not be used again.
 * NOTE: w == NULL returns safely, matching free(NULL) and store_free(NULL).
 * NOTE: this does NOT fsync. Durability is requested explicitly, by
 *   wal_commit(); hiding a millisecond-scale operation inside a cleanup
 *   function would make the cost invisible at the call site. Anything already
 *   committed is durable regardless — every commit fsyncs. */
void wal_close(Wal *w);

/* Append one mutation to the log and make it durable.
 *
 * When this returns, the record is on stable storage (I3) — the caller may now
 * mutate memory and acknowledge the client, in that order.
 *
 * PRE:  w is non-NULL.
 *       op is CMD_SET or CMD_DEL. CMD_GET and CMD_BAD are a caller bug: reads
 *         change nothing, and rejected input is not a mutation.
 *       key is non-NULL and contains no whitespace.
 *       val is non-NULL and whitespace-free iff op == CMD_SET; NULL for
 *         CMD_DEL.
 *       These are guaranteed by cmd_parse_line(), which splits on spaces, so
 *       nothing is re-checked here.
 * POST: one complete line has been written and fsync() has returned. Short
 *       writes are retried internally; a partial line never reaches the file
 *       through a successful return.
 * RETURNS: nothing. There is no failure to report — every failure path calls
 *       _exit() (see FAILURE POLICY above), so reaching the next statement
 *       means the write is durable. An int return would only invite dead
 *       error-handling code.
 *
 * COST: one fsync() per call — hundreds of microseconds to milliseconds,
 *   three to four orders of magnitude above the rest of this function. This is
 *   the price of the guarantee, not an oversight; batching it is what group
 *   commit would do, and that is deliberately not done. */
void wal_commit(Wal *w, CmdOp op, const char *key, const char *val);

/* Replay the log at `path`, handing every recovered record to apply().
 *
 * This is the NORMAL startup path, not an error path. It runs on every start,
 * clean shutdown and kill -9 alike; a crash changes only what the tail of the
 * file looks like.
 *
 * Reading stops — without error — at a final line that is not terminated by
 * '\n'. That is a record whose write was interrupted, and by I2 it can only be
 * the last line in the file.
 *
 * SIDE EFFECT: the file is truncated to the end of the last complete line
 *   before returning. Leaving the fragment in place would let the next append
 *   splice onto it, and the spliced result can look like a valid record
 *   ("SET " + "DEL x\n" reads as SET DEL x) — undetectable afterwards. Repairing
 *   the file is part of what recovery means here, which is why this function is
 *   not read-only and needs write permission.
 *
 * PRE:  path and apply are non-NULL. ctx may be anything, including NULL; it is
 *       only passed through.
 * POST: apply() has been called once per complete record, in write order, and
 *       the file ends at the last complete record.
 * RETURNS: 0 on success — INCLUDING the case where a damaged tail was cut off,
 *            which is an ordinary outcome, not an error.
 *          -1 if the file could not be read or truncated (errno set), or if
 *            apply() returned -1. Either way the recovered state is incomplete
 *            and the caller must not start serving.
 *
 * NOTE: a missing file returns 0 with apply() never called — that is an empty
 *   database, which is what the first run of the program looks like. Treating
 *   it as an error would stop the program from ever starting. */
int wal_replay(const char *path, WalApplyFn apply, void *ctx);

#endif /* EDGEKV_WAL_H */
