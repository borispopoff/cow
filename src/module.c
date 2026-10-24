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
#include "cow/module.h"
#include "cow/util.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <time.h>
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static int64_t
now_ms(void)
{
	struct timespec now;
	if (clock_gettime(CLOCK_MONOTONIC, &now) < 0)
		return -1;
	return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static bool
wait_ready(int fd, short events, int64_t deadline)
{
	for (;;) {
		int64_t now = now_ms();
		if (now < 0)
			return false;
		if (now >= deadline) {
			errno = ETIMEDOUT;
			return false;
		}
		struct pollfd pollfd = { .fd = fd, .events = events };
		int	      n	     = poll(&pollfd, 1, (int)(deadline - now));
		if (n > 0) {
			if (pollfd.revents & POLLNVAL) {
				errno = EBADF;
				return false;
			}
			return true; /* Let I/O report EOF or the socket error.
				      */
		}
		if (n < 0 && errno != EINTR)
			return false;
	}
}

static bool
send_bytes(int fd, const char *buf, size_t len, int64_t deadline)
{
	while (len) {
		if (!wait_ready(fd, POLLOUT, deadline))
			return false;
		int flags = MSG_DONTWAIT;
#ifdef MSG_NOSIGNAL
		flags |= MSG_NOSIGNAL;
#endif
		ssize_t n = send(fd, buf, len, flags);
		if (n < 0) {
			if (errno == EINTR || errno == EAGAIN ||
			    errno == EWOULDBLOCK)
				continue;
			return false;
		}
		if (n == 0) {
			errno = EPIPE;
			return false;
		}
		buf += n;
		len -= (size_t)n;
	}
	return true;
}

static bool
send_identity(int fd, const char *prog, int64_t deadline)
{
	if (prog == NULL || *prog == '\0' ||
	    strlen(prog) > COW_MODULE_CLIENT_NAME_MAX ||
	    strpbrk(prog, "\r\n")) {
		errno = EINVAL;
		return false;
	}
	char hello[sizeof(COW_MODULE_HELLO) + COW_MODULE_CLIENT_NAME_MAX + 1];
	int  len = snprintf(hello, sizeof(hello), "%s%s\n", COW_MODULE_HELLO,
	     prog);
	return len > 0 && (size_t)len < sizeof(hello) &&
	    send_bytes(fd, hello, (size_t)len, deadline);
}

bool
cow_module_cmd_path(char *buf, size_t bufsz, const char *prog)
{
	const char *override = getenv("COW_IPC_SOCKET");

	if (override != NULL) {
		if (snprintf(buf, bufsz, "%s", override) >= (int)bufsz) {
			fprintf(stderr, "%s: socket path too long: %s\n", prog,
			    override);
			return false;
		}
		return true;
	}
	return cow_runtime_socket_path(buf, bufsz, prog, "cmd");
}

bool
cow_module_status_path(char *buf, size_t bufsz, const char *prog)
{
	const char *override = getenv("COW_STATUS_SOCKET");

	if (override != NULL) {
		if (snprintf(buf, bufsz, "%s", override) >= (int)bufsz) {
			fprintf(stderr, "%s: socket path too long: %s\n", prog,
			    override);
			return false;
		}
		return true;
	}
	return cow_runtime_socket_path(buf, bufsz, prog, "status");
}

static int
connect_path(const char *prog, const char *path, bool quiet_connect,
    int64_t deadline)
{
	int fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd < 0) {
		fprintf(stderr, "%s: socket: %s\n", prog, strerror(errno));
		return -1;
	}

	struct sockaddr_un addr = { .sun_family = AF_UNIX };
	if (strlen(path) >= sizeof(addr.sun_path)) {
		fprintf(stderr, "%s: socket path too long: %s\n", prog, path);
		close(fd);
		return -1;
	}
	strncpy(addr.sun_path, path, sizeof(addr.sun_path) - 1);

	int flags = fcntl(fd, F_GETFL);
	if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0 ||
	    fcntl(fd, F_SETFD, FD_CLOEXEC) < 0)
		goto fail;
#ifdef SO_NOSIGPIPE
	int one = 1;
	if (setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one)) < 0)
		goto fail;
#endif
	if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
		/* Unix sockets can return EAGAIN for a full listen queue. Do
		 * not retry an operation whose connection state is uncertain.
		 */
		if (errno != EINPROGRESS || !wait_ready(fd, POLLOUT, deadline))
			goto fail;
		int	  error = 0;
		socklen_t size	= sizeof(error);
		if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &size) < 0)
			goto fail;
		if (error) {
			errno = error;
			goto fail;
		}
	}
	if (!send_identity(fd, prog, deadline) || fcntl(fd, F_SETFL, flags) < 0)
		goto fail;
	return fd;
fail: {
	int error = errno;
	if (!quiet_connect)
		fprintf(stderr, "%s: cannot connect to %s: %s\n", prog, path,
		    strerror(error));
	close(fd);
	errno = error;
	return -1;
}
}

int
cow_module_connect_path(const char *prog, const char *path)
{
	return connect_path(prog, path, false,
	    now_ms() + COW_MODULE_TIMEOUT_MS);
}

