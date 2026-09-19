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

#include "cow/edgelock.h"
#include "cow/log.h"
#include "cow/memory.h"
#include "cow/output.h"
#include "cow/pointer_op.h"
#include "cow/rule.h"
#include "cow/shm.h"
#include "cow/util.h"
#include "cow/view.h"
#include "cow/wm.h"

#include "wlr-layer-shell-unstable-v1-client-protocol.h"

/* This segment based on the patterns for "output edge fade in to hint
 * something's about to fire" in pan_frames.c */

/* Thickness of each edgelock indicator frame surface in pixels. */
#define EDGELOCK_FRAME_SIZE 8

/* Colours.  The edge starts blue and snaps to yellow at "event armed" */
#define EDGELOCK_COL_CLEAR 0x00000000u
#define EDGELOCK_COL_COLOUR 0x88C0C030u

/* Pre-multiplied ARGB blue/yellow shades for fill levels 1..5. */
static const uint32_t edgelock_col_fill[5] = {
	0x1C001030u, 
	0x38003060u, 
	0x54003590u, 
	0x700050A0u, 
	0x88C0C030u, /* (matches EDGELOCK_COL_COLOUR) */
};

struct edgelock_frame_ctx {
	struct cow_output *output;
	int		   edge;
};

/* zwlr_layer_surface configure callback */
static void
edgelock_layer_surface_configure(void *data, struct zwlr_layer_surface_v1 *lsurf,
    uint32_t serial, uint32_t w, uint32_t h)
{
	(void)w;
	(void)h;
	zwlr_layer_surface_v1_ack_configure(lsurf, serial);

	/* First configure: attach the transparent buffer now that the
	 * compositor has acked the surface. */
	struct edgelock_frame_ctx *ctx = data;
	if (ctx == NULL)
		return;
	struct cow_output *output = ctx->output;
	int		   edge	  = ctx->edge;
	if (output->edgelock_surf[edge] == NULL)
		return;
	struct cow_shm_buffer *buf = output->edgelock_buf_clear[edge];
	if (buf == NULL)
		return;
	wl_surface_attach(output->edgelock_surf[edge], buf->buffer, 0, 0);
	wl_surface_damage_buffer(output->edgelock_surf[edge], 0, 0, buf->width,
	    buf->height);
	wl_surface_commit(output->edgelock_surf[edge]);
}

static void
edgelock_layer_surface_closed(void *data, struct zwlr_layer_surface_v1 *lsurf)
{
	(void)data;
	(void)lsurf;
}

static const struct zwlr_layer_surface_v1_listener edgelock_layer_surface_listener = {
	.configure = edgelock_layer_surface_configure,
	.closed	   = edgelock_layer_surface_closed,
};

static struct cow_shm_buffer *
edgelock_make_solid_buffer(int w, int h, uint32_t colour)
{
	struct cow_shm_buffer *buf = cow_shm_buffer_create(w, h);
	if (!buf)
		return NULL;

	uint32_t *px	 = (uint32_t *)buf->data;
	int	  stride = buf->stride / 4;

	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++)
			px[y * stride + x] = colour;
	return buf;
}

/* level: 0 = clear, 1..5 = fill 1/5..5/5. */
static void
edgelock_frame_set_level(struct cow_output *output, int edge, int level)
{
	if (output->edgelock_surf[edge] == NULL)
		return;
	if (level < 0)
		level = 0;
	if (level > 5)
		level = 5;
	if (output->edgelock_fill_level[edge] == level)
		return;
	output->edgelock_fill_level[edge] = level;

	struct cow_shm_buffer *buf;
	if (level == 0)
		buf = output->edgelock_buf_clear[edge];
	else
		buf = output->edgelock_buf_fill[edge][level - 1];
	if (!buf)
		return;

	wl_surface_attach(output->edgelock_surf[edge], buf->buffer, 0, 0);
	wl_surface_damage_buffer(output->edgelock_surf[edge], 0, 0, buf->width,
	    buf->height);
	wl_surface_commit(output->edgelock_surf[edge]);
}

