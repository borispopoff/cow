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
#include <stdint.h>
#if defined(__APPLE__)
#include <stdlib.h>
#include <time.h>
#include <sys/resource.h>
#include <sys/socket.h>
#endif
#include <stdio.h>
#include <unistd.h>

#include "proc.h"

int
main(void)
{
#if defined(__linux__)
	char stat[] = "123 (a process name with spaces) S 1 2 3 4 5 6 7 8 9 10 "
	    "20 30 0 0 0";
	uint64_t cpu_us = 0;
	if (!cowdiag_proc_parse_stat(stat, 100, &cpu_us) || cpu_us != 500000) {
		fprintf(stderr, "failed to parse spaced process name\n");
		return 1;
	}
	char invalid[] = "123 malformed";
	if (cowdiag_proc_parse_stat(invalid, 100, &cpu_us)) {
		fprintf(stderr, "accepted malformed stat record\n");
		return 1;
	}
#endif
#if defined(__linux__) || defined(__FreeBSD__) || defined(__OpenBSD__) || \
    defined(__NetBSD__) || defined(__APPLE__)
#if defined(__APPLE__)
	clock_t until = clock() + CLOCKS_PER_SEC / 20;
	while (clock() < until) {}
#endif
	struct cowdiag_proc self;
	if (!cowdiag_proc_read(getpid(), &self) || self.rss_bytes == 0) {
		fprintf(stderr, "failed to sample current process\n");
		return 1;
	}
#endif
#if defined(__APPLE__)
	struct rusage reference;
	if (getrusage(RUSAGE_SELF, &reference) != 0)
		return 1;
	uint64_t expected = (uint64_t)reference.ru_utime.tv_sec * 1000000 +
	    reference.ru_utime.tv_usec + (uint64_t)reference.ru_stime.tv_sec * 1000000 +
	    reference.ru_stime.tv_usec;
	if (self.cpu_us > expected + 10000 || expected > self.cpu_us + 10000) {
		fprintf(stderr, "CPU sample is not in microseconds\n");
		return 1;
	}
	if (cowdiag_proc_read(-1, &self) || cowdiag_proc_read(0, &self))
		return 1;
	int pair[2];
	if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair) != 0)
		return 1;
	char fd[32];
	snprintf(fd, sizeof(fd), "%d", pair[1]);
	if (setenv("WAYLAND_SOCKET", fd, 1) != 0 || cowdiag_river_pid() != getpid()) {
		fprintf(stderr, "failed to identify compositor peer\n");
		return 1;
	}
	close(pair[0]); /* libwayland owns and closes pair[1]. */
#endif
	return 0;
}
