/*
 * Copyright (c) 2026 Thomas Adam
 *
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES WITH
 * REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY
 * AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY SPECIAL, DIRECT,
 * INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING FROM
 * LOSS OF USE, DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR
 * OTHER TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION WITH THE USE OR
 * PERFORMANCE OF THIS SOFTWARE.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "iconman-model.h"

static int
contains_fold(const char *haystack, const char *needle)
{
	size_t nlen;

	if (haystack == NULL)
		haystack = "";
	if (needle == NULL || *needle == '\0')
		return 1;
	nlen = strlen(needle);
	for (const char *p = haystack; *p != '\0'; p++)
		if (strncasecmp(p, needle, nlen) == 0)
			return 1;
	return 0;
}

const output_t *
state_output_by_name(const state_t *st, const char *name)
{
	if (name == NULL || name[0] == '\0')
		return NULL;
	for (size_t i = 0; i < st->n_outs; i++)
		if (strcmp(st->outs[i].name, name) == 0)
			return &st->outs[i];
	return NULL;
}

const output_t *
state_current_output(const state_t *st)
{
	for (size_t i = 0; i < st->n_outs; i++)
		if (st->outs[i].current)
			return &st->outs[i];
	return st->n_outs > 0 ? &st->outs[0] : NULL;
}

static int
window_on_page(const win_t *w, const output_t *o, int px, int py)
{
	int ow = o->output_w > 0 ? o->output_w : 1;
	int oh = o->output_h > 0 ? o->output_h : 1;
	int64_t vx = (int64_t)px * ow;
	int64_t vy = (int64_t)py * oh;

	if ((int64_t)w->vx + w->w <= vx || w->vx >= vx + ow)
		return 0;
	if ((int64_t)w->vy + w->h <= vy || w->vy >= vy + oh)
		return 0;
	return 1;
}

int
iconman_window_matches(const state_t *st, const win_t *w,
    const struct iconman_filter *filter)
{
	const output_t *out = filter->output;

	if (!filter->show_self && strcmp(w->app_id, "cowiconman") == 0)
		return 0;

	if (filter->output_filter != FILTER_ANY) {
		if (out == NULL || strcmp(w->output, out->name) != 0)
			return 0;
	}

	if (filter->desk_filter == FILTER_CURRENT) {
		const output_t *ref = out != NULL ? out :
		    state_current_output(st);
		if (ref == NULL || w->desk != ref->current_desk)
			return 0;
	} else if (filter->desk_filter == FILTER_EXPLICIT && w->desk != filter->desk_arg)
		return 0;

	if (filter->page_filter != FILTER_ANY) {
		const output_t *ref = out != NULL ? out :
		    state_output_by_name(st, w->output);
		int px = filter->page_x_arg, py = filter->page_y_arg;
		if (ref == NULL)
			return 0;
		if (filter->page_filter == FILTER_CURRENT) {
			if (ref->output_w <= 0 || ref->output_h <= 0)
				return 0;
			px = ref->page_vx / ref->output_w;
			py = ref->page_vy / ref->output_h;
		}
		if (!window_on_page(w, ref, px, py))
			return 0;
	}

	for (int i = 0; i < filter->n_matches; i++) {
		const char *value;
		int	    matched;

		switch (filter->matches[i].field) {
		case MATCH_TITLE:
			value = w->title;
			break;
		case MATCH_APP:
			value = w->app_id;
			break;
		case MATCH_ID:
			value = w->id;
			break;
		default:
			value = "";
			break;
		}
		matched = contains_fold(value, filter->matches[i].value);
		if (filter->matches[i].negate)
			matched = !matched;
		if (!matched)
			return 0;
	}

	return 1;
}

static const char *
sort_key(const win_t *w, enum sort_mode sort_mode)
{
	if (sort_mode == SORT_APP)
		return w->app_id;
	if (sort_mode == SORT_ID)
		return w->id;
	return w->title[0] != '\0' ? w->title : w->app_id;
}

int
iconman_compare(const win_t *wa, const win_t *wb, enum sort_mode sort_mode)
{
	int		  c;

	if (sort_mode == SORT_NONE)
		return 0;
	c = strcasecmp(sort_key(wa, sort_mode), sort_key(wb, sort_mode));
	if (c != 0)
		return c;
	return strcmp(wa->id, wb->id);
}

int
iconman_group_compare(const win_t *wa, const win_t *wb,
    enum sort_mode sort_mode, enum group_mode group_mode)
{
	char		  abuf[32], bbuf[32];
	int		  c;

	c = strcasecmp(iconman_group_key(wa, abuf, sizeof abuf, group_mode),
	    iconman_group_key(wb, bbuf, sizeof bbuf, group_mode));
	if (c != 0)
		return c;
	return iconman_compare(wa, wb, sort_mode);
}

const char *
iconman_group_key(const win_t *w, char *buf, size_t bufsz,
    enum group_mode group_mode)
{
	switch (group_mode) {
	case GROUP_APP:
		return w->app_id[0] != '\0' ? w->app_id : "(no app)";
	case GROUP_TITLE:
		return w->title[0] != '\0' ? w->title : "(untitled)";
	case GROUP_OUTPUT:
		return w->output[0] != '\0' ? w->output : "(no output)";
	case GROUP_DESK:
		snprintf(buf, bufsz, "desk %d", w->desk);
		return buf;
	case GROUP_NONE:
		break;
	}
	return w->id;
}

