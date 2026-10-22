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
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <cJSON.h>

#include "cow/json_util.h"
#include "cow/shm_util.h"
#include "cow/module_config.h"

#define CHECK(expr)                                                          \
	do {                                                                   \
		if (!(expr)) {                                                  \
			fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, \
			    __LINE__, #expr);                                    \
			abort();                                                   \
		}                                                              \
	} while (0)

static void
test_json_copy(void)
{
	cJSON *obj = cJSON_CreateObject();
	char buf[5] = "old";

	cJSON_AddStringToObject(obj, "value", "abcdef");
	CHECK(cow_json_copy_string(obj, "value", buf, sizeof(buf)));
	CHECK(strcmp(buf, "abcd") == 0);
	CHECK(!cow_json_copy_string(obj, "missing", buf, sizeof(buf)));
	CHECK(buf[0] == '\0');
	cJSON_Delete(obj);
}

static void
test_integer_parsing(void)
{
	const char *invalid[] = { "", " ", "12x", "1.5", "2147483648",
	    "-2147483649", "4294967297", "9999999999999999999999999" };
	for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
		int value = 17;
		CHECK(!cow_module_config_parse_int(invalid[i], &value));
		CHECK(value == 17);
	}
	int value;
	char text[64];
	snprintf(text, sizeof(text), "%d", INT_MIN);
	CHECK(cow_module_config_parse_int(text, &value) && value == INT_MIN);
	snprintf(text, sizeof(text), "%d", INT_MAX);
	CHECK(cow_module_config_parse_int(text, &value) && value == INT_MAX);
	CHECK(cow_module_config_parse_int(" +42", &value) && value == 42);
	CHECK(!cow_module_config_parse_int(NULL, &value));
	CHECK(!cow_module_config_parse_int("1", NULL));
	const char *yes[] = { "true", "yes", "on", "1" };
	const char *no[] = { "false", "no", "off", "0" };
	for (size_t i = 0; i < 4; i++) {
		bool flag = false;
		CHECK(cow_module_config_parse_bool(yes[i], &flag) && flag);
		CHECK(cow_module_config_parse_bool(no[i], &flag) && !flag);
		CHECK(!cow_module_config_parse_bool("maybe", &flag) && !flag);
	}

	double numbers[] = { 1e100, -1e100, INFINITY, -INFINITY, NAN,
	    1.5, -0.5, (double)(LLONG_MAX / 2 + 1) * 2.0 };
	cJSON *obj = cJSON_CreateObject();
	for (size_t i = 0; i < sizeof(numbers) / sizeof(numbers[0]); i++) {
		cJSON_AddNumberToObject(obj, "value", numbers[i]);
		long long parsed = 17;
		CHECK(!cow_json_get_int(obj, "value", &parsed));
		CHECK(parsed == 17);
		cJSON_DeleteItemFromObject(obj, "value");
	}
	double valid[] = { 0, -42, 42, (double)LLONG_MIN,
	    nextafter((double)(LLONG_MAX / 2 + 1) * 2.0, 0) };
	for (size_t i = 0; i < sizeof(valid) / sizeof(valid[0]); i++) {
		cJSON_AddNumberToObject(obj, "value", valid[i]);
		long long parsed = 17;
		CHECK(cow_json_get_int(obj, "value", &parsed));
		CHECK((double)parsed == valid[i]);
		cJSON_DeleteItemFromObject(obj, "value");
	}
	cJSON_Delete(obj);
}

static void
test_frame_records(void)
{
	/* Canonical frame data wins for every orientation and for clipped or
	 * undecorated views. Consumers must not reconstruct it from metrics.
	 */
	const char *positions[] = { "top", "bottom", "left", "right" };
	int boxes[][4] = { {98,78,204,124}, {98,98,204,124},
	    {78,98,224,104}, {98,98,224,104}, {100,100,200,100}, {98,78,204,24} };
	for (size_t i = 0; i < 6; i++) {
		cJSON *obj = cJSON_CreateObject();
		cJSON_AddStringToObject(obj, "titlebar_position", positions[i % 4]);
		cJSON_AddNumberToObject(obj, "frame_x", boxes[i][0]);
		cJSON_AddNumberToObject(obj, "frame_y", boxes[i][1]);
		cJSON_AddNumberToObject(obj, "frame_width", boxes[i][2]);
		cJSON_AddNumberToObject(obj, "frame_height", boxes[i][3]);
		struct cow_box frame;
		CHECK(cow_json_get_box(obj, "frame_", &frame));
		CHECK(frame.x == boxes[i][0] && frame.y == boxes[i][1]);
		CHECK(frame.width == boxes[i][2] && frame.height == boxes[i][3]);
		cJSON_DeleteItemFromObject(obj, "frame_width");
		CHECK(!cow_json_get_box(obj, "frame_", &frame));
		CHECK(frame.width == boxes[i][2]);
		cJSON_AddNumberToObject(obj, "frame_width", INT_MAX);
		CHECK(!cow_json_get_box(obj, "frame_", &frame));
		cJSON_Delete(obj);
	}
}

static void
test_shm_size(void)
{
	int stride = 0;
	size_t size = 0;

	CHECK(cow_shm_argb8888_size(10, 20, &stride, &size));
	CHECK(stride == 40 && size == 800);
	CHECK(!cow_shm_argb8888_size(0, 20, &stride, &size));
	CHECK(!cow_shm_argb8888_size(INT_MAX, 20, &stride, &size));
}

int
main(void)
{
	test_json_copy();
	test_integer_parsing();
	test_frame_records();
	test_shm_size();
	return 0;
}
