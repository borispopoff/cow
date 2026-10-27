#ifndef COW_MODULE_WINDOW_H
#define COW_MODULE_WINDOW_H
#include <stdbool.h>
#include <stdint.h>
#include "cow/cow_box.h"
#include "cJSON.h"

struct cow_module_window_state {
	char	       id[128];
	char	       container_window_id[128];
	char	       app_id[128];
	char	       title[256];
	char	       display_title[256];
	bool	       title_truncated;
	char	       container_id[128];
	char	       attachment_host[128];
	char	       attachment_slot[64];
	bool	       attachment_visible;
	struct cow_box frame;
	bool	       has_frame;
	bool	       has_extents;
	int	       frame_left, frame_top, frame_right, frame_bottom;
	uint64_t       raise_seq;
	char	       output[128];
	char	       icon[1024];
	int	       desk;
	int	       x, y;
	int	       vx, vy, w, h;
	int	       icon_vx, icon_vy, icon_w, icon_h;
	int	       focused;
	int	       iconified;
	bool	       container_hidden;
	int	       stack_order;
};

/* Decode one record without allocating a complete snapshot. Missing optional
 * fields retain defaults. Identity/path overflow and malformed numbers fail
 * atomically; presentation titles may be truncated.
 */
bool cow_module_window_parse(struct cow_module_window_state *, const cJSON *);
/* Prefer explicit size-independent extents; older records require an enclosing
 * frame.
 */
bool cow_module_window_extents(const struct cow_module_window_state *,
    int *left, int *top, int *extra_width, int *extra_height);
#endif
