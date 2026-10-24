#undef NDEBUG
#include <assert.h>
#include <errno.h>
#include <sys/socket.h>
#include <unistd.h>
#include <event2/event.h>
#include <wayland-client.h>
#include "cow/wayland_events.h"

struct wl_display {
	int fd, pending, blocked, flushes, error;
};
static int notifications, failures;
int
wl_display_get_fd(struct wl_display *d)
{
	return d->fd;
}
int
wl_display_dispatch_pending(struct wl_display *d)
{
	int n	   = d->pending;
	d->pending = 0;
	return n;
}
int
wl_display_dispatch(struct wl_display *d)
{
	char byte;
	return read(d->fd, &byte, 1) == 1 ? 1 : -1;
}
int
wl_display_flush(struct wl_display *d)
{
	d->flushes++;
	if (d->error || d->blocked) {
		errno = d->error ? d->error : EAGAIN;
		return -1;
	}
	return 0;
}
static void
notify(void *data, bool ok)
{
	assert(data == &notifications);
	if (ok)
		notifications++;
	else
		failures++;
}
int
main(void)
{
	int sockets[2];
	assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
	struct event_base *base = event_base_new();
	assert(base);
	struct wl_display	  display = { .fd = sockets[0],
			.pending		  = 1,
			.blocked		  = 1 };
	struct cow_wayland_events events  = { 0 };
	assert(cow_wayland_events_init(&events, base, &display, notify,
	    &notifications));
	assert(cow_wayland_events_flush(&events));
	assert(notifications == 1 && failures == 0);
	assert(event_pending(events.write_event, EV_WRITE, NULL));
	/* A writable notification retries a previously blocked flush. */
	display.blocked = 0;
	assert(event_base_loop(base, EVLOOP_ONCE | EVLOOP_NONBLOCK) == 0);
	assert(display.flushes == 2);
	assert(!event_pending(events.write_event, EV_WRITE, NULL));
	assert(write(sockets[1], "x", 1) == 1);
	assert(event_base_loop(base, EVLOOP_ONCE | EVLOOP_NONBLOCK) == 0);
	assert(notifications == 2);
	/* EOF stops both watchers and reports the failure exactly once. */
	close(sockets[1]);
	assert(event_base_loop(base, EVLOOP_ONCE | EVLOOP_NONBLOCK) == 0);
	assert(failures == 1);
	assert(!cow_wayland_events_flush(&events));
	assert(failures == 1);
	assert(!event_pending(events.read_event, EV_READ, NULL));
	cow_wayland_events_fini(&events);
	/* Fatal flush errors and pending-dispatch errors share cleanup. */
	assert(cow_wayland_events_init(&events, base, &display, notify,
	    &notifications));
	display.error = EPIPE;
	assert(!cow_wayland_events_flush(&events));
	assert(failures == 2);
	cow_wayland_events_fini(&events);
	display.error	= 0;
	display.pending = -1;
	assert(cow_wayland_events_init(&events, base, &display, notify,
	    &notifications));
	assert(!cow_wayland_events_flush(&events));
	assert(failures == 3);
	cow_wayland_events_fini(&events);
	cow_wayland_events_fini(&events);
	close(sockets[0]);
	event_base_free(base);
	return 0;
}
