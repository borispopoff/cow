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
 * Named popup menus, layout, rendering, and input handling.
 */

#include <limits.h>
#include <pango/pangocairo.h>
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon.h>

#include "cow/border.h"
#include "cow/log.h"
#include "cow/cmd.h"
#include "cow/colour.h"
#include "cow/config.h"
#include "cow/draw.h"
#include "cow/image.h"
#include "cow/ipc.h"
#include "cow/keybinding.h"
#include "cow/memory.h"
#include "cow/menu.h"
#include "menu_internal.h"
#include "cow/output.h"
#include "cow/pointer_op.h"
#include "cow/seat.h"
#include "cow/shm.h"
#include "cow/view.h"
#include "cow/update.h"
#include "cow/wm.h"

#include "river-window-management-v1-client-protocol.h"

static uint64_t g_style_generation;

static struct wl_keyboard   *g_menu_keyboard;
static struct xkb_keymap    *g_menu_keymap;
static struct xkb_state     *g_menu_xkb_state;
static bool		       g_menu_focus_requested;
static bool		       g_menu_restore_pending;
static struct cow_view      *g_menu_restore_view;
static char		      *g_deferred_action;
static char		      *g_deferred_context_id;
static uint32_t		       g_deferred_seat_name;
static bool		       g_deferred_pick_context;
static bool		       g_deferred_action_ready;
static uint32_t		       g_menu_saved_binding_context;
static struct cow_view      *g_menu_saved_binding_view;
static bool		       g_menu_repeat_active;
static bool		       g_menu_first_repeat;
static uint32_t		       g_menu_repeat_key;
static xkb_keysym_t	       g_menu_repeat_sym;
static long		       g_menu_last_fire_ms;

static long mono_ms(void);
static void menu_keyboard_dispatch(xkb_keysym_t);
static void menu_navigate(const char *);
static void menu_repeat_stop(void);

static bool
menu_view_is_live(const struct cow_view *target)
{
	if (target == NULL)
		return (false);
	struct cow_view *view;
	wl_list_for_each(view, &cow_wm.views, wm_link)
	{
		if (view == target)
			return (true);
	}
	return (false);
}

static void
menu_keyboard_keymap(__unused void *data, __unused struct wl_keyboard *keyboard,
    uint32_t format, int32_t fd, uint32_t size)
{
	if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) {
		close(fd);
		return;
	}
	char *map = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
	close(fd);
	if (map == MAP_FAILED)
		return;
	struct xkb_context *ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	if (ctx == NULL) {
		munmap(map, size);
		return;
	}
	struct xkb_keymap *keymap = xkb_keymap_new_from_string(ctx, map,
	    XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
	munmap(map, size);
	xkb_context_unref(ctx);
	if (keymap == NULL)
		return;
	if (g_menu_xkb_state != NULL)
		xkb_state_unref(g_menu_xkb_state);
	if (g_menu_keymap != NULL)
		xkb_keymap_unref(g_menu_keymap);
	g_menu_keymap = keymap;
	g_menu_xkb_state = xkb_state_new(keymap);
}

static void
menu_keyboard_enter(__unused void *data,
    __unused struct wl_keyboard *keyboard, __unused uint32_t serial,
    __unused struct wl_surface *surface, __unused struct wl_array *keys)
{
}

static void
menu_keyboard_leave(__unused void *data,
    __unused struct wl_keyboard *keyboard, __unused uint32_t serial,
    __unused struct wl_surface *surface)
{
	menu_repeat_stop();
}

static void
menu_keyboard_dispatch(xkb_keysym_t sym)
{
	const char *direction = NULL;
	switch (sym) {
	case XKB_KEY_Up:
		direction = "up";
		break;
	case XKB_KEY_Down:
		direction = "down";
		break;
	case XKB_KEY_Left:
		direction = "left";
		break;
	case XKB_KEY_Right:
		direction = "right";
		break;
	case XKB_KEY_Return:
	case XKB_KEY_KP_Enter:
		direction = "select";
		break;
	case XKB_KEY_space:
		direction = "toggle";
		break;
	case XKB_KEY_Escape:
		direction = "close";
		break;
	case XKB_KEY_BackSpace:
		direction = "backspace";
		break;
	default:
		break;
	}
	if (direction != NULL) {
		menu_navigate(direction);
		return;
	}
	uint32_t ch = xkb_keysym_to_utf32(sym);
	if (ch < 128 && isalnum((unsigned char)ch)) {
		char text[2] = { (char)ch, '\0' };
		menu_navigate(text);
	}
}

static bool
menu_key_repeats(xkb_keysym_t sym)
{
	if (sym == XKB_KEY_NoSymbol)
		return (false);
	const char *list = cow_config != NULL ? cow_config->menu_repeat_keys :
	    COW_CFG_DEFAULT_MENU_REPEAT_KEYS;
	if (list == NULL)
		return (false);

	const char *p = list;
	while (*p != '\0') {
		while (*p == ',' || isspace((unsigned char)*p))
			p++;
		const char *start = p;
		while (*p != '\0' && *p != ',' &&
		    !isspace((unsigned char)*p))
			p++;
		size_t len = (size_t)(p - start);
		if (len == 0)
			continue;
		char name[128];
		if (len >= sizeof(name))
			continue;
		memcpy(name, start, len);
		name[len] = '\0';
		xkb_keysym_t configured = xkb_keysym_from_name(name,
		    XKB_KEYSYM_CASE_INSENSITIVE);
		if (configured != XKB_KEY_NoSymbol && configured == sym)
			return (true);
	}
	return (false);
}

static void
menu_keyboard_key(__unused void *data, __unused struct wl_keyboard *keyboard,
    __unused uint32_t serial, __unused uint32_t time, uint32_t key,
    uint32_t state)
{
	if (state == WL_KEYBOARD_KEY_STATE_RELEASED) {
		if (g_menu_repeat_active && key == g_menu_repeat_key)
			menu_repeat_stop();
		return;
	}
	if (state != WL_KEYBOARD_KEY_STATE_PRESSED ||
	    g_menu_xkb_state == NULL || !cow_menu_is_open())
		return;
	menu_repeat_stop();
	xkb_keysym_t sym = xkb_state_key_get_one_sym(g_menu_xkb_state, key + 8);
	bool repeat = menu_key_repeats(sym);
	menu_keyboard_dispatch(sym);
	if (repeat && cow_menu_is_open()) {
		g_menu_repeat_active = true;
		g_menu_first_repeat = true;
		g_menu_repeat_key = key;
		g_menu_repeat_sym = sym;
		g_menu_last_fire_ms = mono_ms();
	}
}

static void
menu_keyboard_modifiers(__unused void *data,
    __unused struct wl_keyboard *keyboard, __unused uint32_t serial,
    uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group)
{
	if (g_menu_xkb_state != NULL)
		xkb_state_update_mask(g_menu_xkb_state, depressed, latched, locked,
		    0, 0, group);
}

static void
menu_keyboard_repeat_info(__unused void *data,
    __unused struct wl_keyboard *keyboard, __unused int32_t rate,
    __unused int32_t delay)
{
}

static const struct wl_keyboard_listener menu_keyboard_listener = {
	.keymap      = menu_keyboard_keymap,
	.enter       = menu_keyboard_enter,
	.leave       = menu_keyboard_leave,
	.key         = menu_keyboard_key,
	.modifiers   = menu_keyboard_modifiers,
	.repeat_info = menu_keyboard_repeat_info,
};

