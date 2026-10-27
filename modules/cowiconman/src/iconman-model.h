#ifndef ICONMAN_MODEL_H
#define ICONMAN_MODEL_H

#include "cow/module_snapshot.h"

enum filter_value {
	FILTER_ANY,
	FILTER_CURRENT,
	FILTER_EXPLICIT,
	FILTER_SELF,
};

enum sort_mode {
	SORT_TITLE,
	SORT_APP,
	SORT_ID,
	SORT_NONE,
};

enum group_mode {
	GROUP_NONE,
	GROUP_APP,
	GROUP_TITLE,
	GROUP_OUTPUT,
	GROUP_DESK,
};

enum match_field {
	MATCH_TITLE,
	MATCH_APP,
	MATCH_ID,
};

struct match_rule {
	enum match_field field;
	int		 negate;
	char		 value[128];
};

typedef struct cow_module_output_state output_t;
typedef struct cow_module_window_state win_t;
typedef struct cow_module_snapshot state_t;

struct iconman_filter {
	enum filter_value output_filter, desk_filter, page_filter;
	const output_t *output;
	int show_self, desk_arg, page_x_arg, page_y_arg;
	const struct match_rule *matches;
	int n_matches;
};

const output_t *state_output_by_name(const state_t *, const char *);
const output_t *state_current_output(const state_t *);
int iconman_window_matches(const state_t *, const win_t *, const struct iconman_filter *);
int iconman_compare(const win_t *, const win_t *, enum sort_mode);
int iconman_group_compare(const win_t *, const win_t *, enum sort_mode, enum group_mode);
const char *iconman_group_key(const win_t *, char *, size_t, enum group_mode);
#endif
