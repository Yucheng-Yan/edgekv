#ifndef EDGEKV_ENGINE_H
#define EDGEKV_ENGINE_H

#include "cmd.h"
#include "dispatch.h"   /* Response */

/* ---------------------------------------------------------------------------
 * engine — the layer that sequences the write-ahead log and the in-memory
 * store. It exists because neither of them knows about the other:
 *
 *   execute()     mutates memory, knows nothing about disk
 *   wal_commit()  writes to disk, knows nothing about what is in memory
 *
 * Somebody has to call them in the right order, and that order IS the project's
 * guarantee. Putting it here rather than in the transport layer means "which
 * commands get logged" is decided once, in one place, instead of being copied
 * into every future caller.
 *
 * THE ASYMMETRY THAT MAKES RECOVERY WORK:
 *
 *   normal write:   engine_apply()  ->  wal_commit()  ->  execute()
 *   recovery:       wal_replay()    ->  apply cb      ->  execute()
 *
 *   Both paths share execute(); only one passes through wal_commit(). Replay
 *   therefore cannot re-log what it is replaying, and no "am I recovering right
 *   now?" flag is needed anywhere. The structure guarantees it.
 *
 * STARTUP ORDER is sealed inside engine_new(), because getting it wrong is
 * silent: wal_replay() truncates a damaged tail, so a write handle opened
 * before it would be left pointing past the new end of file.
 * ------------------------------------------------------------------------- */

/* Opaque; struct Engine is defined in engine.c. It holds a Store and a Wal. */
typedef struct Engine Engine;

/* Build an engine and recover whatever the log holds.
 *
 * Performs, in this order:
 *   1. store_new()                       an empty store
 *   2. wal_replay(path, ...)             rebuild state, truncate a damaged tail
 *   3. wal_open(path)                    open for appending
 *
 * PRE:  wal_path is non-NULL.
 * POST (success): the store holds exactly the state the log described, and the
 *   log is positioned for appends.
 * POST (failure): everything partially built is released; nothing leaks.
 * RETURNS: an engine, or NULL. NULL means the database could not be recovered
 *   — the caller must not start serving, because the in-memory state would be
 *   incomplete and subsequent writes would be logged on top of a history that
 *   was never fully applied. */
Engine *engine_new(const char *wal_path);

/* Release the engine, its store, and its log handle.
 * PRE:  e came from engine_new(), or is NULL.
 * NOTE: e == NULL returns safely. */
void engine_free(Engine *e);

/* Apply one command: log it if it mutates, then change memory.
 *
 * When this returns, a mutation has already been fsync'd — which is what lets
 * the caller acknowledge the client on the very next line.
 *
 * PRE:  e is non-NULL. cmd is anything cmd_parse_line() can produce, including
 *       CMD_BAD.
 * OWNERSHIP: cmd is passed by value and nothing is taken; the caller still owns
 *       cmd.key / cmd.val and must still call cmd_free().
 * RETURNS: the Response from execute(). Borrowed just like execute()'s — see
 *       the lifetime rules in dispatch.h. */
Response engine_apply(Engine *e, Command cmd);

#endif /* EDGEKV_ENGINE_H */
