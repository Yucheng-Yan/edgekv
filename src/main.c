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

        /* Strip the trailing newline — cmd_parse_line requires it gone.
         *
         * Its ABSENCE means the line did not fit in buf, so the rest of it is
         * still sitting in the stream and would otherwise be read back as a
         * second, bogus command. Report the line, drain the remainder, skip.
         *
         * This runs BEFORE cmd exists, which is what makes the continue safe:
         * there is nothing yet for it to leak.
         *
         * KNOWN ISSUE: a final line ending at EOF with no newline is
         * indistinguishable from a truncated one here, and gets the same
         * error. See docs/M1.md. */
        size_t len = strlen(buf);
        if (len > 0 && buf[len - 1] == '\n') {
            buf[len - 1] = '\0';
        } else {
            int ch;
            printf("-ERR line too long\n");
            while ((ch = getchar()) != '\n' && ch != EOF)
                ;
            continue;
        }

        Command cmd;
        if (cmd_parse_line(buf, &cmd) < 0)
            break;      /* -1 is allocation failure, NOT a bad command (which
                         * comes back as CMD_BAD with a 0 return). Out of memory
                         * means there is no point continuing here. A server
                         * cannot take this exit — it has to drop the one
                         * connection and keep serving the others. */

        Response r = execute(s, cmd);

        /* Wire format: see the response table in docs/M1.md. No default case,
         * so adding a RespStatus makes -Wswitch flag this spot. */
        switch (r.status) {
			case RESP_OK:           printf("+OK\n");                break;
			case RESP_VALUE:        printf("$%s\n", r.val);         break;
			case RESP_NIL:          printf("$(nil)\n");             break;
			case RESP_ERR_NOKEY:    printf("-ERR no such key\n");   break;
			case RESP_ERR_BAD:      printf("-ERR bad command\n");   break;
			case RESP_ERR_INTERNAL: printf("-ERR internal\n");      break;
        }

        /* Every iteration that got past cmd_parse_line owns a Command, even a
         * CMD_BAD one. r.val borrowed the store's memory and has already been
         * printed, so it is dead by now — which is the rule the borrowed
         * Response design depends on. */
        cmd_free(&cmd);
    }

    store_free(s);
    return 0;
}