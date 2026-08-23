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

typedef struct Wal Wal;

typedef int (*WalApplyFn)(void *ctx, CmdOp op, const char *key, const char *val);


Wal *wal_open(const char *path);

void wal_close(Wal *w);

void wal_commit(Wal *w, CmdOp op, const char *key, const char *val);

int wal_replay(const char *path, WalApplyFn apply, void *ctx);

#endif /* EDGEKV_WAL_H */
