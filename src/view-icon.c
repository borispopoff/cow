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
/* Owns icon placement, pixels and Wayland surface/buffer lifetime. */
#include <cairo.h>
#include <pango/pangocairo.h>
#include <stdlib.h>
#include <string.h>
#include "cow/view.h"
#include "cow/runtime_paths.h"
#include "cow/log.h"
#include "cow/config.h"
#include "cow/app_icon.h"
#include "cow/colour.h"
#include "cow/draw.h"
#include "cow/image.h"
#include "cow/icon_placement.h"
#include "cow/memory.h"
#include "cow/output.h"
#include "cow/shm.h"
#include "cow/stack.h"
#include "cow/titlebar.h"
#include "cow/update.h"
#include "cow/wm.h"
#include "view_internal.h"
#include "river-window-management-v1-client-protocol.h"

static void
icon_occupied_add(struct cow_icon_rect **occupied, size_t *count, int x, int y,
    int width, int height)
{
	*occupied = xrealloc(*occupied, *count + 1, sizeof(**occupied));
	(*occupied)[*count] = (struct cow_icon_rect) { x, y, width, height };
	(*count)++;
}

static bool
icon_position_available(const struct cow_box *area,
    const struct cow_icon_rect *occupied, size_t occupied_count, int x, int y,
    int width, int height)
{
	if (x < area->x || y < area->y ||
	    (int64_t)x + width > (int64_t)area->x + area->width ||
	    (int64_t)y + height > (int64_t)area->y + area->height)
		return false;
	for (size_t i = 0; i < occupied_count; i++) {
		const struct cow_icon_rect *o = &occupied[i];
		if ((int64_t)x < (int64_t)o->x + o->width &&
		    (int64_t)x + width > o->x &&
		    (int64_t)y < (int64_t)o->y + o->height &&
		    (int64_t)y + height > o->y)
			return false;
	}
	return true;
}

void
cow_view_invalidate_auto_icon_positions(struct cow_output *output)
{
	struct cow_view *view;
	wl_list_for_each(view, &cow_wm.views, wm_link) {
		if (view->output == output && !view->icon_manual_position)
			view->icon_auto_position_valid = false;
	}
}

bool
cow_view_has_icon(const struct cow_view *view)
{
	struct cow_container *c = cow_view_container(view);
	return !view->closed && cow_view_is_iconified(view) &&
	    view->cfg.icon_enabled && (c == NULL || c->frame_view == NULL) &&
	    (c == NULL || (c->active != NULL && c->active->view == view));
}

/* Compute collision-free automatic icon positions on an output. */
void
cow_view_layout_icons_on_output(struct cow_output *output)
{
	struct cow_icon_placement placement;
	if (cow_config != NULL)
		cow_icon_placement_resolve(cow_config, output, &placement);
	else
		cow_icon_placement_default(&placement);
	struct cow_box box;
	if (!cow_icon_box_resolve(&placement.box, &output->usable_area, &box))
		box = output->usable_area;
	struct cow_icon_rect *occupied = NULL;
	size_t occupied_count = 0;

	struct cow_view *view;
	/* Size every icon first and reserve manually positioned icons. */
	wl_list_for_each(view, &cow_wm.views, wm_link)
	{
		if (!cow_view_has_icon(view))
			continue;
		if (view->output != output)
			continue;

		int icon_w = view->cfg.icon_size;
		int icon_h = icon_w + view->cfg.icon_label_area;
		view->icon_width = icon_w;
		view->icon_height = icon_h;
		if (view->icon_manual_position)
			icon_occupied_add(&occupied, &occupied_count,
			    view->icon_x, view->icon_y, icon_w, icon_h);
	}
	if (!placement.compact) {
		wl_list_for_each(view, &cow_wm.views, wm_link) {
			if (!cow_view_has_icon(view) ||
			    view->output != output ||
			    view->icon_manual_position ||
			    !view->icon_auto_position_valid)
				continue;
			int icon_w = view->cfg.icon_size;
			int icon_h = icon_w + view->cfg.icon_label_area;
			if (!icon_position_available(&output->usable_area, occupied,
				occupied_count, view->icon_x, view->icon_y, icon_w,
				icon_h)) {
				view->icon_auto_position_valid = false;
				continue;
			}
			icon_occupied_add(&occupied, &occupied_count, view->icon_x,
			    view->icon_y, icon_w, icon_h);
		}
	}

	wl_list_for_each(view, &cow_wm.views, wm_link)
	{
		if (!cow_view_has_icon(view) || view->output != output ||
		    view->icon_manual_position ||
		    (!placement.compact && view->icon_auto_position_valid))
			continue;
		int icon_w = view->cfg.icon_size;
		int icon_h = icon_w + view->cfg.icon_label_area;
		int x, y;
		bool found = cow_icon_placement_find(&placement, &box, icon_w, icon_h,
		    occupied, occupied_count, &x, &y);
		if (!found && (box.x != output->usable_area.x ||
		    box.y != output->usable_area.y ||
		    box.width != output->usable_area.width ||
		    box.height != output->usable_area.height))
			found = cow_icon_placement_find(&placement, &output->usable_area,
			    icon_w, icon_h, occupied, occupied_count, &x, &y);
		if (!found) {
			x = placement.primary == COW_ICON_DIR_LEFT ||
			    placement.secondary == COW_ICON_DIR_LEFT ?
			    output->usable_area.x + output->usable_area.width - icon_w :
			    output->usable_area.x;
			y = placement.primary == COW_ICON_DIR_UP ||
			    placement.secondary == COW_ICON_DIR_UP ?
			    output->usable_area.y + output->usable_area.height - icon_h :
			    output->usable_area.y;
			cow_log_warn("icon placement exhausted (output=%s)",
			    output->name ? output->name : "unknown");
		}
		view->icon_x = x;
		view->icon_y = y;
		view->icon_auto_position_valid = true;
		icon_occupied_add(&occupied, &occupied_count, x, y, icon_w,
		    icon_h);
	}
	xfree(occupied);
}

