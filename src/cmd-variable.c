/*
 * Copyright (c) 2026 Thomas Adam
 *
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <cJSON.h>

#include "cow/cmd.h"
#include "cow/config.h"

static enum cmd_retval cmd_variable_exec(struct cmd *, struct cmd_q *);

struct cmd_entry cmd_setenv_entry = {
	"setenv", "+", 2, 2, "setenv NAME VALUE", cmd_variable_exec, CMD_CONFIG,
};
struct cmd_entry cmd_unsetenv_entry = {
	"unsetenv", "+", 1, 1, "unsetenv NAME", cmd_variable_exec, CMD_CONFIG,
};
struct cmd_entry cmd_define_entry = {
	"define", "+", 2, 2, "define NAME VALUE", cmd_variable_exec, CMD_CONFIG,
};
struct cmd_entry cmd_undefine_entry = {
	"undefine", "+", 1, 1, "undefine NAME", cmd_variable_exec, CMD_CONFIG,
};

const char *
cmd_variable_get(const char *name, bool local)
{
	if (!local)
		return getenv(name);
	if (cow_config == NULL)
		return NULL;
	return cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(
	    cow_config->variables, name));
}

static enum cmd_retval
cmd_variable_exec(struct cmd *self, struct cmd_q *cmdq)
{
	struct args *args = self->args;
	bool local = self->entry == &cmd_define_entry ||
	    self->entry == &cmd_undefine_entry;
	bool remove = self->entry == &cmd_unsetenv_entry ||
	    self->entry == &cmd_undefine_entry;
	const char *name = args->argv[0];
	const char *value = remove ? NULL : args->argv[1];
	if (!cmd_variable_name_valid(name)) {
		cmdq_error(cmdq, "invalid variable name: %s", name);
		return CMD_RETURN_ERROR;
	}
	if (local) {
		if (cow_config == NULL) {
			cmdq_error(cmdq, "%s: configuration unavailable", self->entry->name);
			return CMD_RETURN_ERROR;
		}
		if (!remove) {
			cJSON *item = cJSON_CreateString(value);
			if (item == NULL) {
				cmdq_error(cmdq, "define: cannot allocate value");
				return CMD_RETURN_ERROR;
			}
			bool exists = cJSON_GetObjectItemCaseSensitive(
			    cow_config->variables, name) != NULL;
			bool ok = exists ?
			    cJSON_ReplaceItemInObjectCaseSensitive(
				cow_config->variables, name, item) :
			    cJSON_AddItemToObject(cow_config->variables, name, item);
			if (!ok) {
				cJSON_Delete(item);
				cmdq_error(cmdq, "define: cannot store value");
				return CMD_RETURN_ERROR;
			}
		} else
			cJSON_DeleteItemFromObjectCaseSensitive(
			    cow_config->variables, name);
	} else if ((remove ? unsetenv(name) : setenv(name, value, 1)) != 0) {
		cmdq_error(cmdq, "%s: %s", self->entry->name, strerror(errno));
		return CMD_RETURN_ERROR;
	}
	return CMD_RETURN_NORMAL;
}
