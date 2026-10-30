/* Verify configuration exec scheduling without launching applications. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "cow/cmd.h"
#include "cow/command.h"
#include "cow/config.h"
#include "cow/ipc.h"
#include "cow/memory.h"
#include "cow/menu.h"
#include "cow/wm.h"

static unsigned	   launches;
static const char *expected_command;
static const char *expected_value;

/* Replace only the process launcher; exercise the real loader and quit -r.
 * The trailing definition must be available before any process launches.
 */
void
cow_command_execute_with_event(const char *command, const char *event)
{
	(void)event;
	assert(!cow_ipc.startup_mode);
	assert(strcmp(command, expected_command) == 0);
	assert(strcmp(cmd_variable_get("ready", true), expected_value) == 0);
	launches++;
}

void
cow_command_execute(const char *command)
{
	cow_command_execute_with_event(command, NULL);
}

static bool
run(const char *text)
{
	struct cmd_list *list  = NULL;
	char		*cause = NULL;
	assert(cmd_string_parse(text, &list, NULL, 0, &cause) == 0);
	struct cmd_q *queue = cmdq_new();
	queue->client_fd    = -1;
	cmdq_run(queue, list);
	bool ok = !queue->failed && ARRAY_LENGTH(&queue->causes) == 0;
	cmdq_free(queue);
	cmd_list_free(list);
	xfree(cause);
	return ok;
}

static void
write_config(const char *path, const char *text)
{
	FILE *file = fopen(path, "w");
	assert(file != NULL);
	assert(fputs(text, file) >= 0);
	assert(fclose(file) == 0);
}

int
main(void)
{
	char path[] = "/tmp/cow-exec-reload-XXXXXX";
	int  fd	    = mkstemp(path);
	assert(fd >= 0);
	assert(close(fd) == 0);
	wl_list_init(&cow_wm.menus);
	wl_list_init(&cow_wm.open_menus);
	wl_list_init(&cow_wm.menu_graveyard);
	wl_list_init(&cow_wm.views);
	wl_list_init(&cow_wm.outputs);
	wl_list_init(&cow_wm.containers);
	wl_list_init(&cow_wm.seats);
	cow_config	      = cow_config_create();
	cow_ipc.skip_defaults = true;

	write_config(path, "exec startup\ndefine ready startup\n");
	assert(cow_ipc_load_config(NULL, path));
	assert(launches == 0);
	expected_command = "startup";
	expected_value	 = "startup";
	cow_exec_run_deferred();
	assert(launches == 1);
	cow_exec_run_deferred();
	assert(launches == 1);

	write_config(path, "exec reload\ndefine ready reload\n");
	expected_command = "reload";
	expected_value	 = "reload";
	assert(run("quit -r"));
	assert(launches == 2);
	assert(run("quit -r"));
	assert(launches == 3);
	cow_exec_run_deferred();
	assert(launches == 3);

	/* A failed reload must discard commands queued by its defaults layer.
	 * Seed that queue directly to avoid using installed system defaults.
	 */
	cow_ipc.startup_mode = true;
	assert(run("exec stale"));
	cow_ipc.startup_mode = false;
	assert(unlink(path) == 0);
	assert(!run("quit -r"));
	assert(launches == 3);
	write_config(path, "exec recovered\ndefine ready recovered\n");
	expected_command = "recovered";
	expected_value	 = "recovered";
	assert(run("quit -r"));
	assert(launches == 4);
	cow_exec_run_deferred();
	assert(launches == 4);

	expected_command = "interactive";
	assert(run("exec interactive"));
	assert(launches == 5);
	assert(unlink(path) == 0);
	cow_menu_destroy_all();
	cow_config_destroy(cow_config);
	xfree(cow_ipc.config_path);
	return 0;
}
