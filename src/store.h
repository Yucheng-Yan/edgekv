#ifndef EDGEKV_STORE_H
#define EDGEKV_STORE_H

/* ---------------------------------------------------------------------------
 * store — an in-memory key -> value map.
 *
 * M1 implementation: fixed-size array + linear scan. A hash table comes later;
 * this header does not change when it does.
 *
 * The store knows nothing about sockets, stdin, or the WAL. It is a pure data
 * structure sitting behind the execute() boundary.
 *
 * OWNERSHIP: the container copies, the container frees.
 *   The store strdup()s the key and value it is given and owns those copies.
 *   The caller's pointers may be freed as soon as the call returns; they are
 *   unrelated to what the store holds.
 *
 * INVARIANTS — all of these must hold whenever any store_* function returns:
 *   I1. entries[0 .. n) are all live; there are no holes in the middle
 *   I2. 0 <= n <= STORE_CAP
 *   I3. all keys in the store are pairwise distinct
 *   I4. every live entry's key and value are non-NULL, NUL-terminated, and
 *       exclusively owned by the store
 * ------------------------------------------------------------------------- */

#define STORE_CAP 1024

/* Opaque handle: struct Store is defined inside store.c, so callers cannot
 * reach its fields. That is what lets the hash table swap in later without
 * touching this header or any caller. */
typedef struct Store Store;

/* Create an empty store.
 * POST: on success the store holds 0 entries and all invariants hold.
 * RETURNS: non-NULL on success; NULL if allocation failed. */
Store *store_new(void);

/* Destroy the store and free every key/value copy it owns.
 * PRE:  s is a pointer returned by store_new(), or NULL.
 * POST: s and all memory it owned are freed; s must not be used again.
 * NOTE: s == NULL must return safely, matching the behaviour of free(NULL). */
void store_free(Store *s);

/* Insert or overwrite.
 * PRE:  s is non-NULL; key and val are non-NULL and NUL-terminated.
 * POST (success): store_get(s, key) returns a string equal to val.
 *   - key already present -> the old value copy is freed, entry count unchanged
 *   - key not present     -> one entry is appended, entry count +1
 * POST (failure): the store is EXACTLY as it was before the call. No half-
 *   written entry, no leak.
 *   This is harder than it looks: if the key copy succeeds and the value copy
 *   then fails, who owns the block that was already allocated? That is the one
 *   genuine difficulty in this function — work it out before writing code.
 * RETURNS: 0 on success; -1 if allocation failed or the store is full. */
int store_set(Store *s, const char *key, const char *val);

/* Look up a key.
 * PRE:  s is non-NULL; key is non-NULL and NUL-terminated.
 * POST: the store is not modified.
 * RETURNS: a pointer to the store's INTERNAL value copy, or NULL if the key
 *   is not present.
 *
 * CALLER CONSTRAINT — important. The returned pointer is owned by the store:
 *   - it must not be freed by the caller
 *   - it is invalidated by the next store_set()/store_del() on the same key,
 *     and by store_free()
 *   Inside M1's single-threaded REPL the value is printed immediately, so this
 *   is safe. It stops being safe once a network layer can queue a response;
 *   see the open-issues section of docs/M1.md. */
const char *store_get(Store *s, const char *key);

/* Delete a key.
 * PRE:  s is non-NULL; key is non-NULL and NUL-terminated.
 * POST (success): that entry's key and value copies are freed, the entry count
 *   drops by 1, and I1 (no holes) still holds.
 *   How do you keep the array hole-free after removing an entry from the
 *   middle? There is a choice to make here — record which one you picked, and
 *   what it costs, in docs/M1.md.
 * POST (failure): the store is not modified.
 * RETURNS: 0 on success; -1 if the key was not present.
 *
 * NOTE: -1 here means "not found", which is an ordinary business outcome, not
 * a failure of the function. That is a different meaning from store_set()'s -1
 * (a real failure). The inconsistency is known and deliberately left in for
 * M1 — the point is to be able to explain why it is bad. */
int store_del(Store *s, const char *key);

#endif /* EDGEKV_STORE_H */