static void
menu_keyboard_destroy(void)
{
	menu_repeat_stop();
	if (g_menu_keyboard != NULL)
		wl_keyboard_release(g_menu_keyboard);
	if (g_menu_xkb_state != NULL)
		xkb_state_unref(g_menu_xkb_state);
	if (g_menu_keymap != NULL)
		xkb_keymap_unref(g_menu_keymap);
	g_menu_keyboard = NULL;
	g_menu_xkb_state = NULL;
	g_menu_keymap = NULL;
	g_menu_focus_requested = false;
}

/* Submenu hover dwell, in milliseconds. */
#define MENU_POPUP_DELAY_MS 200

static long
mono_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ((long)ts.tv_sec * 1000L + ts.tv_nsec / 1000000L);
}

static void
menu_repeat_stop(void)
{
	g_menu_repeat_active = false;
	g_menu_first_repeat = false;
	g_menu_repeat_key = 0;
	g_menu_repeat_sym = XKB_KEY_NoSymbol;
	g_menu_last_fire_ms = 0;
}

static long
menu_repeat_wait_ms(void)
{
	return (g_menu_first_repeat ? cow_config_repeat_delay_ms() :
		cow_config_repeat_interval_ms());
}

static void
menu_repeat_process(void)
{
	if (!g_menu_repeat_active || !cow_menu_is_open())
		return;
	if (!menu_key_repeats(g_menu_repeat_sym)) {
		menu_repeat_stop();
		return;
	}
	long now = mono_ms();
	if (now - g_menu_last_fire_ms < menu_repeat_wait_ms())
		return;

	xkb_keysym_t sym = g_menu_repeat_sym;
	g_menu_last_fire_ms = now;
	g_menu_first_repeat = false;
	menu_keyboard_dispatch(sym);
}

int
cow_menu_next_repeat_ms(void)
{
	if (!g_menu_repeat_active || !cow_menu_is_open())
		return (-1);
	long due = g_menu_last_fire_ms + menu_repeat_wait_ms();
	long delta = due - mono_ms();
	return (delta <= 0 ? 0 : (int)delta);
}

/* Extra state keyed by popup pointer. */
struct popup_ext {
	struct cow_menu_popup *popup;
	long		       hover_started_ms;
	int		       hover_item; /* -1 = none */
	bool		       hover_arrow_pending;
};
#define POPUP_EXT_MAX 16
static struct popup_ext g_popup_ext[POPUP_EXT_MAX];
static bool		g_hover_suppressed_until_pointer_moves;
static bool		g_menu_pointer_known;
static int		g_menu_pointer_x;
static int		g_menu_pointer_y;

static struct popup_ext *
ext_for(struct cow_menu_popup *p, bool create)
{
	for (int i = 0; i < POPUP_EXT_MAX; i++) {
		if (g_popup_ext[i].popup == p)
			return (&g_popup_ext[i]);
	}
	if (!create)
		return (NULL);
	for (int i = 0; i < POPUP_EXT_MAX; i++) {
		if (g_popup_ext[i].popup == NULL) {
			g_popup_ext[i].popup		= p;
			g_popup_ext[i].hover_item	= -1;
			g_popup_ext[i].hover_started_ms = 0;
			return (&g_popup_ext[i]);
		}
	}
	return (NULL);
}

static void
ext_release(struct cow_menu_popup *p)
{
	struct popup_ext *e = ext_for(p, false);
	if (e != NULL)
		memset(e, 0, sizeof(*e));
}

static void
hover_reset_all(void)
{
	for (int i = 0; i < POPUP_EXT_MAX; i++) {
		g_popup_ext[i].hover_started_ms = 0;
		g_popup_ext[i].hover_item	= -1;
		g_popup_ext[i].hover_arrow_pending = false;
	}
}

static bool
menu_pointer_position(int *x, int *y)
{
	if (cow_seat_get_pointer(x, y))
		return (true);
	if (cow_wm.has_raw_pointer) {
		*x = cow_wm.raw_pointer_x;
		*y = cow_wm.raw_pointer_y;
		return (true);
	}
	return (false);
}

static void
menu_pointer_baseline_reset(void)
{
	g_hover_suppressed_until_pointer_moves = true;
	hover_reset_all();
	g_menu_pointer_known = menu_pointer_position(&g_menu_pointer_x,
	    &g_menu_pointer_y);
}

/* Forward decl. */
static void popup_destroy(struct cow_menu_popup *p);

void
cow_menu_destroy_all(void)
{
	g_style_generation++;
	struct cow_menu *m, *tmp;
	if (cow_wm.menus.next != NULL) {
		wl_list_for_each_safe(m, tmp, &cow_wm.menus, link)
		    cow_menu_destroy(m);
	}
	cow_menu_close_all();
	if (cow_wm.menu_graveyard.next != NULL) {
		struct cow_menu_popup *p, *tmp_popup;
		wl_list_for_each_safe(p, tmp_popup, &cow_wm.menu_graveyard, link) {
			wl_list_remove(&p->link);
			popup_destroy(p);
		}
	}
	menu_keyboard_destroy();
	xfree(g_deferred_action);
	xfree(g_deferred_context_id);
	g_deferred_action = NULL;
	g_deferred_context_id = NULL;
	g_deferred_action_ready = false;
	menu_render_fini();
	menu_model_fini();
}

static bool
item_selectable(const struct cow_menu_item *it)
{
	return (it != NULL && (it->type == COW_MENU_ITEM_NORMAL ||
	    it->type == COW_MENU_ITEM_ACCEPT));
}

static int
popup_first_selectable(const struct cow_menu_popup *p)
{
	for (int idx = 0; idx < p->row_count; idx++) {
		if (item_selectable(p->rows[idx].item))
			return idx;
	}
	return -1;
}

static void
text_extents(const struct cow_menu *menu, const struct cow_menu_item *it,
    const struct cow_menu_style *style, bool bold, int *w_out, int *h_out)
{
	*w_out = 0;
	*h_out = 0;
	if (it == NULL || it->label == NULL || it->label[0] == '\0')
		return;
	cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32,
	    1, 1);
	cairo_t		*cr   = cairo_create(surf);
	PangoLayout	*lay  = pango_cairo_create_layout(cr);
	PangoFontDescription *fd =
	    pango_font_description_copy(menu_font(style));
	if (bold)
		pango_font_description_set_weight(fd, PANGO_WEIGHT_BOLD);
	pango_layout_set_font_description(lay, fd);
	pango_font_description_free(fd);

	char clean[512];
	int  underline;
	menu_label_resolve(menu, it, clean, sizeof(clean), &underline);
	pango_layout_set_text(lay, clean, -1);
	int w, h;
	pango_layout_get_pixel_size(lay, &w, &h);
	g_object_unref(lay);
	cairo_destroy(cr);
	cairo_surface_destroy(surf);
	*w_out = w;
	*h_out = h;
}

static struct cow_output *popup_output_for(const struct cow_menu_popup *,
    int, int);

