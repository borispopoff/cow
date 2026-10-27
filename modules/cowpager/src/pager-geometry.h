#ifndef PAGER_GEOMETRY_H
#define PAGER_GEOMETRY_H
#include <stdbool.h>
#include "cow/module_snapshot.h"
typedef struct cow_module_output_state pout_t;
typedef struct {
	int x, y, w, h;
	int page_cols, page_rows;
	int tracked;
	const pout_t *tracked_output;
} canvas_t;
struct pager_rect { double x, y, w, h; };
int output_in_canvas(const canvas_t *, const pout_t *);
double canvas_page_x(const canvas_t *, const pout_t *, int);
double canvas_page_y(const canvas_t *, const pout_t *, int);
bool pager_window_rect(const canvas_t *, const pout_t *,
    const struct cow_module_window_state *, int, int,
    double, double, double, double, struct pager_rect *);
#endif
