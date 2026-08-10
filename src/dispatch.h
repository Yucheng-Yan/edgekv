#ifndef EDGEKV_DISPATCH_H
#define EDGEKV_DISPATCH_H

#include "cmd.h"
#include "store.h"

/* ---------------------------------------------------------------------------
 * dispatch — turn a parsed Command into store calls, and report the outcome.
 *
 * This is the hard boundary between the transport side (stdin now, sockets
 * later) and the storage side. Everything crossing it does so as a Command
 * going in and a Response coming out.
 *
 * What must NOT appear in dispatch.c:
 *   - printf / any I/O          -> that belongs to the caller
 *   - strtok / any parsing      -> that belongs to cmd.c
 * If either shows up, a layer has leaked and the boundary is no longer real.
 * ------------------------------------------------------------------------- */

typedef enum {
    RESP_OK,            /* SET or DEL succeeded.        val == NULL */
    RESP_VALUE,         /* GET hit.                     val != NULL */
    RESP_NIL,           /* GET miss — not an error.     val == NULL */
    RESP_ERR_NOKEY,     /* DEL on a key that is absent. val == NULL */
    RESP_ERR_BAD,       /* The command did not parse.   val == NULL */
    RESP_ERR_INTERNAL   /* store_set failed: full, or allocation failed.
                         * store_set returns -1 for both and does not tell them
                         * apart, so neither does this. Split it only when a
                         * caller actually needs the difference. */
} RespStatus;

/* A Response is a VIEW, not a value.
 *
 * BORROWED POINTER. On RESP_VALUE, val points into the store's own memory —
 * it is the pointer store_get() returned, passed straight through.
 *   - do NOT free it
 *   - do NOT store it
 *   - const is not decoration: it is what makes a stray free() a compile error
 *
 * LIFETIME — the one rule that makes this design correct:
 *   A Response must be consumed before control returns to the caller's main
 *   loop. Read it, format it into wherever the bytes are going, and drop it.
 *
 *   It is invalidated by the next store_set() or store_del() on the same key,
 *   because store_set() frees the old value copy before installing the new one.
 *   That needs no threads to bite: under a single-reactor event loop, holding a
 *   Response across epoll_wait() lets another connection's SET free the very
 *   bytes this Response points at.
 *
 * There is deliberately no response_free(). The struct owns nothing, so it is
 * returned by value and simply goes out of scope. */
typedef struct {
    RespStatus status;
    const char *val;    /* non-NULL only when status == RESP_VALUE */
} Response;

/* Execute one command against the store.
 *
 * PRE:  s is non-NULL. cmd is any value cmd_parse_line() can produce, INCLUDING
 *       CMD_BAD.
 *
 * OWNERSHIP: cmd is passed by value and this function takes ownership of
 *   nothing. cmd.key and cmd.val still belong to the caller, who must still
 *   call cmd_free() afterwards. Whatever the store keeps, it keeps as its own
 *   copies (see store.h, "the container copies, the container frees").
 *
 * POST: the store is modified only as the command asks. On RESP_ERR_INTERNAL
 *   the store is exactly as it was, inherited from store_set()'s own guarantee.
 *
 * MAPPING:
 *   CMD_SET -> store_set  0 -> RESP_OK          -1 -> RESP_ERR_INTERNAL
 *   CMD_GET -> store_get  non-NULL -> RESP_VALUE     NULL -> RESP_NIL
 *   CMD_DEL -> store_del  0 -> RESP_OK          -1 -> RESP_ERR_NOKEY
 *   CMD_BAD ->            RESP_ERR_BAD
 *
 *   Note store_del's -1 and store_set's -1 mean different things — "key absent"
 *   versus "the call failed". This function is where that ambiguity is resolved
 *   into two distinct statuses; see the closing note in store.h.
 *
 * RETURNS: a Response by value. This function cannot fail — every outcome,
 *   including allocation failure downstream, is expressible as a status. */
Response execute(Store *s, Command cmd);

#endif /* EDGEKV_DISPATCH_H */