static void
popup_layout(struct cow_menu_popup *p)
{
	const struct cow_menu_style *st = &p->style;
	int		      max_label_w = 0;
	int		      max_text_h  = 0;
	bool		      any_submenu = false;
	struct cow_menu_item *it;
	wl_list_for_each(it, &p->def->items, link)
	{
		if (!menu_item_visible(p->def, it))
			continue;
		if (it->type == COW_MENU_ITEM_SEPARATOR)
			continue;
		int tw, th;
		text_extents(p->def, it, st, it->type == COW_MENU_ITEM_TITLE,
		    &tw, &th);
		if (tw > max_label_w)
			max_label_w = tw;
		if (th > max_text_h)
			max_text_h = th;
		if (it->is_popup)
			any_submenu = true;
	}
	if (max_text_h <= 0)
		max_text_h = 12;
	int icon_gutter = menu_icon_gutter(p->def, st);
	int content_h = max_text_h;
	if (icon_gutter > 0 && st->icon_size > content_h)
		content_h = st->icon_size;
	/* Always reserve the arrow gutter so columns align whether or
	 * not any one item is a submenu link. */
	(void)any_submenu;
	int check_gutter = p->def->multi_select ? MENU_CHECK_GUTTER : 0;
	int text_w = check_gutter + icon_gutter + max_label_w +
	    MENU_ARROW_GUTTER;

	p->side_w = st->side_image != NULL || st->side_colour[3] > 0.0f ?
	    st->side_width : 0;
	p->side_image_w = 0;
	p->side_h = 0;
	if (st->side_image != NULL && cow_image_dimensions(st->side_image,
	    &p->side_image_w, &p->side_h) && p->side_image_w > p->side_w)
		p->side_w = p->side_image_w;
	int inner_w = text_w + st->padding_x * 2;
	int height  = st->border_width * 2;
	struct cow_output *out = popup_output_for(p->parent, p->x, p->y);
	p->output_width = out != NULL ? out->width : 0;
	p->output_height = out != NULL ? out->height : 0;
	int limit = out != NULL ? out->height : INT_MAX;
	if (p->above && out != NULL && p->bottom > out->y &&
	    p->bottom - out->y < limit)
		limit = p->bottom - out->y;
	int row_h = content_h + st->padding_y * 2;
	int count = wl_list_length(&p->def->items);
	xfree(p->rows);
	p->rows = xcalloc(count + 1, sizeof(*p->rows));
	p->row_count = 0;
	p->next_item = -1;
	int source_index = -1;
	wl_list_for_each(it, &p->def->items, link)
	{
		source_index++;
		if (source_index < p->first_item ||
		    !menu_item_visible(p->def, it))
			continue;
		p->rows[p->row_count++] =
		    (struct cow_menu_row){ it, source_index };
		height += menu_row_height(it, content_h, st);
	}

	/* Keep at least one real row so even unusually small outputs progress.
	 * Remove rows from the end until the continuation link fits too.
	 */
	if (!p->passive && height > limit && p->row_count > 1) {
		while (p->row_count > 1 && height + row_h > limit) {
			struct cow_menu_row *row = &p->rows[--p->row_count];
			height -= menu_row_height(row->item, content_h, st);
			p->next_item = row->source_index;
		}
		p->more = (struct cow_menu_item){
		    .type = COW_MENU_ITEM_NORMAL,
		    .label = "More…",
		    .action = p->def->name,
		    .is_popup = true,
		};
		p->rows[p->row_count++] =
		    (struct cow_menu_row){ &p->more, -1 };
		height += row_h;
		int more_w, more_h;
		text_extents(p->def, &p->more, st, false, &more_w, &more_h);
		if (more_w > max_label_w)
			inner_w += more_w - max_label_w;
	}
	p->item_h = content_h + st->padding_y * 2;
	p->width  = inner_w + p->side_w + st->border_width * 2;
	if (out != NULL && p->width > out->width)
		p->width = out->width;
	p->height = height;
	if (p->passive) {
		if (p->max_width > 0 && p->width > p->max_width)
			p->width = p->max_width;
		if (p->max_height > 0 && p->height > p->max_height)
			p->height = p->max_height;
	}
	if (p->selected >= p->row_count)
		p->selected = popup_first_selectable(p);
}

static struct cow_output *
popup_output_for(const struct cow_menu_popup *parent, int x, int y)
{
	struct cow_output *out = NULL;

	if (parent != NULL) {
		out = cow_output_at(parent->x, parent->y);
		if (out == NULL)
			out = cow_output_at(parent->x + parent->width / 2,
			    parent->y + parent->height / 2);
	}
	if (out == NULL)
		out = cow_output_at(x, y);
	if (out == NULL)
		out = cow_wm.current_output;

	return (out);
}

static void
popup_shift_chain(struct cow_menu_popup *popup, int dx)
{
	for (struct cow_menu_popup *p = popup; p != NULL; p = p->parent)
		p->x += dx;
}

static int
popup_chain_left(const struct cow_menu_popup *popup)
{
	int left = INT_MAX;

	for (const struct cow_menu_popup *p = popup; p != NULL; p = p->parent) {
		if (p->x < left)
			left = p->x;
	}

	return (left == INT_MAX ? 0 : left);
}

static void
popup_fit_to_output(struct cow_menu_popup *popup, int *x, int *y,
    struct cow_menu_popup *parent, struct cow_output *out)
{
	if (out == NULL)
		out = popup_output_for(parent, *x, *y);
	if (out == NULL)
		return;

	int right  = out->x + out->width;
	int bottom = out->y + out->height;
	if (popup->above && popup->bottom > out->y && popup->bottom < bottom)
		bottom = popup->bottom;

	if (parent != NULL && *x + popup->width > right) {
		int shift = *x + popup->width - right;
		popup_shift_chain(parent, -shift);
		*x -= shift;

		int left = popup_chain_left(parent);
		if (left < out->x) {
			int correction = out->x - left;
			popup_shift_chain(parent, correction);
			*x += correction;
		}
	}

	if (*x + popup->width > right)
		*x = right - popup->width;
	if (*x < out->x)
		*x = out->x;
	if (*y + popup->height > bottom)
		*y = bottom - popup->height;
	if (*y < out->y)
		*y = out->y;
}

/*
 * Render `text` inside the rect (x,y,w,h) on cairo surface `cs`.
 *
 *   align == 0   left-align (default)
 *   align == 1   centre horizontally
 *
 * A literal `&` in the text marks the following character as the
 * keyboard hot-key: the `&` is stripped and the marked character is
 * rendered underlined.
 */

void
cow_menu_popup_redraw(struct cow_menu_popup *popup)
{
	if (popup == NULL)
		return;
	popup->needs_redraw	  = true;
	cow_update_request(COW_UPDATE_MANAGE);
}

void
cow_menu_style_refresh(struct cow_menu *menu, bool geometry_changed)
{
	/* Passive popups resolve the new style on their next render. */
	g_style_generation++;
	cow_update_request(COW_UPDATE_MANAGE);
	if (!cow_menu_is_open())
		return;
	struct cow_menu_popup *p;
	wl_list_for_each(p, &cow_wm.open_menus, link)
	{
		if (menu == NULL || p->def == menu) {
			cow_menu_style_resolve(p->def, &p->style);
			p->needs_redraw = true;
		}
		if (geometry_changed)
			p->needs_layout = true;
	}
}

