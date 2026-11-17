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

/* Owns named menu definitions, style resolution and label/search policy. */
#include <ctype.h>
#include <string.h>
#include "cow/compat.h"
#include "cow/config.h"
#include "cow/colour.h"
#include "cow/memory.h"
#include "cow/menu.h"
#include "cow/wm.h"
#include "menu_internal.h"

static struct cow_menu_style g_default_style;
static bool g_default_style_inited;

void
cow_menu_style_default(struct cow_menu_style *s)
{
	if (s == NULL)
		return;
	memset(s->selection_bg, 0, sizeof(s->selection_bg));
	memset(s->selection_fg, 0, sizeof(s->selection_fg));
	memset(s->popup_colour, 0, sizeof(s->popup_colour));
	s->popup_solid = false;
	s->separator_short = false;
	s->separator_width = 2;
	cow_colour_convert(s->bg, 0xbebebe);
	s->fg[0]	= 0.00f;
	s->fg[1]	= 0.00f;
	s->fg[2]	= 0.00f;
	s->fg[3]	= 1.0f;
	cow_colour_convert(s->title_bg, 0xbebebe);
	s->title_fg[0] = 0.00f;
	s->title_fg[1] = 0.00f;
	s->title_fg[2] = 0.00f;
	s->title_fg[3] = 1.0f;
	s->separator[0] = 0.40f;
	s->separator[1] = 0.40f;
	s->separator[2] = 0.40f;
	s->separator[3] = 1.0f;
	s->disabled[0] = 0.40f;
	s->disabled[1] = 0.40f;
	s->disabled[2] = 0.40f;
	s->disabled[3] = 1.0f;
	cow_colour_convert(s->border, 0x000000);
	s->bg_gradient.mode	       = COW_GRADIENT_NONE;
	s->title_bg_gradient.mode      = COW_GRADIENT_NONE;
	s->border_width		       = 0;
	s->border_relief	       = COW_MENU_RELIEF_FLAT;
	s->padding_x		       = 6;
	s->padding_y		       = 2;
	s->icon_size		       = 16;
	s->icon_gap		       = 4;
	s->font			       = NULL;
	s->side_width		       = 24;
	memset(s->side_colour, 0, sizeof(s->side_colour));
	s->side_image		       = NULL;
	const char *xdg = getenv("XDG_CONFIG_HOME");
	const char *home = getenv("HOME");
	if (xdg != NULL && xdg[0] != '\0')
		xasprintf(&s->icon_path, "%s/cow/icons", xdg);
	else if (home != NULL && home[0] != '\0')
		xasprintf(&s->icon_path, "%s/.config/cow/icons", home);
	else
		s->icon_path = xstrdup("icons");
	s->title_underlines	       = 2;
	s->automatic_hotkeys	       = true;
	s->selection_relief	       = COW_MENU_SELECTION_RELIEF_RAISED;
}

static const struct cow_menu_style *
global_style(void)
{
	if (cow_config != NULL)
		return (&cow_config->menu_style);
	if (!g_default_style_inited) {
		cow_menu_style_default(&g_default_style);
		g_default_style_inited = true;
	}
	return (&g_default_style);
}

void
cow_menu_style_resolve(const struct cow_menu *menu, struct cow_menu_style *out)
{
	if (out == NULL)
		return;
	*out = *global_style();
	if (menu == NULL)
		return;
	uint32_t fields = menu->style_overrides;
#define APPLY(field, member)                                                   \
	do {                                                                     \
		if ((fields & (field)) != 0)                                      \
			memcpy(&out->member, &menu->style.member,                    \
			    sizeof(out->member));                                    \
	} while (0)
	APPLY(COW_MENU_STYLE_SELECTION_BG, selection_bg);
	APPLY(COW_MENU_STYLE_SELECTION_FG, selection_fg);
	APPLY(COW_MENU_STYLE_POPUP_COLOUR, popup_colour);
	APPLY(COW_MENU_STYLE_POPUP_SOLID, popup_solid);
	APPLY(COW_MENU_STYLE_SEPARATOR_SHORT, separator_short);
	APPLY(COW_MENU_STYLE_SEPARATOR_WIDTH, separator_width);
	APPLY(COW_MENU_STYLE_BG, bg);
	APPLY(COW_MENU_STYLE_FG, fg);
	APPLY(COW_MENU_STYLE_TITLE_BG, title_bg);
	APPLY(COW_MENU_STYLE_TITLE_FG, title_fg);
	APPLY(COW_MENU_STYLE_SEPARATOR, separator);
	APPLY(COW_MENU_STYLE_DISABLED, disabled);
	APPLY(COW_MENU_STYLE_BORDER_COLOUR, border);
	APPLY(COW_MENU_STYLE_BG_GRADIENT, bg_gradient);
	APPLY(COW_MENU_STYLE_TITLE_BG_GRADIENT, title_bg_gradient);
	APPLY(COW_MENU_STYLE_BORDER_WIDTH, border_width);
	APPLY(COW_MENU_STYLE_BORDER_RELIEF, border_relief);
	APPLY(COW_MENU_STYLE_PADDING_X, padding_x);
	APPLY(COW_MENU_STYLE_PADDING_Y, padding_y);
	APPLY(COW_MENU_STYLE_ICON_SIZE, icon_size);
	APPLY(COW_MENU_STYLE_ICON_GAP, icon_gap);
	APPLY(COW_MENU_STYLE_ICON_PATH, icon_path);
	APPLY(COW_MENU_STYLE_SIDE_WIDTH, side_width);
	APPLY(COW_MENU_STYLE_SIDE_COLOUR, side_colour);
	APPLY(COW_MENU_STYLE_SIDE_IMAGE, side_image);
	APPLY(COW_MENU_STYLE_FONT, font);
	APPLY(COW_MENU_STYLE_TITLE_UNDERLINES, title_underlines);
	APPLY(COW_MENU_STYLE_AUTOMATIC_HOTKEYS, automatic_hotkeys);
	APPLY(COW_MENU_STYLE_SELECTION_RELIEF, selection_relief);
#undef APPLY
}

