#include <errno.h>
#include <string.h>
#include <event2/event.h>
#include <wayland-client.h>

#include "cow/wayland_events.h"

static bool
failed(struct cow_wayland_events *events)
{
	if (!events->failed) {
		events->failed = true;
		event_del(events->read_event);
		event_del(events->write_event);
		events->notify(events->data, false);
	}
	return false;
}

bool
cow_wayland_events_flush(struct cow_wayland_events *events)
{
	if (events->failed)
		return false;
	int n = wl_display_dispatch_pending(events->display);
	if (n < 0)
		return failed(events);
	if (n > 0)
		events->notify(events->data, true);
	if (wl_display_flush(events->display) >= 0) {
		event_del(events->write_event);
		return true;
	}
	if (errno != EAGAIN)
		return failed(events);
	if (!event_pending(events->write_event, EV_WRITE, NULL) &&
	    event_add(events->write_event, NULL) < 0)
		return failed(events);
	return true;
}

static void
read_ready(evutil_socket_t fd, short mask, void *data)
{
	(void)fd;
	(void)mask;
	struct cow_wayland_events *events = data;
	if (wl_display_dispatch(events->display) < 0)
		(void)failed(events);
	else
		events->notify(events->data, true);
}

static void
write_ready(evutil_socket_t fd, short mask, void *data)
{
	(void)fd;
	(void)mask;
	(void)cow_wayland_events_flush(data);
}

bool
cow_wayland_events_init(struct cow_wayland_events *events,
    struct event_base *base, struct wl_display *display,
    void (*notify)(void *, bool), void	       *data)
{
	if (events == NULL || base == NULL || display == NULL || notify == NULL)
		return false;
	*events = (struct cow_wayland_events) {
		.display = display,
		.notify	 = notify,
		.data	 = data,
	};
	int fd		    = wl_display_get_fd(display);
	events->read_event  = event_new(base, fd, EV_READ | EV_PERSIST,
	     read_ready, events);
	events->write_event = event_new(base, fd, EV_WRITE, write_ready,
	    events);
	if (events->read_event == NULL || events->write_event == NULL ||
	    event_add(events->read_event, NULL) < 0) {
		cow_wayland_events_fini(events);
		return false;
	}
	return true;
}

void
cow_wayland_events_fini(struct cow_wayland_events *events)
{
	if (events->read_event != NULL)
		event_free(events->read_event);
	if (events->write_event != NULL)
		event_free(events->write_event);
	memset(events, 0, sizeof(*events));
}
