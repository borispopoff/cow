#undef NDEBUG
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "cow/module_window.h"

int
main(void)
{
	cJSON *json = cJSON_Parse(
	    "{\"id\":\"test\",\"x\":100,\"y\":100,"
	    "\"width\":200,\"height\":100,\"raise_seq\":4294967297,"
	    "\"attachment_host\":\"host\",\"attachment_slot\":\"slot-0\","
	    "\"attachment_visible\":true}");
	assert(json);
	struct cow_module_window_state window = { 0 };
	assert(cow_module_window_parse(&window, json));
	assert(!window.has_frame && window.raise_seq == 4294967297LL);
	assert(!strcmp(window.attachment_host, "host") &&
	    window.attachment_visible);
	/* Real WM sequences are unsigned and start at the signed boundary. */
	cJSON *sequence = cJSON_GetObjectItem(json, "raise_seq");
	cJSON_SetNumberValue(sequence, 0x1p63);
	assert(cow_module_window_parse(&window, json));
	assert(window.raise_seq == (UINT64_C(1) << 63));
	cJSON_SetNumberValue(sequence, 0x1p64);
	assert(!cow_module_window_parse(&window, json));
	cJSON_SetNumberValue(sequence, -1);
	assert(!cow_module_window_parse(&window, json));
	cJSON_SetNumberValue(sequence, 0x1p63);
	int left, top, extra_w, extra_h;
	assert(!cow_module_window_extents(&window, &left, &top, &extra_w,
	    &extra_h));
	/* Top, bottom, left, right, undecorated/fullscreen frames. */
	int extents[][4] = {
		{ 2,  22, 4,  24 },
		  { 2,  2,  4,  24 },
		   { 22, 2,  24, 4  },
		{ 2,  2,	24, 4  },
		 { 0,  0,	 0,  0  }
	};
	for (size_t i = 0; i < sizeof(extents) / sizeof(extents[0]); i++) {
		cJSON_DeleteItemFromObject(json, "frame_x");
		cJSON_DeleteItemFromObject(json, "frame_y");
		cJSON_DeleteItemFromObject(json, "frame_width");
		cJSON_DeleteItemFromObject(json, "frame_height");
		cJSON_AddNumberToObject(json, "frame_x", 100 - extents[i][0]);
		cJSON_AddNumberToObject(json, "frame_y", 100 - extents[i][1]);
		cJSON_AddNumberToObject(json, "frame_width",
		    200 + extents[i][2]);
		cJSON_AddNumberToObject(json, "frame_height",
		    100 + extents[i][3]);
		assert(cow_module_window_parse(&window, json));
		assert(cow_module_window_extents(&window, &left, &top, &extra_w,
		    &extra_h));
		assert(left == extents[i][0] && top == extents[i][1]);
		assert(extra_w == extents[i][2] && extra_h == extents[i][3]);
	}
	/* A shaded frame is usable for picking but cannot supply resize
	 * extents.
	 */
	cJSON_SetNumberValue(cJSON_GetObjectItem(json, "frame_height"), 20);
	assert(cow_module_window_parse(&window, json) && window.has_frame);
	assert(!cow_module_window_extents(&window, &left, &top, &extra_w,
	    &extra_h));
	cJSON_AddNumberToObject(json, "frame_left", 2);
	cJSON_AddNumberToObject(json, "frame_top", 22);
	cJSON_AddNumberToObject(json, "frame_right", 2);
	cJSON_AddNumberToObject(json, "frame_bottom", 2);
	assert(cow_module_window_parse(&window, json));
	assert(cow_module_window_extents(&window, &left, &top, &extra_w,
	    &extra_h));
	assert(left == 2 && top == 22 && extra_w == 4 && extra_h == 24);
	struct cow_module_window_state saved = window;
	cJSON_SetNumberValue(cJSON_GetObjectItem(json, "width"), 1e100);
	assert(!cow_module_window_parse(&window, json));
	assert(memcmp(&window, &saved, sizeof(window)) == 0);
	cJSON_SetNumberValue(cJSON_GetObjectItem(json, "width"), 1.5);
	assert(!cow_module_window_parse(&window, json));
	cJSON_SetNumberValue(cJSON_GetObjectItem(json, "width"), 200);
	char long_string[1100];
	memset(long_string, 'x', sizeof(long_string) - 1);
	long_string[sizeof(long_string) - 1] = '\0';
	cJSON_AddStringToObject(json, "title", long_string);
	assert(
	    cow_module_window_parse(&window, json) && window.title_truncated);
	cJSON_AddStringToObject(json, "icon", long_string);
	assert(!cow_module_window_parse(&window, json));
	cJSON_DeleteItemFromObject(json, "icon");
	cJSON_DeleteItemFromObject(json, "id");
	cJSON_AddStringToObject(json, "id", long_string);
	assert(!cow_module_window_parse(&window, json));
	cJSON_Delete(json);
	return 0;
}
