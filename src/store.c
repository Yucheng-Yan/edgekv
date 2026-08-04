/* A .c file includes its own header FIRST. If store.h is missing a dependency
 * of its own, this ordering makes it a compile error right here; putting
 * <stdlib.h> above it would hide the problem. */
#include "store.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* The full definition of struct Store exists only in this file; the rest of
 * the program sees the opaque Store typedef.
 *
 * Design the fields yourself. They need to express:
 *   - a set of (key, value) entries, capacity STORE_CAP
 *   - how many entries are currently live
 * Once you have them, re-read invariants I1-I4 in store.h and check that this
 * set of fields can actually express all four. */
struct Tuple {
	char *key;
	char *value;
};

struct Store {
	struct Tuple entries[STORE_CAP];
	int currEntries;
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
	struct Store *s = calloc(1, sizeof(Store));
    return s; 
}

void store_free(Store *s)
{
	if (s == NULL)
		return;

	int len = s->currEntries;
	for (int i = 0; i < len; i++) {
		free(s->entries[i].key);
		free(s->entries[i].value);
	}
	
    free(s);
}

int store_set(Store *s, const char *key, const char *val)
{
	// if key exists
	int keyIndex;
	keyIndex = find_index(s, key);
	if (keyIndex >= 0) {
		char *valCopy = strdup(val);
		if (valCopy == NULL) 
			return -1;
		// free the old value
		free(s->entries[keyIndex].value);
		s->entries[keyIndex].value = valCopy;
		return 0;
	} else {
		if (s->currEntries < STORE_CAP) {
			keyIndex = s->currEntries;
			// do the work that could possibly go wrong
			char *keyCopy = strdup(key);
			char *valCopy = strdup(val);

			if (keyCopy == NULL || valCopy == NULL) {
				free(keyCopy);
				free(valCopy);
				return -1;
			}

			s->entries[keyIndex].key = keyCopy;
			s->entries[keyIndex].value = valCopy;
			s->currEntries++;
			return 0;
		}
		return -1;
	}
}

const char *store_get(Store *s, const char *key)
{
    int index = 0;
	index = find_index(s, key);
	if (index >= 0)
		return s->entries[index].value;
	else
		return NULL;
}

int store_del(Store *s, const char *key)
{
    int keyIndex = find_index(s, key);
	if (keyIndex == -1)
		return -1;

	free(s->entries[keyIndex].key);
	free(s->entries[keyIndex].value);
	
	while (keyIndex + 1 < s->currEntries) {
		s->entries[keyIndex].key = s->entries[keyIndex + 1].key;
		s->entries[keyIndex].value = s->entries[keyIndex + 1].value;
		keyIndex++;
	}

	s->currEntries--;
	return 0;
}

static int find_index(const Store *s, const char *key)
{
    
	for (int i = 0; i < s->currEntries; i++) {
		if (strcmp(s->entries[i].key, key) == 0) 
			return i;
	}	
	return -1;
}
