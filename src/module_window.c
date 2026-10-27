#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "cow/json_util.h"
#include "cow/module_window.h"

bool
cow_module_window_parse(struct cow_module_window_state *window,
    const cJSON					       *item)
{
	if (!window || !cJSON_IsObject(item))
		return false;
	struct cow_module_window_state next = { 0 };
#define STRING(field)                                             \
	if (!cow_json_copy_string_exact(item, #field, next.field, \
		sizeof(next.field)))                              \
	return false
	STRING(id);
	STRING(container_window_id);
	STRING(container_id);
	STRING(app_id);
	STRING(output);
	STRING(icon);
	STRING(attachment_host);
	STRING(attachment_slot);
#undef STRING
	if (!next.id[0])
		return false;
	cow_json_copy_string(item, "title", next.title, sizeof(next.title));
	cow_json_copy_string(item, "display_title", next.display_title,
	    sizeof(next.display_title));
	const char *title = NULL;
	if (cow_json_get_string(item, "title", &title))
		next.title_truncated = strlen(title) >= sizeof(next.title);
#define NUMBER(key, field)                                           \
	do {                                                         \
		if (cJSON_HasObjectItem(item, key)) {                \
			long long number;                            \
			if (!cow_json_get_int(item, key, &number) || \
			    number < INT_MIN || number > INT_MAX)    \
				return false;                        \
			next.field = (int)number;                    \
		}                                                    \
	} while (0)
	NUMBER("desk", desk);
	NUMBER("x", x);
	NUMBER("y", y);
	NUMBER("vx", vx);
	NUMBER("vy", vy);
	NUMBER("width", w);
	NUMBER("height", h);
	NUMBER("icon_vx", icon_vx);
	NUMBER("icon_vy", icon_vy);
	NUMBER("icon_width", icon_w);
	NUMBER("icon_height", icon_h);
	NUMBER("stack_order", stack_order);
	NUMBER("frame_left", frame_left);
	NUMBER("frame_top", frame_top);
	NUMBER("frame_right", frame_right);
	NUMBER("frame_bottom", frame_bottom);
#undef NUMBER
	if (next.w < 0 || next.h < 0 || next.icon_w < 0 || next.icon_h < 0)
		return false;
#define BOOLEAN(field)             \
	next.field = cJSON_IsTrue( \
	    cJSON_GetObjectItemCaseSensitive(item, #field))
	BOOLEAN(focused);
	BOOLEAN(iconified);
	BOOLEAN(container_hidden);
	BOOLEAN(attachment_visible);
#undef BOOLEAN
	const cJSON *sequence = cJSON_GetObjectItemCaseSensitive(item, "raise_seq");
	if (sequence != NULL) {
		/* The WM starts this unsigned counter near UINT64_MAX / 2.
		 * Its JSON number is approximate; stack_order is the exact rank.
		 */
		double value = sequence->valuedouble;
		if (!cJSON_IsNumber(sequence) || !isfinite(value) ||
		    value < 0 || value >= 0x1p64 || trunc(value) != value)
			return false;
		next.raise_seq = (uint64_t)value;
	}
	if (cJSON_HasObjectItem(item, "frame_x") ||
	    cJSON_HasObjectItem(item, "frame_y") ||
	    cJSON_HasObjectItem(item, "frame_width") ||
	    cJSON_HasObjectItem(item, "frame_height")) {
		if (!cow_json_get_box(item, "frame_", &next.frame))
			return false;
		next.has_frame = true;
	}

	const char *edges[]    = { "frame_left", "frame_top", "frame_right",
		   "frame_bottom" };
	unsigned    edge_count = 0;
	for (size_t i = 0; i < 4; i++)
		edge_count += cJSON_HasObjectItem(item, edges[i]);
	if (edge_count) {
		if (edge_count != 4 || next.frame_left < 0 ||
		    next.frame_top < 0 || next.frame_right < 0 ||
		    next.frame_bottom < 0 ||
		    (int64_t)next.frame_left + next.frame_right > INT_MAX ||
		    (int64_t)next.frame_top + next.frame_bottom > INT_MAX)
			return false;
		next.has_extents = true;
	}
	*window = next;
	return true;
}

bool
cow_module_window_extents(const struct cow_module_window_state *window,
    int *left, int *top, int *extra_width, int *extra_height)
{
	if (window->has_extents) {
		*left	      = window->frame_left;
		*top	      = window->frame_top;
		*extra_width  = window->frame_left + window->frame_right;
		*extra_height = window->frame_top + window->frame_bottom;
		return true;
	}
	if (!window->has_frame)
		return false;
	int64_t x = (int64_t)window->x - window->frame.x;
	int64_t y = (int64_t)window->y - window->frame.y;
	int64_t w = (int64_t)window->frame.width - window->w;
	int64_t h = (int64_t)window->frame.height - window->h;
	if (x < 0 || y < 0 || w < x || h < y || w > INT_MAX || h > INT_MAX)
		return false;
	*left	      = (int)x;
	*top	      = (int)y;
	*extra_width  = (int)w;
	*extra_height = (int)h;
	return true;
}
