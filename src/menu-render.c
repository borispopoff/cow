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

/* Owns menu painting and the font cache shared by measurement and drawing. */
#include <string.h>
#include "cow/border.h"
#include "cow/colour.h"
#include "cow/config.h"
#include "cow/draw.h"
#include "cow/image.h"
#include "cow/memory.h"
#include "cow/menu.h"
#include "cow/shm.h"
#include "menu_internal.h"

int
menu_row_height(const struct cow_menu_item *it, int text_h,
    const struct cow_menu_style *st)
{
	switch (it->type) {
	case COW_MENU_ITEM_SEPARATOR:
		return (st->separator_width);
	case COW_MENU_ITEM_TITLE:
	case COW_MENU_ITEM_ACCEPT:
	case COW_MENU_ITEM_NORMAL:
	case COW_MENU_ITEM_DISABLED:
	default:
		return (text_h + st->padding_y * 2);
	}
}

int
menu_icon_gutter(const struct cow_menu *menu, const struct cow_menu_style *style)
{
	if (menu == NULL || style == NULL || style->icon_size <= 0)
		return (0);

	struct cow_menu_item *it;
	wl_list_for_each(it, &menu->items, link)
	{
		if (menu_item_visible(menu, it) &&
		    (it->type == COW_MENU_ITEM_NORMAL || it->type == COW_MENU_ITEM_DISABLED) && it->icon != NULL)
			return (style->icon_size + style->icon_gap);
	}
	return (0);
}

static PangoFontDescription *g_font_desc;
static char *g_font_name;

PangoFontDescription *
menu_font(const struct cow_menu_style *style)
{
	const char *name = style != NULL && style->font != NULL ? style->font :
	    (cow_config != NULL && cow_config->font_name != NULL) ?
	    cow_config->font_name : "Sans 11";

	if (g_font_desc != NULL && g_font_name != NULL &&
	    strcmp(g_font_name, name) == 0)
		return (g_font_desc);
	if (g_font_desc != NULL)
		pango_font_description_free(g_font_desc);
	xstrset(&g_font_name, name);
	g_font_desc	 = pango_font_description_from_string(name);
	/* If the font name had no explicit size, force 11pt. */
	if (pango_font_description_get_size(g_font_desc) == 0)
		pango_font_description_set_size(g_font_desc, 11 * PANGO_SCALE);
	return (g_font_desc);
}

static uint32_t
px(const float c[4])
{
	return (cow_colour_to_pixel(c));
}

static unsigned int
pixel_brightness(uint32_t colour)
{
	return (2 * ((colour >> 16) & 0xff) +
	    3 * ((colour >> 8) & 0xff) + (colour & 0xff));
}

static void
menu_relief_colours(const float base[4], uint32_t *highlight, uint32_t *shadow)
{
	struct cow_colour_triple t;

	cow_colour_make_triple(&t, base);
	/*
	 * The Motif colour algorithm favours contrast for extreme colours: its
	 * "light" shade of a pale colour can be darker than the base, and its
	 * "dark" shade of a dark colour can be lighter.  That is useful in some
	 * contexts but makes a raised menu item look flat or sunken.  Preserve
	 * the traditional shades when they point in the expected direction and
	 * otherwise blend the offending edge towards white or black.
	 */
	unsigned int base_brightness = pixel_brightness(t.base);
	if (pixel_brightness(t.lt) <= base_brightness) {
		float lt[4] = {
		    base[0] + (1.0f - base[0]) * 0.5f,
		    base[1] + (1.0f - base[1]) * 0.5f,
		    base[2] + (1.0f - base[2]) * 0.5f,
		    base[3],
		};
		t.lt = cow_colour_to_pixel(lt);
	}
	if (pixel_brightness(t.dk) >= base_brightness) {
		float dk[4] = {
		    base[0] * 0.5f,
		    base[1] * 0.5f,
		    base[2] * 0.5f,
		    base[3],
		};
		t.dk = cow_colour_to_pixel(dk);
	}
	if (highlight != NULL)
		*highlight = t.lt;
	if (shadow != NULL)
		*shadow = t.dk;
}