int
menu_hotkey_fold(int ch)
{
	return (tolower((unsigned char)ch));
}

static bool
hotkey_usable(int ch)
{
	return (isalnum((unsigned char)ch) != 0);
}

int
menu_explicit_hotkey(const char *label)
{
	if (label == NULL)
		return (-1);
	for (const char *p = label; *p != '\0'; p++) {
		if (*p != '&' || p[1] == '\0')
			continue;
		p++;
		if (*p == '&')
			continue;
		return (menu_hotkey_fold((unsigned char)*p));
	}
	return (-1);
}

static bool
menu_item_can_have_hotkey(const struct cow_menu_item *it)
{
	return (it != NULL && it->type == COW_MENU_ITEM_NORMAL &&
	    it->label != NULL);
}

int
menu_auto_hotkey_for(const struct cow_menu *menu,
    const struct cow_menu_item *target)
{
	struct cow_menu_style style;
	cow_menu_style_resolve(menu, &style);
	if (menu == NULL || target == NULL || !style.automatic_hotkeys)
		return (-1);
	int explicit_key = menu_explicit_hotkey(target->label);
	if (explicit_key >= 0)
		return (explicit_key);
	if (menu->typeahead)
		return (-1);

	bool used[256] = { false };
	struct cow_menu_item *it;
	wl_list_for_each(it, &menu->items, link)
	{
		if (!menu_item_can_have_hotkey(it))
			continue;
		int key = menu_explicit_hotkey(it->label);
		if (key >= 0)
			used[(unsigned char)key] = true;
	}

	wl_list_for_each(it, &menu->items, link)
	{
		if (!menu_item_can_have_hotkey(it))
			continue;
		int key = menu_explicit_hotkey(it->label);
		if (key < 0) {
			for (const char *p = it->label; *p != '\0'; p++) {
				if (*p == '&' && p[1] == '&') {
					p++;
					continue;
				}
				int c = menu_hotkey_fold((unsigned char)*p);
				if (!hotkey_usable(c) || used[(unsigned char)c])
					continue;
				key = c;
				used[(unsigned char)c] = true;
				break;
			}
		}
		if (it == target)
			return (key);
	}
	return (-1);
}

void
menu_label_resolve(const struct cow_menu *menu, const struct cow_menu_item *it,
    char *out, size_t outlen, int *underline_out)
{
	if (outlen == 0)
		return;
	out[0] = '\0';
	if (underline_out != NULL)
		*underline_out = -1;
	if (it == NULL || it->label == NULL)
		return;
	if (menu->literal_labels) {
		strlcpy(out, it->label, outlen);
		return;
	}

	int explicit_key = menu_explicit_hotkey(it->label);
	int auto_key = explicit_key >= 0 ? explicit_key :
	    menu_auto_hotkey_for(menu, it);
	bool used_explicit = false;
	bool used_auto = false;
	size_t bi = 0;

	for (const char *p = it->label; *p != '\0' && bi + 1 < outlen; p++) {
		if (*p == '&' && p[1] != '\0') {
			p++;
			if (*p != '&' && !used_explicit) {
				if (underline_out != NULL)
					*underline_out = (int)bi;
				used_explicit = true;
			}
		}
		int c = (unsigned char)*p;
		if (explicit_key < 0 && auto_key >= 0 && !used_auto &&
		    menu_hotkey_fold(c) == auto_key) {
			if (underline_out != NULL)
				*underline_out = (int)bi;
			used_auto = true;
		}
		out[bi++] = (char)c;
	}
	out[bi] = '\0';
}

struct cow_menu *
cow_menu_find(const char *name)
{
	if (name == NULL)
		return (NULL);
	struct cow_menu *m;
	wl_list_for_each(m, &cow_wm.menus, link)
	{
		if (m->name != NULL && strcmp(m->name, name) == 0)
			return (m);
	}
	return (NULL);
}

