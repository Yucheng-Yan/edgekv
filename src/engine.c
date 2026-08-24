#include "engine.h"

#include "store.h"
#include "wal.h"

#include <stdlib.h>

struct Engine {
    Store *store;
    Wal   *wal;
};

/* The replay callback. It is static because only this file knows that the ctx
 * a recovering WAL hands back is a Store *.
 *
 * Note what it calls: execute(), NOT engine_apply(). That is the whole reason
 * the engine layer exists — recovery reuses the state-mutating function without
 * going anywhere near wal_commit(), so replaying the log cannot append to it.
 *
 * The casts drop const because Command's fields are char *. They are safe:
 * execute() only reads them, and nothing here outlives the call. */
static int apply_to_store(void *ctx, CmdOp op, const char *key, const char *val)
{
    Store *s = ctx;
    Command cmd;
    Response r;

    cmd.op  = op;
    cmd.key = (char *)key;
    cmd.val = (char *)val;

    r = execute(s, cmd);

    /* RESP_ERR_INTERNAL means store_set() could not allocate. The recovered
     * state is now missing a record that the log says exists, so recovery has
     * failed — tell wal_replay() to stop. Every other status is a normal
     * outcome (a DEL of an absent key, for instance, is fine during replay). */
    return (r.status == RESP_ERR_INTERNAL) ? -1 : 0;
}

Engine *engine_new(const char *wal_path)
{
    Engine *e = malloc(sizeof *e);
    if (e == NULL)
        return NULL;

    /* Null both handles first so engine_free() is safe from any failure point
     * below — wal_close(NULL) and store_free(NULL) are both no-ops. This is the
     * single-cleanup-path idiom: one exit, no per-branch teardown. */
    e->store = NULL;
    e->wal   = NULL;

    e->store = store_new();
    if (e->store == NULL)
        goto fail;

    /* Recover BEFORE opening for writes: replay truncates a damaged tail, and
     * an append handle opened first would point past the new end of file. */
    if (wal_replay(wal_path, apply_to_store, e->store) < 0)
        goto fail;

    e->wal = wal_open(wal_path);
    if (e->wal == NULL)
        goto fail;

    return e;

fail:
    engine_free(e);
    return NULL;
}

void engine_free(Engine *e)
{
    if (e == NULL)
        return;
    wal_close(e->wal);
    store_free(e->store);
    free(e);
}

Response engine_apply(Engine *e, Command cmd)
{
	if (cmd.op == CMD_SET || cmd.op == CMD_DEL)
		wal_commit(e->wal, cmd.op, cmd.key, cmd.val);
	
	return execute(e->store, cmd);
}