/*
 * Render the icon surface for an iconified view.
 * Draws a bordered rectangle with the app_id as text.
 */
/* Lazily create the icon's wl_surface, river shell surface, and node.
 * Returns false if any allocation failed (caller should bail).
 */
static bool
icon_ensure_surface(struct cow_view *view)
{
	if (view->icon_surface == NULL) {
		view->icon_surface = wl_compositor_create_surface(
		    cow_wm.compositor);
		if (view->icon_surface == NULL)
			return false;
	}
	if (view->icon_shell == NULL) {
		view->icon_shell = river_window_manager_v1_get_shell_surface(
		    cow_wm.manager, view->icon_surface);
		if (view->icon_shell == NULL)
			return false;
	}
	if (view->icon_node == NULL) {
		view->icon_node = river_shell_surface_v1_get_node(
		    view->icon_shell);
		if (view->icon_node != NULL)
			cow_stack_mark_dirty();
	}
	return true;
}

/* Allocate (or resize) the icon's SHM buffer.  Returns false on
 * allocation failure.
 */
static bool
icon_ensure_buffer(struct cow_view *view, int icon_w, int icon_h)
{
	if (view->icon_buffer != NULL &&
	    (view->icon_buffer->busy || view->icon_buffer->width != icon_w ||
		view->icon_buffer->height != icon_h)) {
		cow_shm_buffer_destroy(view->icon_buffer);
		view->icon_buffer = NULL;
	}
	if (view->icon_buffer == NULL) {
		view->icon_buffer = cow_shm_buffer_create(icon_w, icon_h);
		if (view->icon_buffer == NULL)
			return false;
	}
	return true;
}

/* Fill the icon box (centred at the top of the icon area) and draw
 * 3D relief if border_style != NONE.
 */
static void
icon_draw_box(struct cow_pixbuf *p, int icon_sz, uint32_t px_base,
    uint32_t px_lt, uint32_t px_dk, enum cow_border_style border_style)
{
	int box_x = (p->width - icon_sz) / 2;
	int box_y = 0;
	int bw	  = 3;

	cow_draw_fill_rect(p, box_x, box_y, icon_sz, icon_sz, px_base);

	if (border_style == COW_BORDER_STYLE_NONE)
		return;

	for (int r = 0; r < bw; r++) {
		cow_draw_hline(p, box_x + r, box_x + icon_sz - 1 - r, box_y + r,
		    px_lt);
		cow_draw_vline(p, box_x + r, box_y + r, box_y + icon_sz - 1 - r,
		    px_lt);
		cow_draw_hline(p, box_x + r, box_x + icon_sz - 1 - r,
		    box_y + icon_sz - 1 - r, px_dk);
		cow_draw_vline(p, box_x + icon_sz - 1 - r, box_y + r,
		    box_y + icon_sz - 1 - r, px_dk);
	}
}

static void
icon_draw_image(struct cow_pixbuf *p, int icon_sz, const char *path)
{
	if (path == NULL || icon_sz <= 0)
		return;

	int box_x = (p->width - icon_sz) / 2;
	int pad = icon_sz >= 16 ? 4 : 1;
	int size = icon_sz - 2 * pad;

	if (size <= 0)
		return;
	if (!cow_image_render_rect(path, p, box_x + pad, pad, size, size) &&
	    strcmp(path, cow_runtime_data("icons/default.png")) != 0)
		(void)cow_image_render_rect(cow_runtime_data("icons/default.png"), p,
		    box_x + pad, pad, size, size);
}

