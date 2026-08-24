#include "cmd.h"
#include "engine.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Where the log lives. Overridable so each crash-test run can point at its own
 * scratch file instead of them all fighting over one. */
static const char *wal_path(void)
{
    const char *p = getenv("EDGEKV_WAL");
    return (p != NULL && *p != '\0') ? p : "edgekv.wal";
}

int main(void)
{
    char buf[256];

    /* Unbuffered stdout. When stdout is a pipe — exactly the case under the
     * crash tests — stdio defaults to FULL buffering, so a "+OK" would sit in
     * this process's own memory until 4KB piled up. A kill -9 then destroys it,
     * and the test would conclude the write was never acknowledged even though
     * it had been fsync'd.
     *
     * That is the acknowledgement gap in miniature: the record is durable, the
     * client never hears about it. Over a socket it would be a lost packet;
     * here it is a stdio buffer. Turning buffering off shrinks the window down
     * to the write() syscall, which is the best a single process can do — the
     * gap itself cannot be closed (see the one-directional guarantee in
     * README.md). */
    setvbuf(stdout, NULL, _IONBF, 0);

    Engine *e = engine_new(wal_path());
    if (e == NULL) {
        fprintf(stderr, "FATAL: could not recover %s\n", wal_path());
        return 1;
    }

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

        /* engine_apply, not execute: the engine is what gets the record onto
         * disk before the store changes, and therefore before the +OK below. */
        Response r = engine_apply(e, cmd);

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

    engine_free(e);
    return 0;
}
