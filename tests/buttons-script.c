#undef NDEBUG
#include <assert.h>
#include <string.h>
#include <unistd.h>
#include <event2/event.h>
#include "../modules/cowbuttons/src/script.h"

static int replies;
static void
received(const char *text, void *data)
{
	assert(strcmp(text, data) == 0);
	replies++;
}

int
main(void)
{
	struct event_base *base = event_base_new();
	assert(base);
	struct button_script script = { .fd = -1, .pid = -1 };
	assert(button_script_start(&script, base,
	    "printf 'one\\r\\ntwo\\nignored\\n'", 60, 2, received, "one\ntwo"));
	for (int i = 0; i < 200 && !replies; i++) {
		event_base_loop(base, EVLOOP_NONBLOCK);
		button_script_reap(&script);
		usleep(10000);
	}
	assert(replies == 1 && script.pid == -1 && script.fd == -1);
	button_script_stop(&script);
	assert(button_script_start(&script, base,
	    "printf 'failed'; exit 7", 60, 1, received, "failed"));
	event_base_loop(base, EVLOOP_NONBLOCK);
	for (int i = 0; i < 200 && script.pid > 0; i++) {
		usleep(10000);
		event_base_loop(base, EVLOOP_NONBLOCK);
		button_script_reap(&script);
	}
	assert(replies == 1 && script.pid == -1);
	button_script_stop(&script);
	button_script_stop(&script);
	event_base_free(base);
	return 0;
}
