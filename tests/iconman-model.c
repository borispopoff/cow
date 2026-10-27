#undef NDEBUG
#include <assert.h>
#include <limits.h>
#include <string.h>
#include "../modules/cowiconman/src/iconman-model.h"

int
main(void)
{
	output_t output = { .name = "one", .current = 1,
	    .current_desk = 2, .output_w = 1920, .output_h = 1080 };
	state_t state = { .outs = &output, .n_outs = 1 };
	win_t window = { .id = "1", .app_id = "terminal", .title = "Shell",
	    .output = "one", .desk = 2, .vx = 10, .vy = 20, .w = 100, .h = 80 };
	struct iconman_filter filter = { .output_filter = FILTER_CURRENT,
	    .desk_filter = FILTER_CURRENT, .page_filter = FILTER_CURRENT,
	    .output = &output };
	assert(iconman_window_matches(&state, &window, &filter));
	window.desk = 3;
	assert(!iconman_window_matches(&state, &window, &filter));
	window.desk = 2;
	window.vx = 1920;
	assert(!iconman_window_matches(&state, &window, &filter));
	window.vx = 1919;
	assert(iconman_window_matches(&state, &window, &filter));
	/* Inputs are valid ints; intermediate page coordinates need 64 bits. */
	filter.page_filter = FILTER_EXPLICIT;
	filter.page_x_arg = INT_MAX;
	window.vx = INT_MAX - 10;
	assert(!iconman_window_matches(&state, &window, &filter));
	filter.page_filter = FILTER_ANY;
	struct match_rule match = { .field = MATCH_TITLE, .value = "sHeLl" };
	filter.matches = &match;
	filter.n_matches = 1;
	assert(iconman_window_matches(&state, &window, &filter));
	match.negate = 1;
	assert(!iconman_window_matches(&state, &window, &filter));
	filter.n_matches = 0;
	strcpy(window.app_id, "cowiconman");
	assert(!iconman_window_matches(&state, &window, &filter));
	filter.show_self = 1;
	assert(iconman_window_matches(&state, &window, &filter));
	filter.output = NULL;
	assert(!iconman_window_matches(&state, &window, &filter));
	win_t other = window;
	strcpy(other.id, "2");
	assert(iconman_compare(&window, &other, SORT_TITLE) < 0);
	assert(iconman_compare(&window, &other, SORT_NONE) == 0);
	strcpy(other.title, "apple");
	assert(iconman_compare(&window, &other, SORT_TITLE) > 0);
	strcpy(other.output, "two");
	assert(iconman_group_compare(&window, &other, SORT_TITLE, GROUP_OUTPUT) < 0);
	char label[32];
	assert(strcmp(iconman_group_key(&window, label, sizeof(label), GROUP_DESK), "desk 2") == 0);
	return 0;
}
