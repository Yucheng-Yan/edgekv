#include "dispatch.h"
#include <stddef.h>

Response execute(Store *s, Command cmd)
{
    Response r;
    r.status = RESP_ERR_BAD;
    r.val = NULL;

    switch (cmd.op) {
    case CMD_SET: 
		r.status = (store_set(s, cmd.key, cmd.val) == 0)
             ? RESP_OK : RESP_ERR_INTERNAL;
		break;
    case CMD_GET:
		r.val = store_get(s, cmd.key);
		r.status = (r.val == NULL) ? RESP_NIL : RESP_VALUE;
		break;
    case CMD_DEL:
		r.status = (store_del(s, cmd.key) == -1)
			? RESP_ERR_NOKEY : RESP_OK;
		break;
    case CMD_BAD: 
		r.status = RESP_ERR_BAD;
		break;
    }

    return r;
}