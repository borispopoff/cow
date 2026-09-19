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
#if !defined(COW_EDGELOCK_H)
#define COW_EDGELOCK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum cow_edgelock_edge {
	COW_EDGELOCK_TOP    = 0,
	COW_EDGELOCK_BOTTOM = 1,
	COW_EDGELOCK_LEFT   = 2,
	COW_EDGELOCK_RIGHT  = 3,
};


struct cow_view;
struct cow_output;

void edgelock_release(struct cow_view *);
void edgelock_register(int, struct cow_view *);
void edgelock_reset(void);
void edgelock_fire_event(struct cow_view *);
void edgelock_frame_tick(void);

void edgelock_frames_update_output(struct cow_output *);
void edgelock_frames_destroy_output(struct cow_output *);
void edgelock_frames_destroy_all(void);
#endif