static struct cow_menu_popup *
popup_alloc(struct cow_menu *def)
{
	struct cow_menu_popup *p = xcalloc(1, sizeof(*p));
	p->def			 = def;
	p->selected		 = -1;
	p->child_item		 = -1;
	if (def->multi_select) {
		p->checked_count = wl_list_length(&def->items);
		if (p->checked_count > 0)
			p->checked = xcalloc(p->checked_count,
			    sizeof(*p->checked));
	}
	cow_menu_style_resolve(def, &p->style);
	p->style_generation = g_style_generation;
	return (p);
}

struct cow_menu_popup *
cow_menu_popup_open_passive(struct cow_menu *menu)
{
	struct cow_menu_popup *p = popup_alloc(menu);
	p->passive = true;
	p->needs_create = true;
	p->needs_layout = true;
	wl_list_init(&p->link);
	return p;
}

static void
popup_destroy(struct cow_menu_popup *p)
{
	if (p == NULL)
		return;
	if (p->buffer != NULL) {
		cow_shm_buffer_destroy(p->buffer);
		p->buffer = NULL;
	}
	if (p->node != NULL) {
		river_node_v1_destroy(p->node);
		p->node = NULL;
	}
	if (p->shell_surface != NULL) {
		river_shell_surface_v1_destroy(p->shell_surface);
		p->shell_surface = NULL;
	}
	if (p->surface != NULL) {
		wl_surface_destroy(p->surface);
		p->surface = NULL;
	}
	ext_release(p);
	if (!p->continuation)
		xfree(p->checked);
	xfree(p->rows);
	xfree(p);
}

void
cow_menu_popup_close(struct cow_menu_popup *popup)
{
	if (popup == NULL)
		return;
	if (popup->child != NULL) {
		cow_menu_popup_close(popup->child);
		popup->child = NULL;
	}
	if (popup->parent != NULL && popup->parent->child == popup)
		popup->parent->child = NULL;
	if (popup->parent != NULL && popup->parent->child_item >= 0)
		popup->parent->child_item = -1;
	if (popup->parent != NULL) {
		popup->parent->needs_redraw = true;
		cow_update_request(COW_UPDATE_MANAGE);
	}

	/* Defer surface/node teardown to the render hook. */
	wl_list_remove(&popup->link);
	popup->needs_destroy = true;
	wl_list_insert(cow_wm.menu_graveyard.prev, &popup->link);
	cow_update_request(COW_UPDATE_MANAGE);
}

static char *toggle_dismissed_menu;
static char *toggle_dismissed_view;

void
cow_menu_clear_toggle(void)
{
	xstrset(&toggle_dismissed_menu, NULL);
	xstrset(&toggle_dismissed_view, NULL);
}

void
cow_menu_close_all(void)
{
	cow_menu_clear_toggle();
	if (cow_wm.open_menus.next == NULL)
		return;
	while (!wl_list_empty(&cow_wm.open_menus)) {
		struct cow_menu_popup *p =
		    wl_container_of(cow_wm.open_menus.next, p, link);
		cow_menu_popup_close(p);
	}
	struct cow_seat *menu_seat = cow_wm.menu_context_seat;
	cow_wm.menu_context_view = NULL;
	cow_wm.menu_context_seat = NULL;
	menu_keyboard_destroy();
	g_menu_restore_pending = true;
	bool binding_view_live = g_menu_saved_binding_view == NULL ||
	    menu_view_is_live(g_menu_saved_binding_view);
	if (menu_seat != NULL)
		cow_keybinding_resume_context(menu_seat,
		    binding_view_live ?
			g_menu_saved_binding_context : 0,
		    binding_view_live ?
			g_menu_saved_binding_view : NULL);
	g_menu_saved_binding_view = NULL;
	g_hover_suppressed_until_pointer_moves = false;
	hover_reset_all();
	cow_update_request(COW_UPDATE_MANAGE);
}

/* A launcher receives the release after its press dismissed the menu.
 * Remember that dismissal for one toggle action from the same window.
 * The next input interaction or menu opening invalidates it.
 */
void
cow_menu_dismiss_for_window(struct cow_view *view)
{
	char *name = NULL;
	if (cow_menu_is_open() && view != NULL &&
	    view == cow_wm.menu_context_view) {
		struct cow_menu_popup *p = wl_container_of(
		    cow_wm.open_menus.next, p, link);
		if (p->toggle)
			name = xstrdup(p->def->name);
	}
	cow_menu_close_all();
	if (name != NULL) {
		toggle_dismissed_menu = name;
		xstrset(&toggle_dismissed_view, view->identifier);
	}
}

bool
cow_menu_toggle(struct cow_menu *menu, struct cow_view *view)
{
	bool dismissed = toggle_dismissed_menu != NULL && view != NULL &&
	    view->identifier != NULL && toggle_dismissed_view != NULL &&
	    strcmp(toggle_dismissed_menu, menu->name) == 0 &&
	    strcmp(toggle_dismissed_view, view->identifier) == 0;
	cow_menu_clear_toggle();
	if (cow_menu_is_open()) {
		struct cow_menu_popup *p = wl_container_of(
		    cow_wm.open_menus.next, p, link);
		if (p->def == menu) {
			cow_menu_close_all();
			return true;
		}
	}
	return dismissed;
}

void
cow_menu_apply_focus_restore(void)
{
	if (!g_menu_restore_pending || cow_menu_is_open())
		return;
	g_menu_restore_pending = false;
	struct cow_seat *seat = cow_seat_primary();
	if (cow_wm.pending_focus == NULL &&
	    menu_view_is_live(g_menu_restore_view) &&
	    !g_menu_restore_view->closed &&
	    cow_wm.focused_view == g_menu_restore_view && seat != NULL)
		cow_seat_focus_view_no_raise(seat, g_menu_restore_view);
	g_menu_restore_view = NULL;
}

bool
cow_menu_is_open(void)
{
	return (cow_wm.open_menus.next != NULL &&
	    !wl_list_empty(&cow_wm.open_menus));
}

struct cow_menu_popup *
cow_menu_popup_open(struct cow_menu *menu, int x, int y,
    struct cow_view *context_view, struct cow_menu_popup *parent,
    bool centre_title_on_position)
{
	if (parent == NULL)
		cow_menu_clear_toggle();
	if (menu == NULL)
		return (NULL);
	if (cow_wm.compositor == NULL || cow_wm.manager == NULL)
		return (NULL);

	struct cow_menu_popup *p = popup_alloc(menu);
	p->parent		 = parent;
	p->x = x;
	p->y = y;
	if (parent != NULL && parent->above) {
		p->above = true;
		p->bottom = parent->bottom;
	}
	if (parent != NULL && parent->def == menu &&
	    parent->selected >= 0 &&
	    parent->selected < parent->row_count &&
	    parent->rows[parent->selected].item == &parent->more) {
		p->continuation = true;
		p->first_item = parent->next_item;
		xfree(p->checked);
		p->checked = parent->checked;
		p->checked_count = parent->checked_count;
	}
	if (parent != NULL) {
		if (parent->child != NULL)
			cow_menu_popup_close(parent->child);
		parent->child = p;
		parent->child_item = parent->selected;
		parent->needs_redraw = true;
	} else {
		menu_pointer_baseline_reset();
		cow_wm.menu_context_view = context_view;
		cow_wm.menu_context_seat = cow_wm.current_interaction_seat;
		if (cow_wm.menu_context_seat == NULL)
			cow_wm.menu_context_seat = cow_seat_primary();
		if (cow_wm.menu_context_seat != NULL) {
			g_menu_saved_binding_context =
			    cow_wm.menu_context_seat->binding_context;
			g_menu_saved_binding_view =
			    cow_wm.menu_context_seat->binding_context_view;
			cow_keybinding_suspend_context(
			    cow_wm.menu_context_seat);
		}
		g_menu_restore_view = cow_wm_effective_focus();
		g_menu_restore_pending = false;
		g_menu_focus_requested = false;
	}

	popup_layout(p);
	if (parent == NULL || p->continuation)
		p->selected = popup_first_selectable(p);
	struct cow_output *out = popup_output_for(parent, x, y);

	if (parent == NULL && centre_title_on_position) {
		x -= p->width / 2;
		y -= p->style.border_width + p->item_h / 2;
	}
	popup_fit_to_output(p, &x, &y, parent, out);
	p->x = x;
	p->y = y;

	wl_list_insert(cow_wm.open_menus.prev, &p->link);
	(void)ext_for(p, true);

	p->needs_create		  = true;
	cow_update_request(COW_UPDATE_MANAGE);

	return (p);
}

