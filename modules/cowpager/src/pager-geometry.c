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

/*
 *     +---------------------------------------+
 *     | Desk 0    | Desk 1    | Desk 2    |...|  <- desk label band
 *     +---------------------------------------+
 *     | HDMI |DP-1| HDMI |DP-1| HDMI |DP-1|...|  <- monitor label band
 *     +---------------------------------------+
 *     |      |    |      |    |      |    |...|
 *     |      |    |      |    |      |    |...|  <- page grids (one
 *     |      |    |      |    |      |    |...|     per desk x monitor)
 *     +---------------------------------------+
 *
 * The monitor label band is only drawn when desktop_configuration is
 * "per-output" or "shared", since in "global" mode each desk has only
 * one shared view across all monitors.
 */

#include <math.h>
#include <stdint.h>
#include "pager-geometry.h"

int
output_in_canvas(const canvas_t *cv, const pout_t *out)
{
	if (cv->tracked_output != NULL && out != cv->tracked_output)
		return 0;
	return out != NULL;
}

/*
 * Convert an output-local virtual-desktop coordinate to the combined
 * output canvas. Each virtual page repeats the complete output layout;
 * coordinates within a page retain their owning output's offset.
 */
static double
canvas_page_axis(int position, int output_size, int canvas_size,
    double output_offset)
{
	if (output_size < 1)
		output_size = 1;
	double page = floor((double)position / output_size);
	double local = position - page * output_size;
	return page * canvas_size + output_offset + local;
}

double
canvas_page_x(const canvas_t *cv, const pout_t *out, int vx)
{
	return canvas_page_axis(vx, out->output_w, cv->w,
	    (double)out->x - cv->x);
}

double
canvas_page_y(const canvas_t *cv, const pout_t *out, int vy)
{
	return canvas_page_axis(vy, out->output_h, cv->h,
	    (double)out->y - cv->y);
}

/* Shared by painting and picking, including clipping at the desk edge. */
bool
pager_window_rect(const canvas_t *cv, const pout_t *out,
    const struct cow_module_window_state *w, int cols, int rows,
    double x, double y, double width, double height, struct pager_rect *rect)
{
	if (!output_in_canvas(cv, out) || cv->w <= 0 || cv->h <= 0 ||
	    cols <= 0 || rows <= 0 || width <= 0 || height <= 0)
		return false;
	int ow = out->output_w > 0 ? out->output_w : 1;
	int oh = out->output_h > 0 ? out->output_h : 1;
	int vx = w->iconified ? w->icon_vx : w->vx;
	int vy = w->iconified ? w->icon_vy : w->vy;
	int ww = w->iconified ? w->icon_w : w->w;
	int wh = w->iconified ? w->icon_w : w->h;
	if (vx < 0 || vx >= (int64_t)cols * ow ||
	    vy < 0 || vy >= (int64_t)rows * oh)
		return false;
	double cw = width / cols, ch = height / rows;
	rect->x = x + canvas_page_x(cv, out, vx) / cv->w * cw;
	rect->y = y + canvas_page_y(cv, out, vy) / cv->h * ch;
	rect->w = fmax(3, (double)ww / ow * (cw * out->output_w / cv->w));
	rect->h = fmax(3, (double)wh / oh * (ch * out->output_h / cv->h));
	rect->w = fmin(rect->w, x + width - rect->x);
	rect->h = fmin(rect->h, y + height - rect->y);
	return rect->w > 0 && rect->h > 0;
}
