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
#include "cow/shm.h"
#include "cow/memory.h"
#include "cow/wm.h"

struct cow_shm_buffer *
cow_shm_buffer_create(int width, int height)
{
	struct cow_shm_buffer *buf = xcalloc(1, sizeof(*buf));
	if (!cow_shm_buffer_init(buf, cow_wm.shm, "cow-shm", width, height)) {
		xfree(buf);
		return NULL;
	}
	return buf;
}

void
cow_shm_buffer_destroy(struct cow_shm_buffer *buf)
{
	if (buf == NULL)
		return;
	cow_shm_buffer_fini(buf);
	xfree(buf);
}