static void
draw_menu_border(struct cow_pixbuf *p, const struct cow_menu_style *style,
    uint32_t border_px)
{
	int bw = style->border_width;

	if (bw <= 0)
		return;
	if (style->border_relief == COW_MENU_RELIEF_FLAT) {
		cow_draw_fill_rect(p, 0, 0, p->width, bw, border_px);
		cow_draw_fill_rect(p, 0, p->height - bw, p->width, bw,
		    border_px);
		cow_draw_fill_rect(p, 0, bw, bw, p->height - bw * 2,
		    border_px);
		cow_draw_fill_rect(p, p->width - bw, bw, bw,
		    p->height - bw * 2, border_px);
		return;
	}

	uint32_t highlight, shadow;
	menu_relief_colours(style->border, &highlight, &shadow);
	uint32_t ul = style->border_relief == COW_MENU_RELIEF_SUNKEN ?
	    shadow : highlight;
	uint32_t br = style->border_relief == COW_MENU_RELIEF_SUNKEN ?
	    highlight : shadow;
	for (int r = 0; r < bw && r < p->width / 2 && r < p->height / 2;
	    r++) {
		cow_draw_hline(p, r + 1, p->width - 1 - r, r, ul);
		cow_draw_vline(p, r, r, p->height - 1 - r, ul);
		cow_draw_hline(p, r, p->width - 2 - r,
		    p->height - 1 - r, br);
		cow_draw_vline(p, p->width - 1 - r, r + 1,
		    p->height - 1 - r, br);
	}
}

static void
render_text(cairo_surface_t *cs, int x, int y, int w, int h, const char *text,
    int underline, const float fg[4], const struct cow_menu_style *style,
    bool bold, int align)
{
	if (text == NULL || text[0] == '\0')
		return;
	cairo_t *cr = cairo_create(cs);
	cairo_rectangle(cr, x, y, w, h);
	cairo_clip(cr);
	cairo_set_source_rgba(cr, fg[0], fg[1], fg[2], fg[3]);
	PangoLayout	     *lay = pango_cairo_create_layout(cr);
	PangoFontDescription *fd =
	    pango_font_description_copy(menu_font(style));
	if (bold)
		pango_font_description_set_weight(fd, PANGO_WEIGHT_BOLD);
	pango_layout_set_font_description(lay, fd);
	pango_font_description_free(fd);

	if (underline >= 0) {
		char	    buf[512];
		size_t	    bi		= 0;
		const char *src		= text;
		int	    idx		= 0;
		while (*src != '\0' && bi + 16 < sizeof(buf)) {
			if (idx == underline) {
				if (*src == '<') {
					bi += snprintf(buf + bi, sizeof(buf) - bi,
					    "<u>&lt;</u>");
				} else if (*src == '>') {
					bi += snprintf(buf + bi, sizeof(buf) - bi,
					    "<u>&gt;</u>");
				} else if (*src == '&') {
					bi += snprintf(buf + bi, sizeof(buf) - bi,
					    "<u>&amp;</u>");
				} else {
					bi += snprintf(buf + bi, sizeof(buf) - bi,
					    "<u>%c</u>", (unsigned char)*src);
				}
				src++;
				idx++;
				continue;
			}
			if (*src == '<') {
				bi += snprintf(buf + bi, sizeof(buf) - bi,
				    "&lt;");
			} else if (*src == '>') {
				bi += snprintf(buf + bi, sizeof(buf) - bi,
				    "&gt;");
			} else if (*src == '&') {
				bi += snprintf(buf + bi, sizeof(buf) - bi,
				    "&amp;");
			} else {
				buf[bi++] = *src;
			}
			src++;
			idx++;
		}
		buf[bi] = '\0';
		pango_layout_set_markup(lay, buf, -1);
	} else {
		pango_layout_set_text(lay, text, -1);
	}

	int tw, th;
	pango_layout_get_pixel_size(lay, &tw, &th);
	int tx = x;
	if (align == 1)
		tx = x + (w - tw) / 2;
	int ty = y + (h - th) / 2;
	cairo_move_to(cr, tx, ty);
	pango_cairo_show_layout(cr, lay);
	g_object_unref(lay);
	cairo_destroy(cr);
}

