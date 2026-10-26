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
/* Owns per-view configuration copies, overrides and global propagation. */
#include <string.h>
#include "cow/view.h"
#include "cow/config.h"
#include "cow/options.h"
#include "cow/memory.h"
#include "cow/gradient.h"

static int
titlebar_button_index(enum cow_view_cfg_option option,
    enum cow_view_cfg_option first)
{
	if (option < first ||
	    option > COW_VIEW_CFG_TITLEBAR_BUTTON_9_INACTIVE_FG)
		return -1;

	int offset = option - first;
	if (offset % COW_VIEW_CFG_TITLEBAR_BUTTON_STRIDE != 0)
		return -1;

	int idx = offset / COW_VIEW_CFG_TITLEBAR_BUTTON_STRIDE;
	return idx < COW_TITLEBAR_NUM_BUTTONS ? idx : -1;
}

static int
titlebar_button_vector_index(enum cow_view_cfg_option option)
{
	return titlebar_button_index(option,
	    COW_VIEW_CFG_TITLEBAR_BUTTON_0_VECTOR);
}

static int
titlebar_button_image_index(enum cow_view_cfg_option option)
{
	return titlebar_button_index(option,
	    COW_VIEW_CFG_TITLEBAR_BUTTON_0_IMAGE);
}

static char **
border_image_slot(struct cow_border_colour *bc, enum cow_view_cfg_option option)
{
	switch (option) {
	case COW_VIEW_CFG_BORDER_ACTIVE_IMAGE:
	case COW_VIEW_CFG_BORDER_INACTIVE_IMAGE:
		return &bc->image;
	case COW_VIEW_CFG_BORDER_ACTIVE_IMAGE_N:
	case COW_VIEW_CFG_BORDER_INACTIVE_IMAGE_N:
		return &bc->image_n;
	case COW_VIEW_CFG_BORDER_ACTIVE_IMAGE_S:
	case COW_VIEW_CFG_BORDER_INACTIVE_IMAGE_S:
		return &bc->image_s;
	case COW_VIEW_CFG_BORDER_ACTIVE_IMAGE_E:
	case COW_VIEW_CFG_BORDER_INACTIVE_IMAGE_E:
		return &bc->image_e;
	case COW_VIEW_CFG_BORDER_ACTIVE_IMAGE_W:
	case COW_VIEW_CFG_BORDER_INACTIVE_IMAGE_W:
		return &bc->image_w;
	case COW_VIEW_CFG_BORDER_ACTIVE_IMAGE_NW:
	case COW_VIEW_CFG_BORDER_INACTIVE_IMAGE_NW:
		return &bc->image_nw;
	case COW_VIEW_CFG_BORDER_ACTIVE_IMAGE_NE:
	case COW_VIEW_CFG_BORDER_INACTIVE_IMAGE_NE:
		return &bc->image_ne;
	case COW_VIEW_CFG_BORDER_ACTIVE_IMAGE_SW:
	case COW_VIEW_CFG_BORDER_INACTIVE_IMAGE_SW:
		return &bc->image_sw;
	case COW_VIEW_CFG_BORDER_ACTIVE_IMAGE_SE:
	case COW_VIEW_CFG_BORDER_INACTIVE_IMAGE_SE:
		return &bc->image_se;
	default:
		return NULL;
	}
}

/*
 * Per-view config snapshot helpers.  See struct cow_view_cfg in
 * cow/view.h for the rationale.  These three functions own the
 * lifecycle of the heap-allocated strings that live inside the
 * snapshot, so callers (cow_view_create / cow_view_destroy / cmd-set
 * after a global write) need only invoke them.
 */