const char *
cow_view_icon_image(const struct cow_view *view)
{
	if (view == NULL || view->cfg.icon_image == NULL)
		return NULL;
	if (strcmp(view->cfg.icon_image, "auto") != 0)
		return view->cfg.icon_image;
	if (view->application_icon != NULL)
		return view->application_icon;
	return cow_runtime_data("icons/default.png");
}

/* Render the icon's app_id label into the strip below the icon box. */
static void
icon_draw_label(struct cow_pixbuf *p, int icon_sz, const char *label,
    const float *fg, const struct cow_colour_triple *bc_t,
    enum cow_border_style border_style, enum cow_relief relief)
{
	int text_y = relief == COW_RELIEF_FLAT ? icon_sz : icon_sz + 2;
	int text_area_h = p->height - text_y;
	if (text_area_h <= 0)
		return;

	if (relief != COW_RELIEF_NONE) {
		cow_draw_fill_rect(p, 0, text_y, p->width, text_area_h,
		    bc_t->base);
		if (relief != COW_RELIEF_FLAT &&
		    border_style != COW_BORDER_STYLE_NONE) {
			uint32_t px_tl = relief == COW_RELIEF_SUNKEN ?
			    bc_t->dk : bc_t->lt;
			uint32_t px_br = relief == COW_RELIEF_SUNKEN ?
			    bc_t->lt : bc_t->dk;
			int bw = 3;
			for (int r = 0; r < bw && r < text_area_h / 2; r++) {
				cow_draw_hline(p, r, p->width - 1 - r,
				    text_y + r, px_tl);
				cow_draw_vline(p, r, text_y + r,
				    text_y + text_area_h - 1 - r, px_tl);
				cow_draw_hline(p, r, p->width - 1 - r,
				    text_y + text_area_h - 1 - r, px_br);
				cow_draw_vline(p, p->width - 1 - r, text_y + r,
				    text_y + text_area_h - 1 - r, px_br);
			}
		}
	}

	/* Create a cairo surface over just the text area. */
	cairo_surface_t *cs = cairo_image_surface_create_for_data(
	    (unsigned char *)(p->pixels + text_y * p->stride_px),
	    CAIRO_FORMAT_ARGB32, p->width, text_area_h, p->stride_px * 4);
	cairo_t *cr = cairo_create(cs);

	const char	     *fname  = cow_config && cow_config->font_name ?
		       cow_config->font_name :
		       "monospace 9";
	PangoLayout	     *layout = pango_cairo_create_layout(cr);
	PangoFontDescription *fd = pango_font_description_from_string(fname);
	/* Use a smaller font for the icon label */
	pango_font_description_set_size(fd, 8 * PANGO_SCALE);
	pango_layout_set_font_description(layout, fd);
	pango_layout_set_text(layout, label, -1);
	int inset = relief != COW_RELIEF_FLAT && relief != COW_RELIEF_NONE &&
	    border_style != COW_BORDER_STYLE_NONE ? 3 : 0;
	int avail_w = p->width - 2 * inset;
	int avail_h = text_area_h - 2 * inset;
	if (avail_w <= 0 || avail_h <= 0)
		goto out;
	pango_layout_set_width(layout, avail_w * PANGO_SCALE);
	pango_layout_set_alignment(layout, PANGO_ALIGN_CENTER);
	pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
	PangoRectangle ink;
	pango_layout_get_pixel_extents(layout, &ink, NULL);
	int text_x = inset + (avail_w - ink.width) / 2 - ink.x;
	int text_y_offset = inset + (avail_h - ink.height) / 2 - ink.y;

	cairo_move_to(cr, text_x, text_y_offset);
	cairo_set_source_rgba(cr, fg[0], fg[1], fg[2], fg[3]);
	pango_cairo_show_layout(cr, layout);

out:
	g_object_unref(layout);
	pango_font_description_free(fd);
	cairo_destroy(cr);
	cairo_surface_destroy(cs);
}

/* Stipple every base-coloured pixel with alternating light/dark to
 * mark sticky iconified windows.
 */
static void
icon_draw_sticky_stipple(struct cow_pixbuf *p, uint32_t px_base, uint32_t px_lt,
    uint32_t px_dk)
{
	for (int y = 0; y < p->height; y++) {
		uint32_t *row = p->pixels + y * p->stride_px;
		for (int x = 0; x < p->width; x++) {
			if (row[x] != px_base)
				continue;
			row[x] = ((x + y) % 2 == 0) ? px_lt : px_dk;
		}
	}
}

