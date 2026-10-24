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

#include "cow/json_util.h"

#include <stddef.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

bool
cow_json_get_int(const cJSON *obj, const char *key, long long *out)
{
	if (obj == NULL || key == NULL || out == NULL)
		return false;
	cJSON *v = cJSON_GetObjectItem((cJSON *)obj, key);
	if (!cJSON_IsNumber(v))
		return false;
	double number = v->valuedouble;
	/* LLONG_MAX rounds up in double precision. Use an exclusive upper
	 * bound so that rounding cannot admit an out-of-range conversion.
	 */
	double upper = (double)(LLONG_MAX / 2 + 1) * 2.0;
	if (!isfinite(number) || number < (double)LLONG_MIN || number >= upper)
		return false;
	long long value = (long long)number;
	if ((double)value != number)
		return false;
	*out = value;
	return true;
}

int
cow_json_int(const cJSON *obj, const char *key, int fallback)
{
	long long value;
	return cow_json_get_int(obj, key, &value) &&
	    value >= INT_MIN && value <= INT_MAX ? (int)value : fallback;
}

/* Decode x/y/width/height with an optional prefix, such as "frame_".
 * Reject incomplete boxes and edges that cannot be represented as ints.
 */
bool
cow_json_get_box(const cJSON *obj, const char *prefix, struct cow_box *out)
{
	const char *fields[] = { "x", "y", "width", "height" };
	int values[4];
	if (out == NULL || prefix == NULL)
		return false;
	for (size_t i = 0; i < 4; i++) {
		char key[64];
		int n = snprintf(key, sizeof(key), "%s%s", prefix, fields[i]);
		long long value;
		if (n < 0 || (size_t)n >= sizeof(key) ||
		    !cow_json_get_int(obj, key, &value) ||
		    value < INT_MIN || value > INT_MAX)
			return false;
		values[i] = (int)value;
	}
	if (values[2] < 0 || values[3] < 0 ||
	    (int64_t)values[0] + values[2] > INT_MAX ||
	    (int64_t)values[1] + values[3] > INT_MAX)
		return false;
	*out = (struct cow_box){ values[0], values[1], values[2], values[3] };
	return true;
}

bool
cow_json_get_bool(const cJSON *obj, const char *key, bool *out)
{
	if (obj == NULL || key == NULL || out == NULL)
		return false;
	cJSON *v = cJSON_GetObjectItem((cJSON *)obj, key);
	if (cJSON_IsBool(v)) {
		*out = cJSON_IsTrue(v);
		return true;
	}
	if (cJSON_IsNumber(v)) {
		*out = v->valuedouble != 0.0;
		return true;
	}
	return false;
}

bool
cow_json_get_string(const cJSON *obj, const char *key, const char **out)
{
	if (obj == NULL || key == NULL || out == NULL)
		return false;
	cJSON *v = cJSON_GetObjectItem((cJSON *)obj, key);
	if (!cJSON_IsString(v) || v->valuestring == NULL)
		return false;
	*out = v->valuestring;
	return true;
}

bool
cow_json_copy_string(const cJSON *obj, const char *key, char *dst,
    size_t dstsz)
{
	const char *value;

	if (dst == NULL || dstsz == 0)
		return false;
	dst[0] = '\0';
	if (!cow_json_get_string(obj, key, &value))
		return false;
	size_t len = strlen(value);
	if (len >= dstsz)
		len = dstsz - 1;
	memcpy(dst, value, len);
	dst[len] = '\0';
	return true;
}

/* Missing/null optional strings decode as empty. Never truncate identifiers. */
bool
cow_json_copy_string_exact(const cJSON *obj, const char *key, char *dst, size_t size)
{
 const cJSON *value = cJSON_GetObjectItemCaseSensitive(obj, key);
 if (!dst || size == 0) return false;
 if (!value || cJSON_IsNull(value)) {
  dst[0] = '\0';
  return true;
 }
 if (!cJSON_IsString(value) || strlen(value->valuestring) >= size) return false;
 memcpy(dst, value->valuestring, strlen(value->valuestring) + 1);
 return true;
}