static void
view_cfg_copy_from_global(struct cow_view_cfg *dst)
{
	if (cow_config == NULL) {
		memset(dst, 0, sizeof(*dst));
		dst->border	   = COW_CFG_DEFAULT_BORDER;
		dst->corner_length = COW_CFG_DEFAULT_CORNER_LENGTH;
		dst->icon_enabled = true;
		dst->icon_size	   = COW_CFG_DEFAULT_ICON_SIZE;
		dst->icon_label_area = COW_CFG_DEFAULT_ICON_LABEL_AREA;
		dst->border_style  = COW_BORDER_STYLE_FVWM;
		dst->icon_title_relief = COW_RELIEF_RAISED;
		return;
	}
	dst->border	     = cow_config->border;
	dst->corner_length   = cow_config->corner_length;
	dst->handles	     = cow_config->handles;
	dst->border_style    = cow_config->border_style;
	cow_border_colour_copy(&dst->border_active,
	    &cow_config->border_active);
	cow_border_colour_copy(&dst->border_inactive,
	    &cow_config->border_inactive);
	memcpy(dst->border_resize, cow_config->border_resize,
	    sizeof(dst->border_resize));
	dst->has_border_resize = cow_config->has_border_resize;
	cow_titlebar_config_copy(&dst->titlebar, &cow_config->titlebar);
	cow_container_config_copy(&dst->container, &cow_config->container);
	dst->icon_enabled	= cow_config->icon_enabled;
	dst->icon_size		= cow_config->icon_size;
	dst->icon_label_area = cow_config->icon_label_area;
	dst->icon_image		= xstrdup0(cow_config->icon_image);
	dst->icon_format	= xstrdup0(cow_config->icon_format);
	dst->title_format	= xstrdup0(cow_config->title_format);
	dst->pane_title_format = xstrdup0(cow_config->pane_title_format);
	dst->icon_background = cow_config->icon_background;
	dst->icon_foreground = cow_config->icon_foreground;
	dst->icon_active_background = cow_config->icon_active_background;
	dst->icon_active_foreground = cow_config->icon_active_foreground;
	dst->icon_title_relief = cow_config->icon_title_relief;
}

static bool
view_cfg_option_index(enum cow_view_cfg_option option, size_t *word,
    uint64_t *bit)
{
	if (option >= COW_VIEW_CFG_OPTION_COUNT)
		return false;
	*word = option / 64;
	*bit = 1ULL << (option % 64);
	return true;
}

static void
border_colour_set_all(struct cow_border_colour *dst,
    const struct cow_border_colour *src)
{
	memcpy(dst->n, src->n, sizeof(float) * 4);
	memcpy(dst->s, src->s, sizeof(float) * 4);
	memcpy(dst->e, src->e, sizeof(float) * 4);
	memcpy(dst->w, src->w, sizeof(float) * 4);
	memcpy(dst->nw, src->nw, sizeof(float) * 4);
	memcpy(dst->ne, src->ne, sizeof(float) * 4);
	memcpy(dst->sw, src->sw, sizeof(float) * 4);
	memcpy(dst->se, src->se, sizeof(float) * 4);
	dst->gradient = src->gradient;
	dst->gradient_n = src->gradient_n;
	dst->gradient_s = src->gradient_s;
	dst->gradient_e = src->gradient_e;
	dst->gradient_w = src->gradient_w;
	dst->gradient_nw = src->gradient_nw;
	dst->gradient_ne = src->gradient_ne;
	dst->gradient_sw = src->gradient_sw;
	dst->gradient_se = src->gradient_se;
	dst->has_corners = src->has_corners;
	dst->has_nw = src->has_nw;
	dst->has_ne = src->has_ne;
	dst->has_sw = src->has_sw;
	dst->has_se = src->has_se;
}