struct cow_menu_popup *
cow_menu_popup_open_above(struct cow_menu *menu, int x, int bottom,
    struct cow_view *context_view)
{
	struct cow_menu_popup *p = cow_menu_popup_open(menu, x, bottom,
	    context_view, NULL, false);
	if (p == NULL)
		return NULL;
	p->above = true;
	p->bottom = bottom;
	popup_layout(p);
	p->y = bottom - p->height;
	popup_fit_to_output(p, &p->x, &p->y, NULL, NULL);
	return p;
}

struct cow_menu_popup *
cow_menu_popup_open_centered(struct cow_menu *menu, int cx, int cy,
    struct cow_view *context_view)
{
	cow_menu_clear_toggle();
	if (menu == NULL)
		return (NULL);
	struct cow_menu_popup *p = popup_alloc(menu);
	p->x = cx;
	p->y = cy;
	menu->typeahead_query[0] = '\0';
	menu_pointer_baseline_reset();
	cow_wm.menu_context_view = context_view;
	cow_wm.menu_context_seat = cow_wm.current_interaction_seat;
	if (cow_wm.menu_context_seat == NULL)
		cow_wm.menu_context_seat = cow_seat_primary();
	if (cow_wm.menu_context_seat != NULL) {
		g_menu_saved_binding_context =
		    cow_wm.menu_context_seat->binding_context;
		g_menu_saved_binding_view =
		    cow_wm.menu_context_seat->binding_context_view;
		cow_keybinding_suspend_context(cow_wm.menu_context_seat);
	}
	g_menu_restore_view = cow_wm_effective_focus();
	g_menu_restore_pending = false;
	g_menu_focus_requested = false;
	p->keep_centered = true;

	popup_layout(p);
	p->selected = popup_first_selectable(p);
	struct cow_output *out = popup_output_for(NULL, cx, cy);
	int x = cx - p->width / 2;
	int y = cy - p->height / 2;
	popup_fit_to_output(p, &x, &y, NULL, out);
	p->x = x;
	p->y = y;

	wl_list_insert(cow_wm.open_menus.prev, &p->link);
	(void)ext_for(p, true);
	p->needs_create = true;
	cow_update_request(COW_UPDATE_MANAGE);
	return (p);
}

struct cow_menu_popup *
cow_menu_popup_open_on_output(struct cow_menu *menu, struct cow_output *output,
    struct cow_view *context_view)
{
	if (output == NULL)
		output = cow_wm.current_output;
	int cx = 0;
	int cy = 0;
	if (output != NULL) {
		cx = output->usable_area.x + output->usable_area.width / 2;
		cy = output->usable_area.y + output->usable_area.height / 2;
	}
	return cow_menu_popup_open_centered(menu, cx, cy, context_view);
}

static void
popup_materialise(struct cow_menu_popup *p)
{
	if (p == NULL || !p->needs_create)
		return;
	p->needs_create = false;

	p->surface = wl_compositor_create_surface(cow_wm.compositor);
	if (p->surface == NULL)
		return;
	if (p->passive) {
		struct wl_region *region =
		    wl_compositor_create_region(cow_wm.compositor);
		if (region == NULL)
			return;
		wl_surface_set_input_region(p->surface, region);
		wl_region_destroy(region);
	}
	p->shell_surface = river_window_manager_v1_get_shell_surface(
	    cow_wm.manager, p->surface);
	if (p->shell_surface == NULL)
		return;
	p->node = river_shell_surface_v1_get_node(p->shell_surface);

	p->buffer = cow_shm_buffer_create(p->width, p->height);
	if (p->buffer == NULL)
		return;

	menu_render_popup(p);
	river_node_v1_set_position(p->node, p->x, p->y);
	river_node_v1_place_top(p->node);

	cow_shm_buffer_attach(p->buffer, p->surface);
	river_shell_surface_v1_sync_next_commit(p->shell_surface);
	wl_surface_commit(p->surface);
	p->committed	= true;
	if (p->parent == NULL && !p->passive)
		cow_update_request(COW_UPDATE_MANAGE);
}

static void
popup_recommit(struct cow_menu_popup *p)
{
	if (p == NULL || p->buffer == NULL || p->surface == NULL ||
	    p->shell_surface == NULL)
		return;
	menu_render_popup(p);
	cow_shm_buffer_attach(p->buffer, p->surface);
	river_shell_surface_v1_sync_next_commit(p->shell_surface);
	wl_surface_commit(p->surface);
}

static void
popup_apply_relayout(struct cow_menu_popup *p)
{
	if (p == NULL || !p->needs_layout)
		return;
	if (p->child != NULL)
		cow_menu_popup_close(p->child);
	int old_width = p->width;
	int old_height = p->height;
	int old_item_h = p->item_h;
	int old_centre_x = p->x + old_width / 2;
	int old_centre_y = p->y + old_height / 2;
	struct cow_menu_row *old_rows = p->rows;
	int old_count = p->row_count;
	int old_next = p->next_item;
	p->rows = NULL;
	popup_layout(p);
	if (p->buffer != NULL &&
	    (p->buffer->width != p->width || p->buffer->height != p->height)) {
		struct cow_shm_buffer *replacement =
		    cow_shm_buffer_create(p->width, p->height);
		if (replacement == NULL) {
			p->width = old_width;
			p->height = old_height;
			p->item_h = old_item_h;
			xfree(p->rows);
			p->rows = old_rows;
			p->row_count = old_count;
			p->next_item = old_next;
			return;
		}
		cow_shm_buffer_destroy(p->buffer);
		p->buffer = replacement;
	}
	xfree(old_rows);
	if (p->keep_centered) {
		p->x = old_centre_x - p->width / 2;
		p->y = old_centre_y - p->height / 2;
	}
	if (p->above && p->parent == NULL)
		p->y = p->bottom - p->height;
	p->needs_layout = false;
	p->needs_redraw = true;
}

