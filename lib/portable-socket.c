/*
 * Copyright (c) 2026 Thomas Adam <thomas@xteddy.org>
 *
 * Permission to use, copy, modify, and distribute this software for any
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

/* Socket flag emulation, following got-portable's portable-socket.c. */
#include "cow/portable-socket.h"

#if COW_PORTABLE_IO
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

/* Call libc rather than the compatibility macros below. */
#undef socket
#undef socketpair
#undef accept4

static int
socket_flags(int fd, int flags)
{
	int value;

	if (flags & SOCK_CLOEXEC) {
		value = fcntl(fd, F_GETFD);
		if (value == -1 || fcntl(fd, F_SETFD, value | FD_CLOEXEC) == -1)
			return -1;
	}
	if (flags & SOCK_NONBLOCK) {
		value = fcntl(fd, F_GETFL);
		if (value == -1 || fcntl(fd, F_SETFL, value | O_NONBLOCK) == -1)
			return -1;
	}
	return 0;
}

static int
prepare_socket(int fd, int flags)
{
	if (fd != -1 && socket_flags(fd, flags) == -1) {
		int saved_errno = errno;
		close(fd);
		errno = saved_errno;
		return -1;
	}
	return fd;
}

int
cow_socket_compat(int domain, int type, int protocol)
{
	int flags = type & (SOCK_NONBLOCK | SOCK_CLOEXEC);
	return prepare_socket(socket(domain, type & ~flags, protocol), flags);
}

int
cow_socketpair_compat(int domain, int type, int protocol, int pair[2])
{
	int flags = type & (SOCK_NONBLOCK | SOCK_CLOEXEC);
	if (socketpair(domain, type & ~flags, protocol, pair) == -1)
		return -1;
	if (socket_flags(pair[0], flags) == -1 || socket_flags(pair[1], flags) == -1) {
		int saved_errno = errno;
		close(pair[0]);
		close(pair[1]);
		errno = saved_errno;
		return -1;
	}
	return 0;
}

int
cow_accept4_compat(int listener, struct sockaddr *address, socklen_t *length,
    int flags)
{
	if (flags & ~(SOCK_NONBLOCK | SOCK_CLOEXEC)) {
		errno = EINVAL;
		return -1;
	}
	/* Darwin accept() inherits O_NONBLOCK; accept4() only uses its flags. */
	int fd = accept(listener, address, length);
	if (fd != -1 && !(flags & SOCK_NONBLOCK)) {
		int value = fcntl(fd, F_GETFL);
		if (value == -1 || fcntl(fd, F_SETFL, value & ~O_NONBLOCK) == -1) {
			int saved_errno = errno;
			close(fd);
			errno = saved_errno;
			return -1;
		}
	}
	return prepare_socket(fd, flags);
}
#endif
