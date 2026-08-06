/* Own header first: proves cmd.h is self-contained and lets the compiler
 * reconcile these definitions against the declarations. */
#include "cmd.h"

#include <stdlib.h>
#include <string.h>

int cmd_parse_line(char *line, Command *out)
{
	char *verb, *key, *val;

	out->op = CMD_BAD;
	out->key = NULL;
	out->val = NULL;

	verb = strtok(line, " ");

	if (verb == NULL)
		return 0;
	
	if (strcmp(verb, "SET") == 0) {
		key = strtok(NULL, " ");
		val = strtok(NULL, " ");
		if (key == NULL || val == NULL || strtok(NULL, " ") != NULL)
			return 0;
	
		out->key = strdup(key);
		out->val = strdup(val);

		if (out->key == NULL || out->val == NULL) {
			cmd_free(out);
			return -1;
		}

		out->op = CMD_SET;
		return 0;
	} else if (strcmp(verb, "GET") == 0) {
		key = strtok(NULL, " ");
		if (key == NULL || strtok(NULL, " ") != NULL)
			return 0;

		out->key = strdup(key);

		if (out->key == NULL) {
			cmd_free(out);
			return -1;
		}

		out->op = CMD_GET;
		return 0;
	} else if (strcmp(verb, "DEL") == 0) {
		key = strtok(NULL, " ");
		if (key == NULL || strtok(NULL, " ") != NULL)
			return 0;

		out->key = strdup(key);

		if (out->key == NULL) {
			cmd_free(out);
			return -1;
		}

		out->op = CMD_DEL;
		return 0;
	}
	return 0;

}

void cmd_free(Command *c)
{
    free(c->key);
	free(c->val);
	c->key = NULL;
	c->val = NULL;
	c->op  = CMD_BAD;
}
