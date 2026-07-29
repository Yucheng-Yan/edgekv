/* A .c file includes its own header FIRST. If store.h is missing a dependency
 * of its own, this ordering makes it a compile error right here; putting
 * <stdlib.h> above it would hide the problem. */
#include "store.h"

#include <stdlib.h>
#include <string.h>

/* The full definition of struct Store exists only in this file; the rest of
 * the program sees the opaque Store typedef.
 *
 * Design the fields yourself. They need to express:
 *   - a set of (key, value) entries, capacity STORE_CAP
 *   - how many entries are currently live
 * Once you have them, re-read invariants I1-I4 in store.h and check that this
 * set of fields can actually express all four. */
struct Store {
    /* TODO */
    int placeholder;   /* delete once the real fields are in */
};

/* Write this one first: a linear search for a key.
 * All three public operations need it, so factoring it out saves writing the
 * same loop three times.
 *
 * static — every function internal to a .c file is static. It stays out of the
 * symbol table and out of the linker's global namespace.
 *
 * Return an index, or a pointer? Either works, but the choice changes how
 * awkward store_del() is to write. Decide before you start. */
static int find_index(const Store *s, const char *key);

Store *store_new(void)
{
    return NULL;    /* TODO */
}

void store_free(Store *s)
{
    (void)s;        /* TODO — delete these (void) casts as you implement */
}

int store_set(Store *s, const char *key, const char *val)
{
    (void)s; (void)key; (void)val;
    return -1;      /* TODO */
}

const char *store_get(Store *s, const char *key)
{
    (void)s; (void)key;
    return NULL;    /* TODO */
}

int store_del(Store *s, const char *key)
{
    (void)s; (void)key;
    return -1;      /* TODO */
}

static int find_index(const Store *s, const char *key)
{
    (void)s; (void)key;
    return -1;      /* TODO */
}