static void
fill_style_rect(struct cow_pixbuf *buf, int x, int y, int w, int h,
    const float colour[4], const struct cow_gradient *gradient)
{
	cow_draw_fill_rect(buf, x, y, w, h, px(colour));
	if (gradient != NULL && gradient->mode != COW_GRADIENT_NONE)
		cow_draw_gradient_rect(buf, x, y, w, h, gradient);
}

static void
draw_submenu_arrow(struct cow_pixbuf *buf, int x, int y, int size,
    bool depressed, const struct cow_menu_style *st, const float fg[4])
{
	if (buf == NULL || buf->pixels == NULL)
		return;
	if (depressed) {
		x++;
		y++;
	}

	if (st->popup_solid || st->popup_colour[3] > 0.0f) {
		uint32_t colour = px(st->popup_colour[3] > 0.0f ?
		    st->popup_colour : fg);
		if (st->popup_solid) {
			for (int i = 0; i <= size; i++)
				cow_draw_vline(buf, x + i, y - size + i,
				    y + size - i, colour);
		} else {
			cow_draw_vline(buf, x, y - size, y + size, colour);
			for (int i = 0; i <= size; i++) {
				cow_draw_hline(buf, x + i, x + i,
				    y - size + i, colour);
				cow_draw_hline(buf, x + i, x + i,
				    y + size - i, colour);
			}
		}
		return;
	}

	uint32_t fill = 0;
	if (x >= 0 && x < buf->width && y >= 0 && y < buf->height)
		fill = buf->pixels[y * buf->stride_px + x];
	float base[4];
	struct cow_colour_triple arrow_colours;
	cow_colour_from_pixel(base, fill);
	cow_colour_make_triple(&arrow_colours, base);

	for (int i = 0; i <= size; i++) {
		int half = size - i;
		cow_draw_vline(buf, x + i, y - half, y + half, fill);
	}

	uint32_t top_left = depressed ? arrow_colours.dk : arrow_colours.lt;
	uint32_t bottom_right = depressed ? arrow_colours.lt : arrow_colours.dk;
	cow_draw_vline(buf, x, y - size, y + size, top_left);
	for (int i = 0; i <= size; i++) {
		cow_draw_hline(buf, x + i, x + i, y - size + i, top_left);
		cow_draw_hline(buf, x + i, x + i, y + size - i,
		    bottom_right);
	}
}

static bool
menu_item_cache_icon(struct cow_menu_item *item, int size)
{
	if (item == NULL || item->icon == NULL || size <= 0)
		return (false);
	if (item->icon_pixels != NULL && item->icon_cache_size == size)
		return (true);

	xfree(item->icon_pixels);
	item->icon_pixels = xcalloc((size_t)size * size, sizeof(uint32_t));
	item->icon_cache_size = 0;
	struct cow_pixbuf icon = {
		.pixels = item->icon_pixels,
		.stride_px = size,
		.width = size,
		.height = size,
	};
	if (!cow_image_render_rect(item->icon, &icon, 0, 0, size, size)) {
		xfree(item->icon_pixels);
		item->icon_pixels = NULL;
		return (false);
	}
	item->icon_cache_size = size;
	return (true);
}

static void
menu_item_draw_icon(cairo_surface_t *target, struct cow_menu_item *item,
    int x, int y, int size)
{
	if (target == NULL || !menu_item_cache_icon(item, size))
		return;

	cairo_surface_t *icon = cairo_image_surface_create_for_data(
	    (unsigned char *)item->icon_pixels, CAIRO_FORMAT_ARGB32, size, size,
	    size * (int)sizeof(uint32_t));
	cairo_t *cr = cairo_create(target);
	cairo_set_source_surface(cr, icon, x, y);
	cairo_rectangle(cr, x, y, size, size);
	cairo_fill(cr);
	cairo_destroy(cr);
	cairo_surface_destroy(icon);
}

