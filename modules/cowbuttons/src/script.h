#ifndef BUTTONS_SCRIPT_H
#define BUTTONS_SCRIPT_H
#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>
struct event;
struct event_base;

/* One owner for a script's timer, child and output pipe. */
struct button_script {
	struct event_base *base;
	const char *command;
	int interval, lines, lines_read;
	pid_t pid;
	int fd;
	char output[256];
	size_t output_len;
	bool output_done;
	struct event *timer, *read_event;
	void (*result)(const char *, void *);
	void *data;
};
bool button_script_start(struct button_script *, struct event_base *,
    const char *, int, int, void (*)(const char *, void *), void *);
void button_script_reap(struct button_script *);
void button_script_stop(struct button_script *);
#endif
