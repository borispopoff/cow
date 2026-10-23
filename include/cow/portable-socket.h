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

#ifndef COW_PORTABLE_SOCKET_H
#define COW_PORTABLE_SOCKET_H

#include "build_config.h"
#include <sys/socket.h>

#if COW_PORTABLE_IO
#ifndef SOCK_NONBLOCK
#define SOCK_NONBLOCK 00004000
#endif
#ifndef SOCK_CLOEXEC
#define SOCK_CLOEXEC 0x80000
#endif

/* Flag setup uses fcntl(), so creation is not atomic with concurrent exec. */
int cow_socket_compat(int, int, int);
int cow_socketpair_compat(int, int, int, int *);
int cow_accept4_compat(int, struct sockaddr *, socklen_t *, int);

#define socket(domain, type, protocol) cow_socket_compat(domain, type, protocol)
#define socketpair(domain, type, protocol, pair) \
    cow_socketpair_compat(domain, type, protocol, pair)
#define accept4(listener, address, length, flags) \
    cow_accept4_compat(listener, address, length, flags)
#endif
#endif
