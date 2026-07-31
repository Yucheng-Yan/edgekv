#include "store.h"

#include <stdio.h>

int main(void)
{
	Store *s = store_new();
	store_set(s, "a", "1");
	printf("%s\n", store_get(s, "a"));        /* 1 */
	store_set(s, "a", "999999");            
	printf("%s\n", store_get(s, "a"));    /* 999999 */
	// printf("%p\n", (void*)store_get(s, "zz"));  /* expect (nil) */
	// printf("%d\n", store_del(s, "zz"));    /* expect -1 */
	// printf("%d\n", store_del(s, "a"));     /* expect 0 */
	// // store_free(s);
	
	return 0;
}