/* Own header first: proves cmd.h is self-contained and lets the compiler
 * reconcile these definitions against the declarations. */
#include "cmd.h"

#include <stdlib.h>
#include <string.h>

int cmd_parse_line(char *line, Command *out)
{
    (void)line; (void)out;
    return -1;      /* TODO */
}

void cmd_free(Command *c)
{
    (void)c;        /* TODO */
}