static void
edgelock_frame_destroy(struct cow_output *output, int edge)
{
	if (output->edgelock_lsurf[edge] != NULL) {
		zwlr_layer_surface_v1_destroy(output->edgelock_lsurf[edge]);
		output->edgelock_lsurf[edge] = NULL;
	}
	if (output->edgelock_surf[edge] != NULL) {
		wl_surface_destroy(output->edgelock_surf[edge]);
		output->edgelock_surf[edge] = NULL;
	}

	cow_shm_buffer_destroy(output->edgelock_buf_clear[edge]);
	output->edgelock_buf_clear[edge] = NULL;

	cow_shm_buffer_destroy(output->edgelock_buf_colour[edge]);
	output->edgelock_buf_colour[edge] = NULL;

	for (int i = 0; i < 5; i++) {
		cow_shm_buffer_destroy(output->edgelock_buf_fill[edge][i]);
		output->edgelock_buf_fill[edge][i] = NULL;
	}
	output->edgelock_fill_level[edge] = 0;

	xfree(output->edgelock_ctx[edge]);

	output->edgelock_ctx[edge]	  = NULL;
}

void
edgelock_frames_destroy_output(struct cow_output *output)
{
	for (int e = 0; e < 4; e++)
		edgelock_frame_destroy(output, e);
}

void
edgelock_frames_destroy_all(void)
{
	struct cow_output *output;
	wl_list_for_each(output, &cow_wm.outputs, wm_link)
	    edgelock_frames_destroy_output(output);
}


static void
edgelock_frame_create(struct cow_output *output, int edge)
{
	if (!cow_wm.wl_layer_shell || !cow_wm.compositor || !cow_wm.shm)
		return;

	/* Output dimensions or wl_output not yet known — defer. */
	if (output->width <= 0 || output->height <= 0)
		return;
	if (output->wl_output == NULL)
		return;

	edgelock_frame_destroy(output, edge);

	int	 ow = output->width, oh = output->height;
	int	 iw, ih;
	uint32_t anchor;

	switch (edge) {
	case COW_EDGELOCK_TOP:
		iw     = ow;
		ih     = EDGELOCK_FRAME_SIZE;
		anchor = ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
		    ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT |
		    ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT;
		break;
	case COW_EDGELOCK_BOTTOM:
		iw     = ow;
		ih     = EDGELOCK_FRAME_SIZE;
		anchor = ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
		    ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT |
		    ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT;
		break;
	case COW_EDGELOCK_LEFT:
		iw     = EDGELOCK_FRAME_SIZE;
		ih     = oh;
		anchor = ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT |
		    ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
		    ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM;
		break;
	case COW_EDGELOCK_RIGHT:
		iw     = EDGELOCK_FRAME_SIZE;
		ih     = oh;
		anchor = ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT |
		    ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
		    ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM;
		break;
	default:
		return;
	}

	struct wl_surface *surf = wl_compositor_create_surface(
	    cow_wm.compositor);
	if (!surf)
		return;

	struct zwlr_layer_surface_v1 *lsurf =
	    zwlr_layer_shell_v1_get_layer_surface(cow_wm.wl_layer_shell, surf,
		output->wl_output, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY,
		"cow-edgelock");
	if (!lsurf) {
		wl_surface_destroy(surf);
		return;
	}

	/* Pre-create both buffers before the initial commit so they are
	 * ready when the configure callback fires. */
	struct cow_shm_buffer *buf_clear  = edgelock_make_solid_buffer(iw, ih,
	     EDGELOCK_COL_CLEAR);
	struct cow_shm_buffer *buf_colour = edgelock_make_solid_buffer(iw, ih,
	    EDGELOCK_COL_COLOUR);

	if (!buf_clear || !buf_colour) {
		cow_shm_buffer_destroy(buf_colour);
		cow_shm_buffer_destroy(buf_clear);
		zwlr_layer_surface_v1_destroy(lsurf);
		wl_surface_destroy(surf);
		return;
	}

	output->edgelock_surf[edge]	     = surf;
	output->edgelock_lsurf[edge]	     = lsurf;
	output->edgelock_buf_clear[edge]  = buf_clear;
	output->edgelock_buf_colour[edge] = buf_colour;
	output->edgelock_fill_level[edge] = 0;
	for (int i = 0; i < 5; i++)
		output->edgelock_buf_fill[edge][i] = edgelock_make_solid_buffer(iw, ih,
		    edgelock_col_fill[i]);

	/* ctx freed in edgelock_frame_destroy */
	struct edgelock_frame_ctx *ctx = xcalloc(1, sizeof(*ctx));
	ctx->output		  = output;
	ctx->edge		  = edge;
	output->edgelock_ctx[edge]	  = ctx;

	zwlr_layer_surface_v1_set_size(lsurf, iw, ih);
	zwlr_layer_surface_v1_set_anchor(lsurf, anchor);
	/* exclusive_zone=-1: ignore reserved areas. */
	zwlr_layer_surface_v1_set_exclusive_zone(lsurf, -1);
	zwlr_layer_surface_v1_set_keyboard_interactivity(lsurf,
	    ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE);
	zwlr_layer_surface_v1_add_listener(lsurf, &edgelock_layer_surface_listener, ctx);

	/* Initial commit: triggers compositor configure event.
	 * Do NOT attach a buffer here — protocol requires waiting for
	 * configure before attaching. layer_surface_configure() will
	 * attach the transparent buffer after acking.
	 */
	wl_surface_commit(surf);
}