static void
border_colour_set_edge(struct cow_border_colour *dst,
    const struct cow_border_colour *src, enum cow_view_cfg_option option)
{
	float *d = NULL;
	const float *s = NULL;
	bool *has = NULL;
	bool has_value = false;

	switch (option) {
	case COW_VIEW_CFG_BORDER_ACTIVE_N:
	case COW_VIEW_CFG_BORDER_INACTIVE_N:
		d = dst->n; s = src->n; break;
	case COW_VIEW_CFG_BORDER_ACTIVE_S:
	case COW_VIEW_CFG_BORDER_INACTIVE_S:
		d = dst->s; s = src->s; break;
	case COW_VIEW_CFG_BORDER_ACTIVE_E:
	case COW_VIEW_CFG_BORDER_INACTIVE_E:
		d = dst->e; s = src->e; break;
	case COW_VIEW_CFG_BORDER_ACTIVE_W:
	case COW_VIEW_CFG_BORDER_INACTIVE_W:
		d = dst->w; s = src->w; break;
	case COW_VIEW_CFG_BORDER_ACTIVE_NW:
	case COW_VIEW_CFG_BORDER_INACTIVE_NW:
		d = dst->nw; s = src->nw; has = &dst->has_nw;
		has_value = src->has_nw; break;
	case COW_VIEW_CFG_BORDER_ACTIVE_NE:
	case COW_VIEW_CFG_BORDER_INACTIVE_NE:
		d = dst->ne; s = src->ne; has = &dst->has_ne;
		has_value = src->has_ne; break;
	case COW_VIEW_CFG_BORDER_ACTIVE_SW:
	case COW_VIEW_CFG_BORDER_INACTIVE_SW:
		d = dst->sw; s = src->sw; has = &dst->has_sw;
		has_value = src->has_sw; break;
	case COW_VIEW_CFG_BORDER_ACTIVE_SE:
	case COW_VIEW_CFG_BORDER_INACTIVE_SE:
		d = dst->se; s = src->se; has = &dst->has_se;
		has_value = src->has_se; break;
	default:
		return;
	}
	memcpy(d, s, sizeof(float) * 4);
	if (has != NULL) {
		*has = has_value;
		dst->has_corners = dst->has_nw || dst->has_ne ||
		    dst->has_sw || dst->has_se;
	}
}

void
cow_view_cfg_set_override(struct cow_view_cfg *cfg,
    enum cow_view_cfg_option option)
{
	size_t	 word;
	uint64_t bit;

	if (view_cfg_option_index(option, &word, &bit))
		cfg->overrides[word] |= bit;
}

bool
cow_view_cfg_is_override(const struct cow_view_cfg *cfg,
    enum cow_view_cfg_option option)
{
	size_t word;
	uint64_t bit;

	return (cfg != NULL && view_cfg_option_index(option, &word, &bit) &&
	    (cfg->overrides[word] & bit) != 0);
}

void
cow_view_cfg_apply_global_option(struct cow_view_cfg *cfg,
    enum cow_view_cfg_option option)
{
	size_t	 word;
	uint64_t bit;

	if (cow_config == NULL ||
	    !view_cfg_option_index(option, &word, &bit) ||
	    (cfg->overrides[word] & bit) != 0)
		return;

	const struct cow_option_entry *entry =
	    cow_option_for_view_cfg(option);
	if (entry != NULL) {
		void *dst = (char *)cfg + entry->view_offset;
		const void *src = (const char *)cow_config + entry->config_offset;
		switch (entry->action) {
		case COW_OPTION_SCALAR_BOOL:
			memcpy(dst, src, sizeof(bool));
			return;
		case COW_OPTION_SCALAR_INT:
			memcpy(dst, src, sizeof(int));
			return;
		case COW_OPTION_SCALAR_STRING:
		case COW_OPTION_IMAGE:
			xstrset(dst, *(char *const *)src);
			return;
		case COW_OPTION_COLOUR:
			memcpy(dst, src, sizeof(float) * 4);
			return;
		case COW_OPTION_OPTIONAL_COLOUR:
			memcpy(dst, src, sizeof(struct cow_optional_colour));
			return;
		default:
			break;
		}
	}

