typedef struct Store Store;

Store *store_new(void);
void   store_free(Store *s);

int         store_set(Store *s, const char *key, const char *val);
const char *store_get(Store *s, const char *key);   
int         store_del(Store *s, const char *key);   