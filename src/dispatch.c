#include "dispatch.h"

Response execute(Store *s, Command cmd)
{
    Response r;
    r.status = ...;
    r.val = NULL;

    switch (cmd.op) {
    case CMD_SET: ...
    case CMD_GET: ...
    case CMD_DEL: ...
    case CMD_BAD: ...
    }

    return r;
}