void
edgelock_frames_update_output(struct cow_output *output)
{
	for (int e = 0; e < 4; e++) {
		bool exists = output->edgelock_surf[e] != NULL;

		if (!exists) {
			edgelock_frame_create(output, e);
		} else {
			/* Clear any stale fill from the previous accumulation
			 * (a page just switched, or the page grid changed). */
			output->edgelock_fill_level[e] = -1; /* force repaint */
			edgelock_frame_set_level(output, e, 0);
		}
	}
}

/* End of "output frames fade in" tooling */

/* Dwell timer: cursor on a strip for this many ms fires the page
 * switch.  edgelock_frame_tick() is the periodic check. */
static int
edgelock_dwell_ms(void)
{
	int v = cow_config != NULL ? cow_config->edgelock_delay_ms : 300;
	if (v < 50)
		v = 50;
	return v;
}

static enum cow_rule_type 
edgelock_edges_to_rule(int edges)
{
	switch (edges) {
		case COW_EDGE_TOP:
			return COW_RULE_ON_EDGELOCK_N;
			break;
		case COW_EDGE_TOP | COW_EDGE_LEFT:
			return COW_RULE_ON_EDGELOCK_NW;
			break;
		case COW_EDGE_TOP | COW_EDGE_RIGHT:
			return COW_RULE_ON_EDGELOCK_NE;
			break;
		case COW_EDGE_LEFT:
			return COW_RULE_ON_EDGELOCK_W;
			break;
		case COW_EDGE_RIGHT:
			return COW_RULE_ON_EDGELOCK_E;
			break;
		case COW_EDGE_BOTTOM | COW_EDGE_LEFT:
			return COW_RULE_ON_EDGELOCK_SW;
			break;
		case COW_EDGE_BOTTOM | COW_EDGE_RIGHT:
			return COW_RULE_ON_EDGELOCK_SE;
			break;
		case COW_EDGE_BOTTOM:
			return COW_RULE_ON_EDGELOCK_S;
			break;
		default:
			return COW_RULE_NONE;
			break;
	}
	return COW_RULE_NONE;
}
void 
edgelock_release(struct cow_view *view)
{
	if (!view) return;
	
	view->edgelock_fired = false;
	view->edgelock_edge = 0;
	cow_rule_fire(COW_RULE_ON_EDGELOCK_RELEASE, 
		view, view->desk, view->output);
	edgelock_reset();
	cow_log_trace("Firing Edgelock Release Event");
}

