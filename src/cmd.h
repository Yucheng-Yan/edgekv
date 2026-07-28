typedef enum { CMD_SET, CMD_GET, CMD_DEL, CMD_BAD } CmdOp;

typedef struct {
    CmdOp op;
    char *key;   
    char *val;   
} Command;

int cmd_parse_line(char *line, Command *out);
void cmd_free(Command *c);