static void
popup_refit_position(struct cow_menu_popup *p)
{
	if (p == NULL)
		return;
	if (p->parent == NULL) {
		int x = p->x;
		int y = p->y;
		popup_fit_to_output(p, &x, &y, NULL, NULL);
		p->x = x;
		p->y = y;
		return;
	}
	struct cow_menu_popup *parent = p->parent;
	const struct cow_menu_style *st = &parent->style;
	int y = parent->y + st->border_width;
	int idx = 0;
	struct cow_menu_item *it;
	for (int row = 0; row < parent->row_count; row++) {
		it = parent->rows[row].item;
		if (idx >= parent->child_item)
			break;
		y += menu_row_height(it,
		    parent->item_h - st->padding_y * 2, st);
		idx++;
	}
	int x = parent->x + parent->width - 5;
	popup_fit_to_output(p, &x, &y, parent, NULL);
	p->x = x;
	p->y = y;
}

static void
popup_commit(struct cow_menu_popup *p)
{
	if (p->needs_create) {
		popup_materialise(p);
		return;
	}
	if (p->needs_redraw) {
		popup_recommit(p);
		p->needs_redraw = false;
	}
	if (p->node != NULL) {
		river_node_v1_set_position(p->node, p->x, p->y);
		river_node_v1_place_top(p->node);
	}
}

void
cow_menu_popup_render_passive(struct cow_menu_popup *p,
    struct cow_output *out, int x, int y, bool centred)
{
	if (p == NULL || !p->passive || out == NULL || out->width <= 0 ||
	    out->height <= 0 || cow_wm.compositor == NULL || cow_wm.manager == NULL)
		return;
	if (p->style_generation != g_style_generation ||
	    p->max_width != out->width || p->max_height != out->height) {
		cow_menu_style_resolve(p->def, &p->style);
		p->style_generation = g_style_generation;
		p->max_width = out->width;
		p->max_height = out->height;
		p->needs_layout = true;
	}
	popup_apply_relayout(p);
	if (centred) {
		x -= p->width / 2;
		y -= p->height / 2;
	}
	popup_fit_to_output(p, &x, &y, NULL, out);
	p->x = x;
	p->y = y;
	popup_commit(p);
}

void
cow_menu_render_all(void)
{
	bool destroyed = false;

	/* Destroy popups whose close was deferred to the render hook. */
	if (cow_wm.menu_graveyard.next != NULL) {
		struct cow_menu_popup *gp, *gtmp;
		wl_list_for_each_safe(gp, gtmp, &cow_wm.menu_graveyard, link)
		{
			wl_list_remove(&gp->link);
			if (!gp->passive)
				destroyed = true;
			popup_destroy(gp);
		}
	}
	if (destroyed && g_deferred_action != NULL) {
		g_deferred_action_ready = true;
		cow_update_request(COW_UPDATE_MANAGE);
	}

	if (!cow_menu_is_open())
		return;
	struct cow_menu_popup *p;
	wl_list_for_each(p, &cow_wm.open_menus, link)
	{
		struct cow_output *out =
		    popup_output_for(p->parent, p->x, p->y);
		if (out != NULL && (p->output_width != out->width ||
		    p->output_height != out->height))
			p->needs_layout = true;
		popup_apply_relayout(p);
	}
	wl_list_for_each(p, &cow_wm.open_menus, link)
	{
		popup_refit_position(p);
	}
	wl_list_for_each(p, &cow_wm.open_menus, link)
	{
		popup_commit(p);
	}
}

/* Find which popup the pointer is over (deepest-child first). */
static struct cow_menu_popup *
popup_under(int px_x, int px_y)
{
	struct cow_menu_popup *match = NULL;
	struct cow_menu_popup *p;
	wl_list_for_each(p, &cow_wm.open_menus, link)
	{
		if (px_x >= p->x && px_x < p->x + p->width && px_y >= p->y &&
		    px_y < p->y + p->height) {
			match = p; /* keep going to prefer later (child) */
		}
	}
	return (match);
}

/* Return the item under the pointer, or -1. */
static int
item_under(const struct cow_menu_popup *p, int px_x, int px_y)
{
	const struct cow_menu_style *st	    = &p->style;
	int			     x	    = p->x + st->border_width;
	int			     innerw = p->width - st->border_width * 2;
	if (px_x < x || px_x >= x + innerw)
		return (-1);
	int		      y	  = p->y + st->border_width;
	int		      idx = 0;
	struct cow_menu_item *it;
	for (int row = 0; row < p->row_count; row++) {
		it = p->rows[row].item;
		int rh = menu_row_height(it, p->item_h - st->padding_y * 2, st);
		if (px_y >= y && px_y < y + rh)
			return (idx);
		y += rh;
		idx++;
	}
	return (-1);
}

static struct cow_menu_item *
item_at_index(const struct cow_menu_popup *p, int idx)
{
	return idx >= 0 && idx < p->row_count ? p->rows[idx].item : NULL;
}

static bool
popup_is_ancestor_of(const struct cow_menu_popup *ancestor,
    const struct cow_menu_popup *popup)
{
	for (const struct cow_menu_popup *p = popup; p != NULL; p = p->parent) {
		if (p == ancestor)
			return (true);
	}
	return (false);
}

static void
popup_close_child_if_unrelated(struct cow_menu_popup *p,
    struct cow_menu_popup *over)
{
	if (p == NULL || p->needs_destroy || p->child == NULL)
		return;
	if (over == NULL)
		return;
	if (popup_is_ancestor_of(p->child, over))
		return;
	if (over == p && p->selected == p->child_item) {
		struct cow_menu_item *it = item_at_index(p, p->selected);
		if (it != NULL && it->is_popup)
			return;
	}
	cow_menu_popup_close(p->child);
}

static void
dispatch_action_with_context(const char *action, struct cow_view *view,
    bool pick_if_no_context, struct cow_seat *menu_seat)
{
	if (action == NULL)
		return;
	char *picked_action = NULL;
	if ((view == NULL || view->closed) && pick_if_no_context) {
		xasprintf(&picked_action, "pick-window { %s }", action);
		action = picked_action;
	}

	struct cmd_list *cmdlist = NULL;
	char		*cause	 = NULL;
	if (cmd_string_parse(action, &cmdlist, NULL, 0, &cause) != 0) {
		if (cause != NULL) {
			cow_log_error("menu command: %s", cause);
			xfree(cause);
		}
		xfree(picked_action);
		return;
	}
	if (cmdlist == NULL) {
		xfree(picked_action);
		return;
	}

	struct cmd_q *cmdq = cmdq_new();
	cmdq->client_fd	   = -1;
	if (view != NULL && !view->closed)
		cmdq_set_default_target(cmdq, view, view->desk, view->output);
	struct cow_seat *old_seat = cow_wm.current_interaction_seat;
	cow_wm.current_interaction_seat =
	    (menu_seat != NULL && !menu_seat->removed) ? menu_seat : NULL;
	cmdq_run(cmdq, cmdlist);
	cow_wm.current_interaction_seat = old_seat;
	cmd_list_free(cmdlist);
	cmdq_free(cmdq);
	xfree(picked_action);
}

static struct cow_seat *
seat_by_name(uint32_t name)
{
	struct cow_seat *seat;
	wl_list_for_each(seat, &cow_wm.seats, wm_link)
	{
		if (!seat->removed && seat->wl_seat_name == name)
			return (seat);
	}
	return (NULL);
}