int
cow_module_cmd_connect(const char *prog)
{
	char path[COW_MODULE_SOCKET_PATH_MAX];

	if (!cow_module_cmd_path(path, sizeof(path), prog))
		return -1;
	return cow_module_connect_path(prog, path);
}

int
cow_module_cmd_connect_quiet(const char *prog)
{
	char path[COW_MODULE_SOCKET_PATH_MAX];

	if (!cow_module_cmd_path(path, sizeof(path), prog))
		return -1;
	return connect_path(prog, path, true, now_ms() + COW_MODULE_TIMEOUT_MS);
}

int
cow_module_status_connect_quiet(const char *prog)
{
	char path[COW_MODULE_SOCKET_PATH_MAX];

	if (!cow_module_status_path(path, sizeof(path), prog))
		return -1;
	return connect_path(prog, path, true, now_ms() + COW_MODULE_TIMEOUT_MS);
}

int
cow_module_status_connect(const char *prog, int retries, unsigned int delay)
{
	char path[COW_MODULE_SOCKET_PATH_MAX];

	if (!cow_module_status_path(path, sizeof(path), prog))
		return -1;
	if (retries < 1)
		retries = 1;

	for (int i = 0; i < retries; i++) {
		int fd = connect_path(prog, path, true,
		    now_ms() + COW_MODULE_TIMEOUT_MS);
		if (fd >= 0)
			return fd;
		if (i + 1 < retries)
			sleep(delay);
	}

	fprintf(stderr, "%s: cannot connect to %s\n", prog, path);
	return -1;
}

static bool
send_command(int fd, const char *cmd, bool append_newline, int64_t deadline)
{
	return send_bytes(fd, cmd, strlen(cmd), deadline) &&
	    (!append_newline || send_bytes(fd, "\n", 1, deadline));
}

bool
cow_module_cmd_send(int fd, const char *cmd, bool append_newline)
{
	return send_command(fd, cmd, append_newline,
	    now_ms() + COW_MODULE_TIMEOUT_MS);
}

static char *
read_response(int fd, size_t initial_cap, bool stop_at_newline,
    int64_t deadline)
{
	size_t cap = initial_cap ? initial_cap : COW_MODULE_ACK_BUFFER_SIZE;
	if (cap < 2)
		cap = 2;
	if (cap > COW_MODULE_RESPONSE_MAX + 1)
		cap = COW_MODULE_RESPONSE_MAX + 1;
	size_t len = 0;
	char  *buf = malloc(cap);
	if (!buf)
		return NULL;
	for (;;) {
		if (len + 1 == cap) {
			if (cap == COW_MODULE_RESPONSE_MAX + 1) {
				errno = EMSGSIZE;
				goto fail;
			}
			size_t next = cap * 2;
			if (next > COW_MODULE_RESPONSE_MAX + 1)
				next = COW_MODULE_RESPONSE_MAX + 1;
			char *grown = realloc(buf, next);
			if (!grown)
				goto fail;
			buf = grown;
			cap = next;
		}
		if (!wait_ready(fd, POLLIN, deadline))
			goto fail;
		ssize_t n = recv(fd, buf + len, cap - len - 1, MSG_DONTWAIT);
		if (n < 0) {
			if (errno == EINTR || errno == EAGAIN ||
			    errno == EWOULDBLOCK)
				continue;
			goto fail;
		}
		if (n == 0) {
			if (len && !stop_at_newline)
				break;
			errno = EPROTO;
			goto fail;
		}
		char *newline = memchr(buf + len, '\n', (size_t)n);
		len += (size_t)n;
		if (stop_at_newline && newline) {
			len = (size_t)(newline - buf) + 1;
			break;
		}
	}
	buf[len] = '\0';
	return buf;
fail: {
	int error = errno;
	free(buf);
	errno = error;
	return NULL;
}
}

char *
cow_module_read_response(int fd, size_t initial_cap, bool stop_at_newline)
{
	return read_response(fd, initial_cap, stop_at_newline,
	    now_ms() + COW_MODULE_TIMEOUT_MS);
}

char *
cow_module_cmd_request(const char *prog, const char *cmd, bool append_newline)
{
	char path[COW_MODULE_SOCKET_PATH_MAX];
	if (!cow_module_cmd_path(path, sizeof(path), prog))
		return NULL;
	int64_t deadline = now_ms() + COW_MODULE_TIMEOUT_MS;
	int	fd	 = connect_path(prog, path, false, deadline);
	if (fd < 0)
		return NULL;
	char *response = NULL;
	if (send_command(fd, cmd, append_newline, deadline))
		response = read_response(fd, COW_MODULE_RESPONSE_INITIAL, true,
		    deadline);
	int error = errno;
	close(fd);
	errno = error;
	return response;
}

bool
cow_module_cmd_execute(const char *prog, const char *cmd, bool append_newline)
{
	char *response = cow_module_cmd_request(prog, cmd, append_newline);
	if (!response)
		return false;
	cJSON *root = cJSON_ParseWithOpts(response, NULL, true);
	bool   ok   = cJSON_IsObject(root) &&
	    cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "ok"));
	cJSON_Delete(root);
	free(response);
	return ok;
}
