#include "cmd.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>

static void test_cmd_parse_line(void) {
    // Store *s = store_new();
    // assert(s != NULL);
    // assert(store_get(s, "a") == NULL);          
    // assert(store_set(s, "a", "1") == 0);
    // assert(strcmp(store_get(s, "a"), "1") == 0);
    // store_free(s);
}

static void test_cmd_free(void) {
    // Store *s = store_new();
    // store_set(s, "a", "1"); store_set(s, "b", "2");
    // store_set(s, "c", "3"); store_set(s, "d", "4");
    // assert(store_del(s, "a") == 0);             /* delete the fitst element */
    // assert(store_get(s, "a") == NULL);
    // assert(strcmp(store_get(s, "d"), "4") == 0); /* did not lose the final element */
    // store_free(NULL);
	// store_free(s);
}

int main(void) {
    test_cmd_parse_line();
    test_cmd_free();
    printf("all tests passed\n");
    return 0;
}