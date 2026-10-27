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
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <event2/event.h>
#include "cow/attrs.h"
#include "script.h"
#define PROG "cowbuttons"

static void
script_schedule(struct button_script *c, int seconds)
{
	struct timeval tv = { .tv_sec = seconds };

	if (c->timer != NULL)
		event_add(c->timer, &tv);
}

static void
script_read_output(struct button_script *c)
{
	char buf[512];
	ssize_t n;

	while ((n = read(c->fd, buf, sizeof(buf))) > 0) {
		for (ssize_t i = 0; i < n; i++) {
			unsigned char ch = (unsigned char)buf[i];

			if (c->output_done)
				continue;
			if (ch == '\n' &&
			    ++c->lines_read >= c->lines) {
				c->output_done = true;
				continue;
			}
			if (ch == '\r' || ch == '\0')
				continue;
			if (c->output_len + 1 <
			    sizeof(c->output)) {
				c->output[c->output_len++] = (char)ch;
				c->output[c->output_len] = '\0';
			}
		}
	}
	if (n == 0 && c->read_event != NULL)
		event_del(c->read_event);
}

static void
script_read_cb(__unused evutil_socket_t fd, __unused short events, void *data)
{
	script_read_output(data);
}

static void
script_timer_cb(__unused evutil_socket_t fd, __unused short events, void *data)
{
	struct button_script *c = data;
	int pipefd[2];
	pid_t pid;

	if (c->pid > 0)
		return;
	if (pipe(pipefd) < 0) {
		fprintf(stderr, "%s: script: pipe: %s\n", PROG,
		    strerror(errno));
		script_schedule(c, c->interval);
		return;
	}
	pid = fork();
	if (pid < 0) {
		fprintf(stderr, "%s: script: fork: %s\n", PROG,
		    strerror(errno));
		close(pipefd[0]);
		close(pipefd[1]);
		script_schedule(c, c->interval);
		return;
	}
	if (pid == 0) {
		close(pipefd[0]);
		setpgid(0, 0);
		if (dup2(pipefd[1], STDOUT_FILENO) < 0)
			_exit(127);
		close(pipefd[1]);
		execl("/bin/sh", "sh", "-c", c->command, (char *)NULL);
		_exit(127);
	}

	close(pipefd[1]);
	setpgid(pid, pid);
	fcntl(pipefd[0], F_SETFL, O_NONBLOCK);
	c->pid = pid;
	c->fd = pipefd[0];
	c->output[0] = '\0';
	c->output_len = 0;
	c->lines_read = 0;
	c->output_done = false;
	c->read_event = event_new(c->base, c->fd,
	    EV_READ | EV_PERSIST, script_read_cb, c);
	if (c->read_event == NULL ||
	    event_add(c->read_event, NULL) < 0) {
		fprintf(stderr, "%s: script: cannot monitor output: %s\n", PROG,
		    c->command);
		if (c->read_event != NULL) {
			event_free(c->read_event);
			c->read_event = NULL;
		}
		close(c->fd);
		c->fd = -1;
	}
}

static void
script_finish(struct button_script *c, int status)
{
	if (c->fd >= 0)
		script_read_output(c);
	if (c->read_event != NULL) {
		event_free(c->read_event);
		c->read_event = NULL;
	}
	if (c->fd >= 0) {
		close(c->fd);
		c->fd = -1;
	}
	c->pid = -1;

	if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
		c->result(c->output, c->data);
	} else if (WIFEXITED(status)) {
		fprintf(stderr, "%s: script exited with status %d: %s\n", PROG,
		    WEXITSTATUS(status), c->command);
	} else if (WIFSIGNALED(status)) {
		fprintf(stderr, "%s: script terminated by signal %d: %s\n",
		    PROG, WTERMSIG(status), c->command);
	}
	script_schedule(c, c->interval);
}

bool
button_script_start(struct button_script *c, struct event_base *base,
    const char *command, int interval, int lines,
    void (*result)(const char *, void *), void *data)
{
	c->base = base;
	c->command = command;
	c->interval = interval;
	c->lines = lines;
	c->result = result;
	c->data = data;
	c->pid = c->fd = -1;
	c->timer = evtimer_new(base, script_timer_cb, c);
	struct timeval now = { 0 };
	return c->timer != NULL && event_add(c->timer, &now) == 0;
}

void
button_script_reap(struct button_script *c)
{
	int status;
	if (c->pid > 0 && waitpid(c->pid, &status, WNOHANG) == c->pid)
		script_finish(c, status);
}

void
button_script_stop(struct button_script *c)
{
	if (c->timer != NULL) event_free(c->timer);
	if (c->read_event != NULL) event_free(c->read_event);
	if (c->fd >= 0) close(c->fd);
	if (c->pid > 0) {
		kill(-c->pid, SIGTERM);
		waitpid(c->pid, NULL, WNOHANG);
	}
	c->timer = c->read_event = NULL;
	c->pid = c->fd = -1;
}
