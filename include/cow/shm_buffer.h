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
#if !defined(COW_SHM_BUFFER_H)
#define COW_SHM_BUFFER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <wayland-client.h>

struct cow_shm_buffer {
	struct wl_buffer *buffer;
	uint32_t         *data;
	size_t            size;
	int               width;
	int               height;
	int               stride;
	bool              busy;
	/* Optional notification after the compositor releases mutable pixels.
	 * The callback may destroy the buffer; the listener does not reuse it.
	 */
	void (*released)(struct cow_shm_buffer *, void *);
	void *release_data;
};

bool cow_shm_buffer_init(struct cow_shm_buffer *,
    struct wl_shm *, const char *, int, int);
void cow_shm_buffer_fini(struct cow_shm_buffer *);
struct cow_shm_buffer *cow_shm_buffer_next(
    struct cow_shm_buffer *, size_t, struct wl_shm *, const char *,
    int, int);
void cow_shm_buffers_fini(struct cow_shm_buffer *, size_t);

/* Mark mutable pixels busy and attach/damage them. The caller commits after
 * applying its protocol-specific synchronization and surface state.
 */
void cow_shm_buffer_attach(struct cow_shm_buffer *, struct wl_surface *);

#endif /* COW_SHM_BUFFER_H */