struct cow_menu *
cow_menu_create(const char *name)
{
	if (name == NULL || name[0] == '\0')
		return (NULL);
	if (cow_menu_find(name) != NULL)
		return (NULL);
	struct cow_menu *m = xcalloc(1, sizeof(*m));
	m->name		   = xstrdup(name);
	wl_list_init(&m->items);
	wl_list_insert(cow_wm.menus.prev, &m->link);
	return (m);
}

struct cow_menu *
cow_menu_generated_begin(const char *name, const char *title, bool numbered,
    bool typeahead)
{
	struct cow_menu *old = cow_menu_find(name);
	if (old != NULL)
		cow_menu_destroy(old);
	struct cow_menu *menu = cow_menu_create(name);
	if (menu == NULL)
		return (NULL);
	if (numbered)
		cow_menu_enable_numbered_selection(menu);
	if (typeahead)
		cow_menu_enable_typeahead(menu);
	cow_menu_item_add(menu, COW_MENU_ITEM_TITLE, title, NULL, false, false,
	    NULL);
	return (menu);
}

static void
menu_item_free(struct cow_menu_item *it)
{
	xfree(it->label);
	xfree(it->action);
	xfree(it->icon);
	xfree(it->icon_pixels);
	xfree(it);
}

static void
close_popups_of(const struct cow_menu *def)
{
	if (cow_wm.open_menus.next == NULL)
		return;
	/* Closing a parent also removes its continuation children. Restart the
	 * traversal rather than retaining a pointer to one of those children.
	 */
	for (;;) {
		struct cow_menu_popup *p, *match = NULL;
		wl_list_for_each(p, &cow_wm.open_menus, link) {
			if (p->def == def) {
				match = p;
				break;
			}
		}
		if (match == NULL)
			break;
		cow_menu_popup_close(match);
	}
}

void
cow_menu_clear(struct cow_menu *menu)
{
	if (menu == NULL)
		return;
	close_popups_of(menu);
	menu->inherited = false;
	struct cow_menu_item *it, *tmp;
	wl_list_for_each_safe(it, tmp, &menu->items, link)
	{
		wl_list_remove(&it->link);
		menu_item_free(it);
	}
}

void
cow_menu_destroy(struct cow_menu *menu)
{
	if (menu == NULL)
		return;
	cow_menu_clear_toggle();
	cow_menu_clear(menu);
	wl_list_remove(&menu->link);
	xfree(menu->name);
	xfree(menu->style.icon_path);
	xfree(menu->style.side_image);
	xfree(menu->style.font);
	xfree(menu);
}

struct cow_menu_item *
cow_menu_item_add(struct cow_menu *menu, enum cow_menu_item_type type,
    const char *label, const char *action, bool is_popup,
    bool popup_pick_context, const char *icon)
{
	if (menu == NULL)
		return (NULL);
	struct cow_menu_item *it = xcalloc(1, sizeof(*it));
	it->type		 = type;
	it->label		 = (label != NULL) ? xstrdup(label) : NULL;
	it->action		 = (action != NULL) ? xstrdup(action) : NULL;
	it->icon		 = (icon != NULL) ? xstrdup(icon) : NULL;
	it->is_popup		 = is_popup;
	it->popup_pick_context	 = popup_pick_context;
	wl_list_insert(menu->items.prev, &it->link);
	return (it);
}

void
cow_menu_enable_numbered_selection(struct cow_menu *menu)
{
	if (menu == NULL)
		return;
	menu->numbered = true;
}

void
cow_menu_enable_typeahead(struct cow_menu *menu)
{
	if (menu == NULL)
		return;
	menu->typeahead = true;
	menu->typeahead_query[0] = '\0';
}

void
cow_menu_enable_multi_select(struct cow_menu *menu)
{
	if (menu != NULL)
		menu->multi_select = true;
}

static bool
label_contains_folded(const char *label, const char *query)
{
	if (label == NULL || query == NULL)
		return (false);
	if (*query == '\0')
		return (true);
	for (const char *start = label; *start != '\0'; start++) {
		const char *s = start;
		const char *q = query;
		while (*s != '\0' && *q != '\0') {
			if (*s == '&' && s[1] != '\0')
				s++;
			if (menu_hotkey_fold((unsigned char)*s) !=
			    menu_hotkey_fold((unsigned char)*q))
				break;
			s++;
			q++;
		}
		if (*q == '\0')
			return (true);
	}
	return (false);
}

bool
menu_item_visible(const struct cow_menu *menu, const struct cow_menu_item *it)
{
	if (menu != NULL && it != NULL) {
		bool searching = menu->typeahead && menu->typeahead_query[0];
		if ((it->search_only && !searching) ||
		    (it->browse_only && searching))
			return false;
	}
	if (menu == NULL || it == NULL || !menu->typeahead ||
	    menu->typeahead_query[0] == '\0')
		return (true);
	if (it->type != COW_MENU_ITEM_NORMAL)
		return (true);
	return (label_contains_folded(it->label, menu->typeahead_query));
}

void
menu_model_fini(void)
{
 xfree(g_default_style.icon_path);
 xfree(g_default_style.side_image);
 xfree(g_default_style.font);
 memset(&g_default_style, 0, sizeof(g_default_style));
 g_default_style_inited = false;
}
