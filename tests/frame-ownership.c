#undef NDEBUG
#include <assert.h>
#include "cow/view.h"
#include "cow/titlebar.h"
#include "cow/update.h"

int
main(void)
{
	struct cow_view view  = { .content_width = 200, .content_height = 100 };
	view.dec.border_width = 2;
	view.dec.title_thickness = view.dec.nominal_title_thickness = 20;
	view.cfg.titlebar.position = COW_TITLEBAR_LEFT;
	cow_update_reset();
	cow_view_reconcile_frame(&view);
	assert(view.use_ssd && view.dec.dirty);
	assert(cow_update_take() == (COW_UPDATE_MANAGE | COW_UPDATE_STATUS));
	struct cow_box frame = cow_view_frame_box(&view);
	assert(frame.x == -22 && frame.y == -2 && frame.width == 224 &&
	    frame.height == 104);
	struct cow_container_pane   pane      = { 0 };
	struct cow_container	    container = { .root = &pane };
	struct cow_container_member member    = { .view = &view,
		   .container				= &container,
		   .pane				= &pane };
	view.container_member		      = &member;
	pane.active			      = &member;
	assert(cow_view_has_frame(&view));
	pane.active = NULL;
	cow_view_reconcile_frame(&view);
	assert(!view.use_ssd);
	frame = cow_view_frame_box(&view);
	assert(frame.x == 0 && frame.width == 200);
	/* Inactive tabs still contribute nominal size requirements to layout.
	 */
	int w, h, x, y;
	cow_titlebar_layout_geometry(&view, 200, 100, &w, &h, &x, &y);
	assert(w == 224 && h == 104 && x == 22 && y == 2);
	pane.active	   = &member;
	pane.layout.hidden = true;
	cow_view_reconcile_frame(&view);
	assert(!view.use_ssd);
	pane.layout.hidden = false;
	container.attached = true;
	cow_view_reconcile_frame(&view);
	assert(!view.use_ssd);
	container.attached = false;
	cow_view_reconcile_frame(&view);
	assert(view.use_ssd);
	/* Activation and detachment cannot override fullscreen suppression. */
	view.fullscreen = true;
	cow_view_reconcile_frame(&view);
	assert(!view.use_ssd);
	view.container_member = NULL;
	cow_view_reconcile_frame(&view);
	assert(!view.use_ssd);
	frame = cow_view_frame_box(&view);
	assert(frame.width == 200 && frame.height == 100 && frame.x == 0);
	view.fullscreen = false;
	cow_view_reconcile_frame(&view);
	assert(view.use_ssd);
	cow_update_reset();
	cow_view_reconcile_frame(&view);
	assert(cow_update_take() == COW_UPDATE_NONE);
	return 0;
}
