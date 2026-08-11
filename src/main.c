#include "cmd.h"
#include "dispatch.h"
#include "store.h"

#include <stdio.h>
#include <string.h>

int main(void)
{
    char buf[256];
    Store *s = store_new();
    if (s == NULL)
        return 1;                    /* allocation failed; nothing to run on */

    while (fgets(buf, sizeof buf, stdin) != NULL) {

        size_t len = strlen(buf);
		if (len > 0 && buf[len - 1] == '\n')
			buf[len - 1] = '\0';

        /* 2. Truncated line: report it, drain the rest of the line from the
         *    stream up to the next \n, then continue. This has to happen
         *    BEFORE cmd exists, so the continue cannot skip a cmd_free(). */

        /* 3. Parse */
        Command cmd;
        if (cmd_parse_line(buf, &cmd) < 0) {
            /* -1 means allocation failure — a real error, not a bad command. */
            break;                   /* or report and continue; your call */
        }

        /* 4. Execute */
        Response r = execute(s, cmd);

        /* 5. Print r according to the table in docs/M1.md */
        switch (r.status) {
        /* ... six cases ... */
        }

        /* 6. Release this iteration's command. Every path needs this,
         *    including the CMD_BAD one. */
        cmd_free(&cmd);
    }

    store_free(s);
    return 0;
}