static void
menu_draw_checkbox(struct cow_pixbuf *buf, int x, int y, bool checked,
    uint32_t colour)
{
	cow_draw_hline(buf, x, x + MENU_CHECK_SIZE - 1, y, colour);
	cow_draw_hline(buf, x, x + MENU_CHECK_SIZE - 1,
	    y + MENU_CHECK_SIZE - 1, colour);
	cow_draw_vline(buf, x, y, y + MENU_CHECK_SIZE - 1, colour);
	cow_draw_vline(buf, x + MENU_CHECK_SIZE - 1, y,
	    y + MENU_CHECK_SIZE - 1, colour);
	if (checked)
		cow_draw_fill_rect(buf, x + 2, y + 2, MENU_CHECK_SIZE - 4,
		    MENU_CHECK_SIZE - 4, colour);
}

void
menu_render_popup(struct cow_menu_popup *p)
{
	if (p == NULL || p->buffer == NULL || p->buffer->data == NULL)
		return;

	const struct cow_menu_style *st	 = &p->style;
	struct cow_pixbuf	     buf = {
			   .pixels    = p->buffer->data,
			   .stride_px = p->buffer->stride / 4,
			   .width     = p->width,
			   .height    = p->height,
	};

	uint32_t hl_px, sh_px;
	menu_relief_colours(st->bg, &hl_px, &sh_px);
	const uint32_t sep_px    = px(st->separator);
	const uint32_t border_px = px(st->border);

	fill_style_rect(&buf, 0, 0, p->width, p->height, st->bg,
	    &st->bg_gradient);
	if (p->side_w > 0) {
		int content_h = p->height - st->border_width * 2;
		if (st->side_colour[3] > 0.0f)
			cow_draw_fill_rect(&buf, st->border_width,
			    st->border_width, p->side_w, content_h,
			    px(st->side_colour));
		(void)cow_image_render_rect(st->side_image, &buf,
		    st->border_width,
		    st->border_width + content_h - p->side_h,
		    p->side_image_w, p->side_h);
	}

	draw_menu_border(&buf, st, border_px);

	int		 y	= st->border_width;
	int		 x	= st->border_width + p->side_w;
	int		 innerw = p->width - st->border_width * 2 - p->side_w;
	int		 idx	= 0;
	cairo_surface_t *cs =
	    cairo_image_surface_create_for_data((unsigned char *)buf.pixels,
		CAIRO_FORMAT_ARGB32, p->width, p->height, p->buffer->stride);

	/* Keep submenu arrows aligned across rows. */
	const int ARROW_SIZE   = 4;
	const int ICON_GUTTER  = menu_icon_gutter(p->def, st);
	const int CHECK_GUTTER = p->def->multi_select ? MENU_CHECK_GUTTER : 0;

	struct cow_menu_item *it;
	for (int row = 0; row < p->row_count; row++) {
		it = p->rows[row].item;
		int rh = menu_row_height(it, p->item_h - st->padding_y * 2, st);

		switch (it->type) {
		case COW_MENU_ITEM_SEPARATOR: {
			int inset = st->separator_short ? innerw / 4 : 2;
			cow_draw_fill_rect(&buf, x + inset, y,
			    innerw - inset * 2, st->separator_width, sep_px);
			break;
		}
		case COW_MENU_ITEM_TITLE:
			fill_style_rect(&buf, x, y, innerw, rh, st->title_bg,
			    &st->title_bg_gradient);
			{
			char label[512];
			int  underline;
			menu_label_resolve(p->def, it, label, sizeof(label),
			    &underline);
			if (p->def->typeahead &&
			    p->def->typeahead_query[0] != '\0') {
				snprintf(label, sizeof(label), "Search: %s",
				    p->def->typeahead_query);
				underline = -1;
			}
			render_text(cs, x + st->padding_x, y,
			    innerw - st->padding_x * 2, rh - 2, label,
			    underline, st->title_fg, st, true,
			    1 /* centre */);
			}
			for (int u = 0; u < st->title_underlines && u < 2; u++) {
				int yy = y + rh - 2 - u * 2;
				cow_draw_hline(&buf, x + 2, x + innerw - 3, yy,
				    sep_px);
			}
			break;
		case COW_MENU_ITEM_DISABLED: {
			int label_x = x + st->padding_x + CHECK_GUTTER +
			    ICON_GUTTER;
			int label_w = innerw - st->padding_x * 2 -
			    MENU_ARROW_GUTTER - ICON_GUTTER - CHECK_GUTTER;
			if (label_w < 1)
				label_w = 1;
			if (it->icon != NULL && st->icon_size > 0)
				menu_item_draw_icon(cs, it,
				    x + st->padding_x + CHECK_GUTTER,
				    y + (rh - st->icon_size) / 2,
				    st->icon_size);
			char label[512];
			menu_label_resolve(p->def, it, label, sizeof(label),
			    NULL);
			/* Passive items are informational text, not unavailable
			 * actions. Keep the normal foreground contrast.
			 */
			render_text(cs, label_x, y, label_w, rh,
			    label, -1, p->passive ? st->fg : st->disabled,
			    st, false, 0);
			break;
		}
		case COW_MENU_ITEM_NORMAL:
		default: {
			bool hovered = (idx == p->selected);
			const float *fg = hovered && st->selection_fg[3] > 0.0f ?
			    st->selection_fg : st->fg;
			bool open_child = (hovered && it->is_popup &&
			    p->child != NULL);
			if (hovered) {
				if (st->selection_bg[3] > 0.0f)
					cow_draw_fill_rect(&buf, x, y, innerw, rh,
					    px(st->selection_bg));
				if (st->selection_relief ==
				    COW_MENU_SELECTION_RELIEF_RAISED) {
					cow_draw_relieve_rect(&buf, x, y,
					    innerw - 1, rh - 1, 2,
					    hl_px, hl_px, sh_px, sh_px);
				} else if (st->selection_relief ==
				    COW_MENU_SELECTION_RELIEF_SUNKEN) {
					cow_draw_relieve_rect(&buf, x, y,
					    innerw - 1, rh - 1, 2,
					    sh_px, sh_px, hl_px, hl_px);
				} else if (st->selection_bg[3] == 0.0f) {
					cow_draw_fill_rect(&buf, x, y, innerw, rh,
					    hl_px);
				}
			}

			int label_x = x + st->padding_x + CHECK_GUTTER +
			    ICON_GUTTER;
			int label_w = innerw - st->padding_x * 2 -
			    MENU_ARROW_GUTTER - ICON_GUTTER - CHECK_GUTTER;
			if (label_w < 1)
				label_w = 1;
			if (p->def->multi_select &&
			    it->type == COW_MENU_ITEM_NORMAL && !it->is_popup) {
				int source = p->rows[row].source_index;
				bool checked = source >= 0 &&
				    (size_t)source < p->checked_count &&
				    p->checked[source];
				menu_draw_checkbox(&buf, x + st->padding_x,
				    y + (rh - MENU_CHECK_SIZE) / 2, checked,
				    px(fg));
			}
			if (it->icon != NULL && st->icon_size > 0)
				menu_item_draw_icon(cs, it,
				    x + st->padding_x + CHECK_GUTTER,
				    y + (rh - st->icon_size) / 2,
				    st->icon_size);
			char label[512];
			int  underline;
			menu_label_resolve(p->def, it, label, sizeof(label),
			    &underline);
			render_text(cs, label_x, y, label_w, rh,
			    label, underline, fg, st, false, 0);

			if (it->is_popup) {
				int cy = y + rh / 2;
				int cx = x + innerw - MENU_ARROW_GUTTER / 2 -
				    ARROW_SIZE / 2;
				draw_submenu_arrow(&buf, cx, cy, ARROW_SIZE,
				    open_child, st, fg);
			}
			break;
		}
		}
		y += rh;
		idx++;
	}
	cairo_surface_destroy(cs);
}

void
menu_render_fini(void)
{
 if (g_font_desc) pango_font_description_free(g_font_desc);
 g_font_desc = NULL;
 xfree(g_font_name);
 g_font_name = NULL;
}