	int idx = titlebar_button_vector_index(option);
	if (idx != -1) {
		cfg->titlebar.buttons[idx].vector =
		    cow_config->titlebar.buttons[idx].vector;
		return;
	}
	idx = titlebar_button_image_index(option);
	if (idx != -1) {
		xstrset(&cfg->titlebar.buttons[idx].image,
		    cow_config->titlebar.buttons[idx].image);
		return;
	}
	idx = titlebar_button_index(option,
	    COW_VIEW_CFG_TITLEBAR_BUTTON_0_ACTIVE_RELIEF);
	if (idx != -1) {
		cfg->titlebar.buttons[idx].active_relief =
		    cow_config->titlebar.buttons[idx].active_relief;
		return;
	}
	idx = titlebar_button_index(option,
	    COW_VIEW_CFG_TITLEBAR_BUTTON_0_INACTIVE_RELIEF);
	if (idx != -1) {
		cfg->titlebar.buttons[idx].inactive_relief =
		    cow_config->titlebar.buttons[idx].inactive_relief;
		return;
	}
	idx = titlebar_button_index(option,
	    COW_VIEW_CFG_TITLEBAR_BUTTON_0_ACTIVE_COLOUR);
	if (idx != -1) {
		memcpy(cfg->titlebar.buttons[idx].active_colour,
		    cow_config->titlebar.buttons[idx].active_colour,
		    sizeof(cfg->titlebar.buttons[idx].active_colour));
		cfg->titlebar.buttons[idx].has_active_colour =
		    cow_config->titlebar.buttons[idx].has_active_colour;
		return;
	}
	idx = titlebar_button_index(option,
	    COW_VIEW_CFG_TITLEBAR_BUTTON_0_INACTIVE_COLOUR);
	if (idx != -1) {
		memcpy(cfg->titlebar.buttons[idx].inactive_colour,
		    cow_config->titlebar.buttons[idx].inactive_colour,
		    sizeof(cfg->titlebar.buttons[idx].inactive_colour));
		cfg->titlebar.buttons[idx].has_inactive_colour =
		    cow_config->titlebar.buttons[idx].has_inactive_colour;
		return;
	}
	idx = titlebar_button_index(option,
	    COW_VIEW_CFG_TITLEBAR_BUTTON_0_ACTIVE_FG);
	if (idx != -1) {
		memcpy(cfg->titlebar.buttons[idx].active_fg,
		    cow_config->titlebar.buttons[idx].active_fg,
		    sizeof(cfg->titlebar.buttons[idx].active_fg));
		cfg->titlebar.buttons[idx].has_active_fg =
		    cow_config->titlebar.buttons[idx].has_active_fg;
		return;
	}
	idx = titlebar_button_index(option,
	    COW_VIEW_CFG_TITLEBAR_BUTTON_0_INACTIVE_FG);
	if (idx != -1) {
		memcpy(cfg->titlebar.buttons[idx].inactive_fg,
		    cow_config->titlebar.buttons[idx].inactive_fg,
		    sizeof(cfg->titlebar.buttons[idx].inactive_fg));
		cfg->titlebar.buttons[idx].has_inactive_fg =
		    cow_config->titlebar.buttons[idx].has_inactive_fg;
		return;
	}

