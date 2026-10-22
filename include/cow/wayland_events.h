#ifndef COW_WAYLAND_EVENTS_H
#define COW_WAYLAND_EVENTS_H

#include <stdbool.h>

struct wl_display;
struct event;
struct event_base;

/* The caller owns the display and event base. notify(false) reports a fatal
 * transport error; notify(true) allows application work after dispatch.
 */
struct cow_wayland_events {
	struct wl_display *display;
	struct event	  *read_event, *write_event;
	void (*notify)(void *, bool);
	void *data;
	bool  failed;
};

bool cow_wayland_events_init(struct cow_wayland_events *, struct event_base *,
    struct wl_display *, void (*)(void *, bool), void *);
/* Dispatch already queued events and flush before waiting on the event base. */
bool cow_wayland_events_flush(struct cow_wayland_events *);
void cow_wayland_events_fini(struct cow_wayland_events *);

#endif