static void
menu_defer_action(struct cow_menu_popup *p, const char *action)
{
	xfree(g_deferred_action);
	xfree(g_deferred_context_id);
	g_deferred_action = xstrdup(action);
	g_deferred_context_id = cow_wm.menu_context_view != NULL &&
	    cow_wm.menu_context_view->identifier != NULL ?
	    xstrdup(cow_wm.menu_context_view->identifier) : NULL;
	g_deferred_pick_context = p->pick_target_on_action;
	g_deferred_seat_name = cow_wm.menu_context_seat != NULL ?
	    cow_wm.menu_context_seat->wl_seat_name : 0;
	g_deferred_action_ready = false;
	cow_menu_close_all();
}

static void
menu_multi_toggle(struct cow_menu_popup *p, int idx)
{
	struct cow_menu_item *it = item_at_index(p, idx);
	if (it == NULL || it->type != COW_MENU_ITEM_NORMAL || it->is_popup ||
	    idx < 0)
		return;
	int source = p->rows[idx].source_index;
	if (source < 0 || (size_t)source >= p->checked_count)
		return;
	p->checked[source] = !p->checked[source];
	cow_menu_popup_redraw(p);
}

static void
menu_multi_accept(struct cow_menu_popup *p)
{
	size_t total = 1;
	size_t count = 0;
	int idx = 0;
	struct cow_menu_item *it;
	wl_list_for_each(it, &p->def->items, link)
	{
		if ((size_t)idx < p->checked_count && p->checked[idx] &&
		    it->type == COW_MENU_ITEM_NORMAL && !it->is_popup &&
		    it->action != NULL) {
			total += strlen(it->action) + (count == 0 ? 0 : 3);
			count++;
		}
		idx++;
	}
	if (count == 0) {
		cow_menu_close_all();
		return;
	}

	char *actions = xmalloc(total);
	char *dst = actions;
	count = 0;
	idx = 0;
	wl_list_for_each(it, &p->def->items, link)
	{
		if ((size_t)idx < p->checked_count && p->checked[idx] &&
		    it->type == COW_MENU_ITEM_NORMAL && !it->is_popup &&
		    it->action != NULL) {
			if (count++ != 0) {
				memcpy(dst, " ; ", 3);
				dst += 3;
			}
			size_t len = strlen(it->action);
			memcpy(dst, it->action, len);
			dst += len;
		}
		idx++;
	}
	*dst = '\0';
	menu_defer_action(p, actions);
	xfree(actions);
}

void
cow_menu_run_deferred_action(void)
{
	if (!g_deferred_action_ready || g_deferred_action == NULL)
		return;
	struct cow_seat *seat = seat_by_name(g_deferred_seat_name);
	if (!cow_pointer_op_finish_menu_select(seat))
		return;

	char *action = g_deferred_action;
	char *context_id = g_deferred_context_id;
	bool pick_context = g_deferred_pick_context;
	g_deferred_action = NULL;
	g_deferred_context_id = NULL;
	g_deferred_action_ready = false;
	g_deferred_pick_context = false;
	g_deferred_seat_name = 0;

	struct cow_view *context = context_id != NULL ?
	    cow_view_find_by_identifier(context_id) : NULL;
	if (seat != NULL)
		seat->attach_next_pointer_op = true;
	dispatch_action_with_context(action, context, pick_context, seat);
	if (seat != NULL)
		seat->attach_next_pointer_op = false;
	xfree(context_id);
	xfree(action);
}

static void
dispatch_item(struct cow_menu_popup *p, struct cow_menu_item *it)
{
	if (it == NULL)
		return;
	if (it->type == COW_MENU_ITEM_ACCEPT) {
		if (p->def->multi_select)
			menu_multi_accept(p);
		return;
	}
	if (it->action == NULL)
		return;
	if (it->is_popup) {
		struct cow_menu *sub = cow_menu_find(it->action);
		if (sub == NULL)
			return;
		const struct cow_menu_style *st	 = &p->style;
		struct cow_menu_item	    *iter;
		int			     y = p->y + st->border_width;
		int			     opener_idx = 0;
		for (int row = 0; row < p->row_count; row++) {
			iter = p->rows[row].item;
			if (iter == it)
				break;
			y += menu_row_height(iter,
			    p->item_h - st->padding_y * 2, st);
			opener_idx++;
		}
		int x = p->x + p->width - 5;
		struct cow_menu_popup *child =
		    cow_menu_popup_open(sub, x, y, cow_wm.menu_context_view, p,
			false);
		if (child != NULL) {
			p->child_item = opener_idx;
			child->pick_target_on_action =
			    p->pick_target_on_action || it->popup_pick_context;
		}
		return;
	}
	if (p->def->multi_select) {
		int idx = 0;
		struct cow_menu_item *iter;
		for (int row = 0; row < p->row_count; row++) {
			iter = p->rows[row].item;
			if (iter == it) {
				menu_multi_toggle(p, idx);
				return;
			}
			idx++;
		}
		return;
	}

	menu_defer_action(p, it->action);
}

static void
keyboard_submenu_process(void)
{
	if (!g_hover_suppressed_until_pointer_moves)
		return;

	long now = mono_ms();
	struct cow_menu_popup *p;
	wl_list_for_each(p, &cow_wm.open_menus, link)
	{
		struct popup_ext *e = ext_for(p, false);
		if (e == NULL || !e->hover_arrow_pending ||
		    now - e->hover_started_ms < MENU_POPUP_DELAY_MS)
			continue;
		e->hover_arrow_pending = false;
		if (p->selected != e->hover_item || p->child != NULL)
			continue;
		struct cow_menu_item *it = item_at_index(p, p->selected);
		if (it != NULL && it->is_popup)
			dispatch_item(p, it);
	}
}