	switch (option) {
	case COW_VIEW_CFG_BORDER_STYLE:
		cfg->border_style = cow_config->border_style;
		break;
	case COW_VIEW_CFG_BORDER_RESIZE:
		memcpy(cfg->border_resize, cow_config->border_resize,
		    sizeof(cfg->border_resize));
		cfg->has_border_resize = cow_config->has_border_resize;
		break;
	case COW_VIEW_CFG_BORDER_ACTIVE:
		border_colour_set_all(&cfg->border_active,
		    &cow_config->border_active);
		break;
	case COW_VIEW_CFG_BORDER_INACTIVE:
		border_colour_set_all(&cfg->border_inactive,
		    &cow_config->border_inactive);
		break;
	case COW_VIEW_CFG_BORDER_ACTIVE_N:
	case COW_VIEW_CFG_BORDER_ACTIVE_S:
	case COW_VIEW_CFG_BORDER_ACTIVE_E:
	case COW_VIEW_CFG_BORDER_ACTIVE_W:
	case COW_VIEW_CFG_BORDER_ACTIVE_NW:
	case COW_VIEW_CFG_BORDER_ACTIVE_NE:
	case COW_VIEW_CFG_BORDER_ACTIVE_SW:
	case COW_VIEW_CFG_BORDER_ACTIVE_SE:
		border_colour_set_edge(&cfg->border_active,
		    &cow_config->border_active, option);
		break;
	case COW_VIEW_CFG_BORDER_ACTIVE_GRADIENT:
		cfg->border_active.gradient = cow_config->border_active.gradient;
		break;
	case COW_VIEW_CFG_BORDER_ACTIVE_GRADIENT_N:
	case COW_VIEW_CFG_BORDER_ACTIVE_GRADIENT_S:
	case COW_VIEW_CFG_BORDER_ACTIVE_GRADIENT_E:
	case COW_VIEW_CFG_BORDER_ACTIVE_GRADIENT_W:
	case COW_VIEW_CFG_BORDER_ACTIVE_GRADIENT_NW:
	case COW_VIEW_CFG_BORDER_ACTIVE_GRADIENT_NE:
	case COW_VIEW_CFG_BORDER_ACTIVE_GRADIENT_SW:
	case COW_VIEW_CFG_BORDER_ACTIVE_GRADIENT_SE:
		cow_border_gradient_copy_for_option(&cfg->border_active,
		    &cow_config->border_active, option);
		break;
	case COW_VIEW_CFG_BORDER_ACTIVE_IMAGE:
	case COW_VIEW_CFG_BORDER_ACTIVE_IMAGE_N:
	case COW_VIEW_CFG_BORDER_ACTIVE_IMAGE_S:
	case COW_VIEW_CFG_BORDER_ACTIVE_IMAGE_E:
	case COW_VIEW_CFG_BORDER_ACTIVE_IMAGE_W:
	case COW_VIEW_CFG_BORDER_ACTIVE_IMAGE_NW:
	case COW_VIEW_CFG_BORDER_ACTIVE_IMAGE_NE:
	case COW_VIEW_CFG_BORDER_ACTIVE_IMAGE_SW:
	case COW_VIEW_CFG_BORDER_ACTIVE_IMAGE_SE: {
		char **dst = border_image_slot(&cfg->border_active, option);
		char **src = border_image_slot(&cow_config->border_active,
		    option);
		if (dst != NULL && src != NULL)
			xstrset(dst, *src);
		break;
	}
	case COW_VIEW_CFG_BORDER_INACTIVE_N:
	case COW_VIEW_CFG_BORDER_INACTIVE_S:
	case COW_VIEW_CFG_BORDER_INACTIVE_E:
	case COW_VIEW_CFG_BORDER_INACTIVE_W:
	case COW_VIEW_CFG_BORDER_INACTIVE_NW:
	case COW_VIEW_CFG_BORDER_INACTIVE_NE:
	case COW_VIEW_CFG_BORDER_INACTIVE_SW:
	case COW_VIEW_CFG_BORDER_INACTIVE_SE:
		border_colour_set_edge(&cfg->border_inactive,
		    &cow_config->border_inactive, option);
		break;
	case COW_VIEW_CFG_BORDER_INACTIVE_GRADIENT:
		cfg->border_inactive.gradient =
		    cow_config->border_inactive.gradient;
		break;
	case COW_VIEW_CFG_BORDER_INACTIVE_GRADIENT_N:
	case COW_VIEW_CFG_BORDER_INACTIVE_GRADIENT_S:
	case COW_VIEW_CFG_BORDER_INACTIVE_GRADIENT_E:
	case COW_VIEW_CFG_BORDER_INACTIVE_GRADIENT_W:
	case COW_VIEW_CFG_BORDER_INACTIVE_GRADIENT_NW:
	case COW_VIEW_CFG_BORDER_INACTIVE_GRADIENT_NE:
	case COW_VIEW_CFG_BORDER_INACTIVE_GRADIENT_SW:
	case COW_VIEW_CFG_BORDER_INACTIVE_GRADIENT_SE:
		cow_border_gradient_copy_for_option(&cfg->border_inactive,
		    &cow_config->border_inactive, option);
		break;
	case COW_VIEW_CFG_BORDER_INACTIVE_IMAGE:
	case COW_VIEW_CFG_BORDER_INACTIVE_IMAGE_N:
	case COW_VIEW_CFG_BORDER_INACTIVE_IMAGE_S:
	case COW_VIEW_CFG_BORDER_INACTIVE_IMAGE_E:
	case COW_VIEW_CFG_BORDER_INACTIVE_IMAGE_W:
	case COW_VIEW_CFG_BORDER_INACTIVE_IMAGE_NW:
	case COW_VIEW_CFG_BORDER_INACTIVE_IMAGE_NE:
	case COW_VIEW_CFG_BORDER_INACTIVE_IMAGE_SW:
	case COW_VIEW_CFG_BORDER_INACTIVE_IMAGE_SE: {
		char **dst = border_image_slot(&cfg->border_inactive, option);
		char **src = border_image_slot(&cow_config->border_inactive,
		    option);
		if (dst != NULL && src != NULL)
			xstrset(dst, *src);
		break;
	}
	case COW_VIEW_CFG_TITLEBAR_ACTIVE_COLOUR:
		memcpy(cfg->titlebar.active_colour,
		    cow_config->titlebar.active_colour, sizeof(float) * 4);
		break;
	case COW_VIEW_CFG_TITLEBAR_INACTIVE_COLOUR:
		memcpy(cfg->titlebar.inactive_colour,
		    cow_config->titlebar.inactive_colour, sizeof(float) * 4);
		break;
	case COW_VIEW_CFG_TITLEBAR_ACTIVE_GRADIENT:
		cfg->titlebar.active_gradient =
		    cow_config->titlebar.active_gradient;
		break;
	case COW_VIEW_CFG_TITLEBAR_INACTIVE_GRADIENT:
		cfg->titlebar.inactive_gradient =
		    cow_config->titlebar.inactive_gradient;
		break;
	case COW_VIEW_CFG_TITLEBAR_ACTIVE_IMAGE:
		xstrset(&cfg->titlebar.active_image,
		    cow_config->titlebar.active_image);
		break;
	case COW_VIEW_CFG_TITLEBAR_INACTIVE_IMAGE:
		xstrset(&cfg->titlebar.inactive_image,
		    cow_config->titlebar.inactive_image);
		break;
	case COW_VIEW_CFG_TITLEBAR_FG_ACTIVE:
		memcpy(cfg->titlebar.fg_active, cow_config->titlebar.fg_active,
		    sizeof(float) * 4);
		break;
	case COW_VIEW_CFG_TITLEBAR_FG_INACTIVE:
		memcpy(cfg->titlebar.fg_inactive,
		    cow_config->titlebar.fg_inactive, sizeof(float) * 4);
		break;
	case COW_VIEW_CFG_TITLEBAR_HEIGHT:
		cfg->titlebar.height = cow_config->titlebar.height;
		break;
	case COW_VIEW_CFG_TITLEBAR_POSITION:
		cfg->titlebar.position = cow_config->titlebar.position;
		break;
	case COW_VIEW_CFG_TITLEBAR_SQUEEZE:
		cfg->titlebar.squeeze.mode = cow_config->titlebar.squeeze.mode;
		break;
	case COW_VIEW_CFG_TITLEBAR_SQUEEZE_JUSTIFY:
		cfg->titlebar.squeeze.justify =
		    cow_config->titlebar.squeeze.justify;
		break;
	case COW_VIEW_CFG_TITLEBAR_SQUEEZE_WIDTH:
		cfg->titlebar.squeeze.width =
		    cow_config->titlebar.squeeze.width;
		break;
	case COW_VIEW_CFG_TITLEBAR_SQUEEZE_OFFSET:
		cfg->titlebar.squeeze.offset =
		    cow_config->titlebar.squeeze.offset;
		break;
	case COW_VIEW_CFG_TITLEBAR_SQUEEZE_MIN_WIDTH:
		cfg->titlebar.squeeze.min_width =
		    cow_config->titlebar.squeeze.min_width;
		break;
	case COW_VIEW_CFG_TITLEBAR_ACTIVE_RELIEF:
		cfg->titlebar.active_relief = cow_config->titlebar.active_relief;
		break;
	case COW_VIEW_CFG_TITLEBAR_INACTIVE_RELIEF:
		cfg->titlebar.inactive_relief =
		    cow_config->titlebar.inactive_relief;
		break;
	case COW_VIEW_CFG_TITLEBAR_ACTIVE_TITLE_JUSTIFY:
		cfg->titlebar.active_title_justify =
		    cow_config->titlebar.active_title_justify;
		break;
	case COW_VIEW_CFG_TITLEBAR_INACTIVE_TITLE_JUSTIFY:
		cfg->titlebar.inactive_title_justify =
		    cow_config->titlebar.inactive_title_justify;
		break;
	case COW_VIEW_CFG_TITLEBAR_BUTTON_STYLE:
		cfg->titlebar.button_style = cow_config->titlebar.button_style;
		break;
	case COW_VIEW_CFG_CONTAINER_TAB_ACTIVE_COLOUR:
		memcpy(cfg->container.tab_active, cow_config->container.tab_active,
		    sizeof(float) * 4);
		cfg->container.has_tab_active =
		    cow_config->container.has_tab_active;
		break;
	case COW_VIEW_CFG_CONTAINER_TAB_INACTIVE_COLOUR:
		memcpy(cfg->container.tab_inactive,
		    cow_config->container.tab_inactive, sizeof(float) * 4);
		cfg->container.has_tab_inactive =
		    cow_config->container.has_tab_inactive;
		break;
	case COW_VIEW_CFG_CONTAINER_TAB_ACTIVE_GRADIENT:
		cfg->container.tab_active_gradient =
		    cow_config->container.tab_active_gradient;
		break;
	case COW_VIEW_CFG_CONTAINER_TAB_INACTIVE_GRADIENT:
		cfg->container.tab_inactive_gradient =
		    cow_config->container.tab_inactive_gradient;
		break;
	case COW_VIEW_CFG_CONTAINER_TAB_ACTIVE_IMAGE:
		xstrset(&cfg->container.tab_active_image,
		    cow_config->container.tab_active_image);
		break;
	case COW_VIEW_CFG_CONTAINER_TAB_INACTIVE_IMAGE:
		xstrset(&cfg->container.tab_inactive_image,
		    cow_config->container.tab_inactive_image);
		break;
	case COW_VIEW_CFG_CONTAINER_TAB_FG_ACTIVE:
		memcpy(cfg->container.tab_fg_active,
		    cow_config->container.tab_fg_active, sizeof(float) * 4);
		cfg->container.has_tab_fg_active =
		    cow_config->container.has_tab_fg_active;
		break;
	case COW_VIEW_CFG_CONTAINER_TAB_FG_INACTIVE:
		memcpy(cfg->container.tab_fg_inactive,
		    cow_config->container.tab_fg_inactive, sizeof(float) * 4);
		cfg->container.has_tab_fg_inactive =
		    cow_config->container.has_tab_fg_inactive;
		break;
	case COW_VIEW_CFG_CONTAINER_HIDDEN_BORDER:
		memcpy(cfg->container.hidden_border,
		    cow_config->container.hidden_border, sizeof(float) * 4);
		cfg->container.has_hidden_border =
		    cow_config->container.has_hidden_border;
		break;
	case COW_VIEW_CFG_FONT:
		xstrset(&cfg->font_name, cow_config->font_name);
		break;
	case COW_VIEW_CFG_ICON_TITLE_RELIEF:
		cfg->icon_title_relief = cow_config->icon_title_relief;
		break;
	default:
		break;
	}
}