void 
edgelock_register(int edges, struct cow_view *view)
{
	/* Intentional:  ignore ambiguous edge hints */
	if ((edges & COW_EDGE_TOP) && (edges & COW_EDGE_BOTTOM))
		return;
	if ((edges & COW_EDGE_LEFT) && (edges & COW_EDGE_RIGHT))
		return;
	
	/* Don't register or perform the hint display if there's no
	 * rule bound for the edge being activated */
	if (!cow_rule_set_for_type(edgelock_edges_to_rule(edges))) {
		if (cow_wm.edgelock_edge) {
			edgelock_reset();
		}
		return;
	}
			
	long now = cow_mono_ms();
	if (edges != cow_wm.edgelock_edge) {
		if (cow_wm.edgelock_edge) {
			cow_log_debug("Leaving edge %d\n", edges);
		}
		edgelock_reset();
		/* The cow_wm data is the "transient" copy
		 * copied to the view once it's sat long enough
		 * in edgelock_frame_tick */
		cow_wm.edgelock_edge = edges;
		cow_wm.edgelock_start_ms = now;
		cow_wm.edgelock_view = view;
		cow_log_debug("Detected edge %d\n", edges);
	}
}
void 
edgelock_reset(void)
{
	if (cow_wm.edgelock_edge) {
		cow_log_debug("Resetting lock for %d", cow_wm.edgelock_edge);
	}
	
	/* Scrap the transient data, and even which edge event
	 * was pending firing on the view, but retain the edgelock_fired
	 * flag on the view itself so we can check if it
	 * needs a release event later */
	
	if (cow_wm.edgelock_view) {
		cow_wm.edgelock_view->edgelock_edge = 0;
		for (int i=0; i<4; i++)
			edgelock_frame_set_level(cow_wm.edgelock_view->output, i, 0);
	}
	
	cow_wm.edgelock_start_ms = 0;
	cow_wm.edgelock_edge = 0;
	cow_wm.edgelock_view = NULL;
}
	
void 
edgelock_fire_event(struct cow_view *view)
{
	if (view->edgelock_edge && !view->edgelock_fired) {
		cow_log_trace("Firing Edgelock Event For edge %d",
			view->edgelock_edge);
		if (edgelock_edges_to_rule(view->edgelock_edge)) {
			cow_rule_fire(edgelock_edges_to_rule(view->edgelock_edge), 
				view, view->desk, view->output),
			view->edgelock_fired = true;
		} else {
			cow_log_trace("Unexpected edge lock direction %d",
				cow_wm.edgelock_edge);
		}
	}
	
	edgelock_reset();
}

void
edgelock_frame_tick(void)
{
	long now = cow_mono_ms();
		
	if (!cow_wm.edgelock_start_ms)
		return;
		
	if (!cow_wm.edgelock_view)
		return;
		
	if (!cow_wm.edgelock_edge)
		return;

	long elapsed = now - cow_wm.edgelock_start_ms;
	int  dwell   = edgelock_dwell_ms();
	
	int  level   = (elapsed * 5) / (dwell > 0 ? dwell : 1);
	if (level > 5)
		level = 5;
		
	struct cow_output *output = cow_wm.edgelock_view->output;
	
	switch (cow_wm.edgelock_edge) {
		case COW_EDGE_TOP:
			edgelock_frame_set_level(output, COW_EDGELOCK_TOP, level);
			break;
		case COW_EDGE_TOP | COW_EDGE_LEFT:
			edgelock_frame_set_level(output, COW_EDGELOCK_TOP, level);
			edgelock_frame_set_level(output, COW_EDGELOCK_LEFT, level);
			break;
		case COW_EDGE_TOP | COW_EDGE_RIGHT:
			edgelock_frame_set_level(output, COW_EDGELOCK_TOP, level);
			edgelock_frame_set_level(output, COW_EDGELOCK_RIGHT, level);
			break;
		case COW_EDGE_LEFT:
			edgelock_frame_set_level(output, COW_EDGELOCK_LEFT, level);
			break;
		case COW_EDGE_RIGHT:
			edgelock_frame_set_level(output, COW_EDGELOCK_RIGHT, level);
			break;
		case COW_EDGE_BOTTOM | COW_EDGE_LEFT:
			edgelock_frame_set_level(output, COW_EDGELOCK_BOTTOM, level);
			edgelock_frame_set_level(output, COW_EDGELOCK_LEFT, level);
			break;
		case COW_EDGE_BOTTOM | COW_EDGE_RIGHT:
			edgelock_frame_set_level(output, COW_EDGELOCK_BOTTOM, level);
			edgelock_frame_set_level(output, COW_EDGELOCK_RIGHT, level);
			break;
		case COW_EDGE_BOTTOM:
			edgelock_frame_set_level(output, COW_EDGELOCK_BOTTOM, level);
			break;
	}

	if (elapsed >= dwell) {
		/* The event status on the view itself decides that we fire
		 * the event in op_finalize */
		cow_wm.edgelock_view->edgelock_edge = cow_wm.edgelock_edge;
		cow_wm.edgelock_view->edgelock_fired = false;
		cow_log_trace("Arming edgelock event for edge %d",
			cow_wm.edgelock_edge);
	}
}
