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

#include <stdio.h>
#include <stdlib.h>

#include "../src/pointer_op.c"

#define CHECK(expr)                                                        \
	do {                                                               \
		if (!(expr)) {                                             \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, \
			    #expr);                                        \
			abort();                                           \
		}                                                          \
	} while (0)

int
main(void)
{
	cow_config	      = cow_config_create();
	cow_config->page_cols = 3;
	cow_config->page_rows = 3;
	wl_list_init(&cow_wm.outputs);
	struct cow_desk	  desk	 = { 0 };
	struct cow_output output = {
		.x	      = -1000,
		.y	      = 200,
		.width	      = 1000,
		.height	      = 800,
		.current_desk = &desk,
	};
	wl_list_insert(&cow_wm.outputs, &output.wm_link);
	struct cow_view view = {
		.output		= &output,
		.desk		= &desk,
		.x		= -600,
		.y		= 500,
		.content_width	= 200,
		.content_height = 100,
	};
	cow_view_cfg_init_from_global(&view.cfg);
	int fw, fh, cx, cy;
	pointer_op_frame_geometry(&view, &fw, &fh, &cx, &cy);

	void (*clamps[])(const struct cow_view *, const struct cow_output *,
	    int *, int *) = { clamp_drag_to_output, clamp_drag_to_all_outputs };
	const int offsets[][2] = {
		{ 0,    0    },
		{ 1,    1    },
		{ 250,  150  },
		{ 1000, 800  },
		{ 1999, 1599 },
		{ 2000, 1600 },
	};
	for (size_t c = 0; c < sizeof clamps / sizeof clamps[0]; c++) {
		for (size_t i = 0; i < sizeof offsets / sizeof offsets[0];
		    i++) {
			desk.page_vx = offsets[i][0];
			desk.page_vy = offsets[i][1];
			int x	     = output.x - 50 + cx;
			int y	     = output.y - 50 + cy;
			clamps[c](&view, &output, &x, &y);
			CHECK(x == output.x + cx - (desk.page_vx > 0 ? 50 : 0));
			CHECK(y == output.y + cy - (desk.page_vy > 0 ? 50 : 0));

			x = output.x + output.width - fw + cx + 50;
			y = output.y + output.height - fh + cy + 50;
			clamps[c](&view, &output, &x, &y);
			CHECK(x ==
			    output.x + output.width - fw + cx +
				(desk.page_vx < 2000 ? 50 : 0));
			CHECK(y ==
			    output.y + output.height - fh + cy +
				(desk.page_vy < 1600 ? 50 : 0));
		}
	}

	/* A single-page desktop still clamps all four viewport edges. */
	cow_config->page_cols = cow_config->page_rows = 1;
	desk.page_vx = desk.page_vy = 0;
	for (size_t c = 0; c < sizeof clamps / sizeof clamps[0]; c++) {
		int x = output.x - 50, y = output.y - 50;
		clamps[c](&view, &output, &x, &y);
		CHECK(x == output.x + cx && y == output.y + cy);
		x = output.x + output.width;
		y = output.y + output.height;
		clamps[c](&view, &output, &x, &y);
		CHECK(x == output.x + output.width - fw + cx);
		CHECK(y == output.y + output.height - fh + cy);
	}

	/* All-output clamping permits crossing a monitor seam, but still
	 * stops at the outside edge when no desktop space remains.
	 */
	struct cow_output neighbour = {
		.x	= 0,
		.y	= 200,
		.width	= 700,
		.height = 800,
	};
	wl_list_insert(&cow_wm.outputs, &neighbour.wm_link);
	int x = 50, y = view.y;
	clamp_drag_to_output(&view, &output, &x, &y);
	CHECK(x == -fw + cx);
	x = 50;
	clamp_drag_to_all_outputs(&view, &output, &x, &y);
	CHECK(x == 50);
	x = 750;
	clamp_drag_to_all_outputs(&view, &output, &x, &y);
	CHECK(x == 700 - fw + cx);
	wl_list_remove(&neighbour.wm_link);
	wl_list_remove(&output.wm_link);
	cow_view_cfg_fini(&view.cfg);
	cow_config_destroy(cow_config);
	cow_config = NULL;
	return 0;
}