bool
cow_menu_process_input(void)
{
	if (!cow_menu_is_open())
		return (false);
	menu_repeat_process();

	struct cow_menu_popup *root = wl_container_of(cow_wm.open_menus.next,
	    root, link);
	if (!g_menu_focus_requested && root->shell_surface != NULL &&
	    cow_wm.menu_context_seat != NULL) {
		if (g_menu_keyboard == NULL && cow_wm.wl_seat_raw != NULL &&
		    cow_wm.wl_seat_has_keyboard) {
			g_menu_keyboard = wl_seat_get_keyboard(cow_wm.wl_seat_raw);
			if (g_menu_keyboard != NULL)
				wl_keyboard_add_listener(g_menu_keyboard,
				    &menu_keyboard_listener, NULL);
		}
		river_seat_v1_focus_shell_surface(
		    cow_wm.menu_context_seat->river_seat, root->shell_surface);
		g_menu_focus_requested = true;
	}

	int  px_x = 0;
	int  px_y = 0;
	bool have = menu_pointer_position(&px_x, &px_y);

	/* An unchanged pointer must not overwrite keyboard selection. */
	bool pointer_moved = have && g_menu_pointer_known &&
	    (g_menu_pointer_x != px_x || g_menu_pointer_y != px_y);
	if (have) {
		g_menu_pointer_x = px_x;
		g_menu_pointer_y = px_y;
		g_menu_pointer_known = true;
	}
	if (pointer_moved) {
		g_hover_suppressed_until_pointer_moves = false;
		hover_reset_all();
	}
	keyboard_submenu_process();

	struct cow_menu_popup *over = have ? popup_under(px_x, px_y) : NULL;

	if (pointer_moved && over != NULL) {
		struct cow_menu_popup *popups[POPUP_EXT_MAX];
		int		       n = 0;
		struct cow_menu_popup *p;
		wl_list_for_each(p, &cow_wm.open_menus, link)
		{
			if (n < (int)nitems(popups))
				popups[n++] = p;
		}

		for (int i = 0; i < n; i++) {
			p = popups[i];
			int want = (p == over) ? item_under(p, px_x, px_y) :
						 -1;
			if (p->child != NULL &&
			    popup_is_ancestor_of(p->child, over))
				want = p->selected;
			if (want != p->selected) {
				p->selected = want;
				p->needs_redraw		  = true;
				cow_update_request(COW_UPDATE_MANAGE);
			}
		}

		for (int i = 0; i < n; i++)
			popup_close_child_if_unrelated(popups[i], over);
	}

	if (!g_hover_suppressed_until_pointer_moves && over != NULL &&
	    over->selected >= 0) {
		struct cow_menu_item *it  = item_at_index(over,
		     over->selected);
		struct popup_ext     *e	  = ext_for(over, true);
		long		      now = mono_ms();
		if (it != NULL && it->is_popup) {
			e->hover_arrow_pending = false;
			if (e->hover_item != over->selected) {
				e->hover_item	    = over->selected;
				e->hover_started_ms = now;
			} else if (now - e->hover_started_ms >=
				MENU_POPUP_DELAY_MS &&
			    over->child == NULL) {
				dispatch_item(over, it);
			}
			cow_update_request(COW_UPDATE_MANAGE);
		} else if (e != NULL) {
			e->hover_item	    = -1;
			e->hover_started_ms = 0;
			e->hover_arrow_pending = false;
		}
	}

	struct cow_seat *seat = cow_seat_primary();
	if (seat != NULL && seat->menu_click_pending) {
		bool released = seat->menu_click_released;
		seat->menu_click_pending = false;
		seat->menu_click_released = false;
		seat->menu_click_button = 0;
		if (over == NULL) {
			cow_menu_close_all();
			return (true);
		}
		int idx = item_under(over, px_x, px_y);
		if (idx < 0) {
			cow_menu_close_all();
			return (true);
		}
		struct cow_menu_item *it = item_at_index(over, idx);
		if (item_selectable(it)) {
			/* A fast click may already have released before this pass. */
			if (!released)
				cow_pointer_op_start_menu_select(seat);
			dispatch_item(over, it);
		} else if (it != NULL && it->is_popup) {
			dispatch_item(over, it);
		}
	}

	return (true);
}

static struct cow_menu_popup *
deepest_open(void)
{
	struct cow_menu_popup *p, *deepest = NULL;
	wl_list_for_each(p, &cow_wm.open_menus, link) deepest = p;
	return (deepest);
}

static void
nav_move(struct cow_menu_popup *p, int step)
{
	int n = p->row_count;
	if (n == 0)
		return;
	int idx = p->selected;
	for (int tries = 0; tries < n; tries++) {
		idx += step;
		if (idx < 0)
			idx = n - 1;
		else if (idx >= n)
			idx = 0;
		struct cow_menu_item *it = item_at_index(p, idx);
		if (item_selectable(it)) {
			p->selected = idx;
			struct popup_ext *e = ext_for(p, true);
			if (e != NULL) {
				e->hover_item = idx;
				e->hover_started_ms = mono_ms();
				e->hover_arrow_pending = it->is_popup &&
				    p->child == NULL;
			}
			cow_menu_popup_redraw(p);
			return;
		}
	}
}

static bool
nav_hotkey(struct cow_menu_popup *p, int key)
{
	if (p == NULL || key < 0)
		return (false);
	int		      idx = 0;
	struct cow_menu_item *it;
	for (int row = 0; row < p->row_count; row++) {
		it = p->rows[row].item;
		if (item_selectable(it) &&
		    menu_auto_hotkey_for(p->def, it) == key) {
			p->selected = idx;
			cow_menu_popup_redraw(p);
			dispatch_item(p, it);
			return (true);
		}
		idx++;
	}
	return (false);
}

static void
nav_typeahead_match(struct cow_menu_popup *p)
{
	/* Search the original definition, not just this continuation page. */
	while (p->continuation)
		p = p->parent;
	if (p->child != NULL)
		cow_menu_popup_close(p->child);
	p->first_item = 0;
	p->selected = -1;
	p->needs_layout = true;
	popup_apply_relayout(p);
	p->selected = popup_first_selectable(p);
	cow_menu_popup_redraw(p);
}

static bool
nav_number(struct cow_menu_popup *p, int key)
{
	int wanted = key == '0' ? 10 : key - '0';
	int number = 0;
	int idx = 0;
	struct cow_menu_item *it;
	for (int row = 0; row < p->row_count; row++) {
		it = p->rows[row].item;
		if (item_selectable(it) &&
		    menu_explicit_hotkey(it->label) == key) {
			p->selected = idx;
			dispatch_item(p, it);
			return (true);
		}
		idx++;
	}

	idx = 0;
	for (int row = 0; row < p->row_count; row++) {
		it = p->rows[row].item;
		if (item_selectable(it) &&
		    ++number == wanted) {
			p->selected = idx;
			dispatch_item(p, it);
			return (true);
		}
		idx++;
	}
	return (false);
}

static void
menu_navigate(const char *direction)
{
	if (!cow_menu_is_open() || direction == NULL)
		return;
	struct cow_menu_popup *p = deepest_open();
	if (p == NULL)
		return;

	g_hover_suppressed_until_pointer_moves = true;
	hover_reset_all();

	if (strcmp(direction, "up") == 0) {
		nav_move(p, -1);
	} else if (strcmp(direction, "down") == 0) {
		nav_move(p, 1);
	} else if (strcmp(direction, "right") == 0) {
		struct cow_menu_item *it = item_at_index(p, p->selected);
		if (it != NULL && it->is_popup)
			dispatch_item(p, it);
	} else if (strcmp(direction, "left") == 0) {
		if (p->parent != NULL)
			cow_menu_popup_close(p);
	} else if (strcmp(direction, "select") == 0) {
		if (p->def->multi_select)
			menu_multi_accept(p);
		else {
			struct cow_menu_item *it =
			    item_at_index(p, p->selected);
			if (it != NULL)
				dispatch_item(p, it);
		}
	} else if (strcmp(direction, "toggle") == 0) {
		if (p->def->multi_select)
			menu_multi_toggle(p, p->selected);
	} else if (strcmp(direction, "close") == 0) {
		cow_menu_close_all();
	} else if (p->def->typeahead && strcmp(direction, "backspace") == 0) {
		size_t len = strlen(p->def->typeahead_query);
		if (len > 0)
			p->def->typeahead_query[len - 1] = '\0';
		nav_typeahead_match(p);
	} else if (direction[0] != '\0' && direction[1] == '\0') {
		int key = menu_hotkey_fold((unsigned char)direction[0]);
		if (p->def->numbered && isdigit((unsigned char)key)) {
			(void)nav_number(p, key);
		} else if (p->def->typeahead && isalnum((unsigned char)key)) {
			size_t len = strlen(p->def->typeahead_query);
			if (len + 1 < sizeof(p->def->typeahead_query)) {
				p->def->typeahead_query[len] = (char)key;
				p->def->typeahead_query[len + 1] = '\0';
			}
			nav_typeahead_match(p);
		} else {
			(void)nav_hotkey(p, key);
		}
	}
}
