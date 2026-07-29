#ifndef EDGEKV_CMD_H
#define EDGEKV_CMD_H

/* ---------------------------------------------------------------------------
 * cmd — one line of text -> a Command struct.
 *
 * M1 input grammar (deliberately narrow; it widens later):
 *   SET <key> <val>
 *   GET <key>
 *   DEL <key>
 * Space-separated; keys and values contain no spaces; verbs are uppercase and
 * matched case-sensitively.
 *
 * Anything that violates the above — unknown verb, wrong argument count, extra
 * trailing tokens — parses to CMD_BAD.
 * ------------------------------------------------------------------------- */

/* In C, enum constants live at file scope and share one flat namespace, so
 * every constant carries its module prefix. */
typedef enum {
    CMD_SET,
    CMD_GET,
    CMD_DEL,
    CMD_BAD     /* Syntactically invalid input. A normal parse result, not an
                 * error condition. */
} CmdOp;

typedef struct {
    CmdOp op;
    char *key;  /* owned by this Command; must be NULL when op == CMD_BAD */
    char *val;  /* likewise; non-NULL only when op == CMD_SET */
} Command;

/* Parse one line.
 *
 * PRE: line is non-NULL and NUL-terminated, with any trailing newline ALREADY
 *      stripped by the caller; out is non-NULL.
 *
 * LINE IS MODIFIED. The parameter is char*, not const char*, on purpose:
 *   strtok() writes NUL bytes into the string it is given. The line's memory
 *   still belongs to the caller — this function never frees it.
 *   If you decide not to mutate the caller's buffer you have to copy it, which
 *   means first answering "how long can a line be?".
 *   (The commented-out `char s[256]; strcpy(s, line);` had a specific problem
 *   here. Work out what happens when line exceeds 255 bytes — and whether
 *   strcpy gives you any way to find out that it did.)
 *
 * FAILURE-PATH SAFETY: the function's first act is to set the three output
 *   fields to CMD_BAD / NULL / NULL. That way cmd_free(out) is safe no matter
 *   which path the function returns through.
 *
 * POST (returns 0):
 *   - op == CMD_BAD            -> key and val are both NULL
 *   - op == CMD_GET / CMD_DEL  -> key is non-NULL (a fresh copy), val is NULL
 *   - op == CMD_SET            -> key and val are both non-NULL (fresh copies)
 *   Any non-NULL key/val is owned exclusively by the Command, lives in memory
 *   independent of line, and must be released by cmd_free().
 * POST (returns -1): out is in a state where cmd_free() is safe and nothing
 *   has leaked.
 *
 * RETURNS: 0  — the function did its job (INCLUDING deciding the input was
 *               CMD_BAD)
 *         -1  — allocation failure only. Invalid user input never returns -1.
 */
int cmd_parse_line(char *line, Command *out);

/* Release the key/value owned by a Command.
 * PRE:  c is non-NULL, and its fields came from cmd_parse_line() (or were set
 *       to NULL by hand).
 * POST: key and val are freed and set to NULL; op is set to CMD_BAD.
 *       Nulling the pointers is what makes a second cmd_free() call safe.
 * NOTE: this does NOT free c itself. A Command is normally a local variable in
 *       the caller's frame. */
void cmd_free(Command *c);

#endif /* EDGEKV_CMD_H */