void
cow_view_cfg_init_from_global(struct cow_view_cfg *cfg)
{
	memset(cfg, 0, sizeof(*cfg));
	view_cfg_copy_from_global(cfg);
	if (cow_config != NULL && cow_config->font_name != NULL)
		cfg->font_name = xstrdup(cow_config->font_name);
}

void
cow_view_cfg_apply_global(struct cow_view_cfg *cfg)
{
	cow_view_cfg_fini(cfg);
	memset(cfg, 0, sizeof(*cfg));
	view_cfg_copy_from_global(cfg);
	if (cow_config != NULL && cow_config->font_name != NULL)
		cfg->font_name = xstrdup(cow_config->font_name);
}

void
cow_view_cfg_rebase_global(struct cow_view_cfg *cfg)
{
	for (enum cow_view_cfg_option option = 0;
	    option < COW_VIEW_CFG_OPTION_COUNT; option++)
		cow_view_cfg_apply_global_option(cfg, option);
}

void
cow_view_cfg_fini(struct cow_view_cfg *cfg)
{
	xfree(cfg->font_name);
	xfree(cfg->title_format);
	xfree(cfg->pane_title_format);
	xfree(cfg->icon_image);
	xfree(cfg->icon_format);
	cow_titlebar_config_fini(&cfg->titlebar);
	cow_container_config_fini(&cfg->container);
	cow_border_colour_fini(&cfg->border_active);
	cow_border_colour_fini(&cfg->border_inactive);
	cfg->font_name		= NULL;
	cfg->title_format	= NULL;
	cfg->pane_title_format = NULL;
	cfg->icon_image		= NULL;
	cfg->icon_format	= NULL;
}

