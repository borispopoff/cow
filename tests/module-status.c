#undef NDEBUG
#include <assert.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <event2/buffer.h>
#include <event2/bufferevent.h>
#include <event2/event.h>
#include <event2/listener.h>
#include "cow/module_status.h"

static struct event_base *base;
static struct bufferevent *peers[3];
static int accepted, received;

static void
drained(struct bufferevent *bev, void *data)
{
	(void)data;
	if (evbuffer_get_length(bufferevent_get_output(bev)) == 0) {
		bufferevent_free(bev);
		peers[0] = NULL;
	}
}

static void
accept_peer(struct evconnlistener *listener, evutil_socket_t fd,
    struct sockaddr *address, int length, void *data)
{
	(void)listener; (void)address; (void)length; (void)data;
	assert(accepted < 3);
	int index = accepted++;
	struct bufferevent *bev = peers[index] =
	    bufferevent_socket_new(base, fd, BEV_OPT_CLOSE_ON_FREE);
	assert(bev);
	bufferevent_enable(bev, EV_READ | EV_WRITE);
	if (index == 0) {
		bufferevent_setcb(bev, NULL, drained, NULL, NULL);
		assert(bufferevent_write(bev, "first\npartial", 13) == 0);
	} else if (index == 1) {
		assert(bufferevent_write(bev, "01234567890123456", 17) == 0);
	} else {
		assert(bufferevent_write(bev, "third\n", 6) == 0);
	}
}

static void
line_received(const char *line, void *data)
{
	(void)data;
	assert(strcmp(line, received == 0 ? "first" : "third") == 0);
	if (++received == 2)
		event_base_loopbreak(base);
}

int
main(void)
{
	signal(SIGPIPE, SIG_IGN);
	char path[] = "/tmp/cow-status-XXXXXX";
	int fd = mkstemp(path);
	assert(fd >= 0);
	close(fd);
	assert(unlink(path) == 0);
	struct sockaddr_un address = { .sun_family = AF_UNIX };
	strcpy(address.sun_path, path);
	assert(setenv("COW_STATUS_SOCKET", path, 1) == 0);
	base = event_base_new();
	assert(base);
	struct evconnlistener *listener = evconnlistener_new_bind(base,
	    accept_peer, NULL, LEV_OPT_CLOSE_ON_FREE, 8,
	    (struct sockaddr *)&address, sizeof(address));
	assert(listener);
	struct cow_module_status_stream stream;
	assert(cow_module_status_stream_init(&stream, base, "test-status",
	    line_received, NULL));
	stream.max_line = 16;
	struct timeval deadline = { .tv_sec = 5 };
	assert(event_base_loopexit(base, &deadline) == 0);
	assert(event_base_dispatch(base) == 0);
	assert(received == 2 && accepted == 3);
	cow_module_status_stream_fini(&stream);
	for (int i = 0; i < 3; i++)
		if (peers[i]) bufferevent_free(peers[i]);
	evconnlistener_free(listener);
	event_base_free(base);
	assert(unlink(path) == 0);
	return 0;
}
