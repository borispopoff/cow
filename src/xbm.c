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

/* Dependency-free X11 XBM decoder. */

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cow/memory.h"
#include "xbm.h"

/* X11 XBM files contain byte arrays, with the leftmost bit first.
 * Read tokens rather than C code; no preprocessor or X server is needed.
 */
static bool
next_token(char **input, char token[128])
{
	char *p = *input;
	for (;;) {
		while (isspace((unsigned char)*p))
			p++;
		if (p[0] == '/' && p[1] == '*') {
			char *end = strstr(p + 2, "*/");
			if (end == NULL)
				return (false);
			p = end + 2;
		} else if (p[0] == '/' && p[1] == '/') {
			while (*p != '\0' && *p != '\n')
				p++;
		} else {
			break;
		}
	}
	if (*p == '\0')
		return (false);
	size_t len = 0;
	if (isalnum((unsigned char)*p) || *p == '_') {
		while (isalnum((unsigned char)*p) || *p == '_') {
			if (len == 127)
				return (false);
			token[len++] = *p++;
		}
	} else {
		token[len++] = *p++;
	}
	token[len] = '\0';
	*input = p;
	return (true);
}

static bool
number(const char *token, unsigned long limit, unsigned long *value)
{
	char *end;
	errno = 0;
	unsigned long n = strtoul(token, &end, 0);
	if (end == token || *end != '\0' || errno != 0 || n > limit)
		return (false);
	*value = n;
	return (true);
}

static bool
expect(char **input, const char *want)
{
	char token[128];
	return (next_token(input, token) && strcmp(token, want) == 0);
}

static bool
parse_bitmap(char *data, struct cow_xbm_image *image)
{
	char token[128], name[128];
	unsigned long width = 0, height = 0, value;
	bool found = false;
	while (next_token(&data, token)) {
		if (strcmp(token, "#") == 0) {
			if (!expect(&data, "define") ||
			    !next_token(&data, name) ||
			    !next_token(&data, token))
				return (false);
			const char *suffix = strrchr(name, '_');
			if (suffix == NULL)
				continue;
			if (strcmp(suffix, "_width") == 0 ||
			    strcmp(suffix, "_height") == 0) {
				if (!number(token, 4096, &value) || value == 0)
					return (false);
				if (strcmp(suffix, "_width") == 0)
					width = value;
				else
					height = value;
			}
		} else if (strcmp(token, "char") == 0) {
			if (!next_token(&data, name))
				return (false);
			const char *suffix = strrchr(name, '_');
			if (suffix == NULL || strcmp(suffix, "_bits") != 0 ||
			    !expect(&data, "[") || !expect(&data, "]") ||
			    !expect(&data, "=") || !expect(&data, "{"))
				return (false);
			found = true;
			break;
		}
	}
	if (!found || width == 0 || height == 0)
		return (false);

	size_t size = ((width + 7) / 8) * height;
	image->bits = xcalloc(size, 1);
	for (size_t i = 0; i < size; i++) {
		if (!next_token(&data, token) || !number(token, 255, &value))
			return (false);
		image->bits[i] = (unsigned char)value;
		if (i + 1 < size && !expect(&data, ","))
			return (false);
	}
	if (!next_token(&data, token))
		return (false);
	if (strcmp(token, ",") == 0 && !next_token(&data, token))
		return (false);
	if (strcmp(token, "}") != 0 || !expect(&data, ";"))
		return (false);
	image->width = (int)width;
	image->height = (int)height;
	return (true);
}

bool
cow_xbm_load(const char *path, struct cow_xbm_image *image, char **cause)
{
	memset(image, 0, sizeof(*image));
	FILE *file = fopen(path, "rb");
	if (file == NULL) {
		if (cause != NULL)
			xasprintf(cause, "%s: %s", path, strerror(errno));
		return (false);
	}
	char *data = NULL;
	bool ok = false;
	if (fseek(file, 0, SEEK_END) != 0)
		goto out;
	long len = ftell(file);
	if (len <= 0 || len > 16 * 1024 * 1024 ||
	    fseek(file, 0, SEEK_SET) != 0)
		goto out;
	data = xcalloc((size_t)len + 1, 1);
	if (fread(data, 1, (size_t)len, file) != (size_t)len ||
	    memchr(data, '\0', (size_t)len) != NULL)
		goto out;
	ok = parse_bitmap(data, image);
out:
	fclose(file);
	xfree(data);
	if (!ok) {
		cow_xbm_free(image);
		if (cause != NULL)
			xasprintf(cause, "%s: invalid or oversized X11 XBM", path);
	}
	return (ok);
}

void
cow_xbm_free(struct cow_xbm_image *image)
{
	xfree(image->bits);
	memset(image, 0, sizeof(*image));
}
