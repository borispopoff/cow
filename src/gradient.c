/*
 * Copyright (c) 2026 Thomas Adam
 *
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES WITH
 * REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND
 * FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY SPECIAL, DIRECT,
 * INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING FROM
 * LOSS OF USE, DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR
 * OTHER TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION WITH THE USE OR
 * PERFORMANCE OF THIS SOFTWARE.
 */
#include "cow/gradient.h"
#include "cow/options.h"

#include <stddef.h>

#include "cow/attrs.h"

static size_t
border_gradient_offset(enum cow_view_cfg_option option)
{
	if (option == COW_VIEW_CFG_BORDER_ACTIVE_GRADIENT ||
	    option == COW_VIEW_CFG_BORDER_INACTIVE_GRADIENT)
		return offsetof(struct cow_border_colour, gradient);
	for (const struct cow_border_option *e = cow_border_options; e->name; e++) {
		if (option == e->active_gradient_id || option == e->inactive_gradient_id)
			return e->gradient_offset;
	}
	return COW_OPTION_NO_OFFSET;
}

struct cow_gradient *
cow_border_gradient_for_option(struct cow_border_colour *bc,
    enum cow_view_cfg_option option)
{
	size_t offset = border_gradient_offset(option);

	if (offset == COW_OPTION_NO_OFFSET)
		return (NULL);
	return ((struct cow_gradient *)((char *)bc + offset));
}

static const struct cow_gradient *
cow_border_gradient_const_for_option(const struct cow_border_colour *bc,
    enum cow_view_cfg_option option)
{
	size_t offset = border_gradient_offset(option);

	if (offset == COW_OPTION_NO_OFFSET)
		return (NULL);
	return ((const struct cow_gradient *)((const char *)bc + offset));
}

bool
cow_border_gradient_copy_for_option(struct cow_border_colour *dst,
    const struct cow_border_colour *src, enum cow_view_cfg_option option)
{
	struct cow_gradient	 *d = cow_border_gradient_for_option(dst, option);
	const struct cow_gradient *s =
	    cow_border_gradient_const_for_option(src, option);

	if (d == NULL || s == NULL)
		return (false);
	*d = *s;
	return (true);
}
