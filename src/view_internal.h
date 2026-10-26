#ifndef COW_VIEW_INTERNAL_H
#define COW_VIEW_INTERNAL_H
struct cow_view;
/* Called by view teardown; icon resources remain owned by view-icon.c. */
void view_icon_destroy(struct cow_view *);
#endif