/* Attach the buffer, damage the surface, sync to the next commit, and
 * position the icon node.
 */
static void
icon_commit(struct cow_view *view)
{
	cow_shm_buffer_attach(view->icon_buffer, view->icon_surface);
	river_shell_surface_v1_sync_next_commit(view->icon_shell);
	wl_surface_commit(view->icon_surface);

	river_node_v1_set_position(view->icon_node, view->icon_x, view->icon_y);
}

void
cow_view_icon_set_hovered(struct cow_view *view, bool hovered)
{
	if (view == NULL || view->icon_hovered == hovered)
		return;
	view->icon_hovered = hovered;
	cow_update_request(COW_UPDATE_MANAGE);
}

static void
icon_colours(const struct cow_view *view, const float **background,
    const float **foreground)
{
	const struct cow_view_cfg *cfg = &view->cfg;
	*background = cfg->icon_background.set ?
	    cfg->icon_background.rgba : cfg->titlebar.inactive_colour;
	*foreground = cfg->icon_foreground.set ?
	    cfg->icon_foreground.rgba : cfg->titlebar.fg_inactive;
	if (view->icon_hovered) {
		*background = cfg->icon_active_background.set ?
		    cfg->icon_active_background.rgba : cfg->titlebar.active_colour;
		*foreground = cfg->icon_active_foreground.set ?
		    cfg->icon_active_foreground.rgba : cfg->titlebar.fg_active;
	}
}

void
cow_view_icon_render(struct cow_view *view)
{
	if (!cow_view_has_icon(view)) {
		view_icon_destroy(view);
		return;
	}
	if (view->output == NULL)
		return;

	int icon_w = view->icon_width;
	int icon_h = view->icon_height;
	if (icon_w <= 0 || icon_h <= 0)
		return;
	bool needs_draw = view->icon_surface == NULL ||
	    view->icon_hovered != view->icon_rendered_hovered ||
	    view->icon_shell == NULL || view->icon_node == NULL ||
	    view->icon_buffer == NULL ||
	    view->icon_buffer->width != icon_w ||
	    view->icon_buffer->height != icon_h;

	if (!icon_ensure_surface(view))
		return;
	if (!needs_draw) {
		river_node_v1_set_position(view->icon_node, view->icon_x,
		    view->icon_y);
		return;
	}
	if (!icon_ensure_buffer(view, icon_w, icon_h))
		return;

	struct cow_pixbuf p = {
		.pixels	   = view->icon_buffer->data,
		.stride_px = view->icon_buffer->stride / 4,
		.width	   = icon_w,
		.height	   = icon_h,
	};

	/* Clear to transparent. */
	cow_draw_clear_rect(&p, 0, 0, icon_w, icon_h);

	struct cow_colour_triple bc_t;
	const float *background, *foreground;
	icon_colours(view, &background, &foreground);
	cow_colour_make_triple(&bc_t, background);

	int icon_sz = view->cfg.icon_size;

	icon_draw_box(&p, icon_sz, bc_t.base, bc_t.lt, bc_t.dk,
	    view->cfg.border_style);
	icon_draw_image(&p, icon_sz, cow_view_icon_image(view));

	char *title = cow_view_make_display_title(view, view->cfg.icon_format);

	icon_draw_label(&p, icon_sz, title,
	    foreground, &bc_t, view->cfg.border_style,
	    view->cfg.icon_title_relief);

	xfree(title);

	if (view->flags & COW_VIEW_STICKY_FLAG)
		icon_draw_sticky_stipple(&p, bc_t.base, bc_t.lt, bc_t.dk);
	icon_commit(view);
	view->icon_rendered_hovered = view->icon_hovered;
}

void
cow_view_icon_refresh(struct cow_view *view)
{
	if (view == NULL || view->closed)
		return;
	view_icon_destroy(view);
	if (view->output != NULL)
		cow_view_layout_icons_on_output(view->output);
}

void
view_icon_destroy(struct cow_view *view)
{
	view->icon_hovered = false;
	if (view->icon_buffer != NULL) {
		cow_shm_buffer_destroy(view->icon_buffer);
		view->icon_buffer = NULL;
	}
	if (view->icon_node != NULL) {
		river_node_v1_destroy(view->icon_node);
		view->icon_node = NULL;
		cow_stack_mark_dirty();
	}
	if (view->icon_shell != NULL) {
		river_shell_surface_v1_destroy(view->icon_shell);
		view->icon_shell = NULL;
	}
	if (view->icon_surface != NULL) {
		wl_surface_destroy(view->icon_surface);
		view->icon_surface = NULL;
	}
}
