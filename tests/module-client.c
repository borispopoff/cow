#undef NDEBUG
#include <assert.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <event2/buffer.h>
#include <event2/event.h>
#include <event2/listener.h>
#include "cow/module.h"
#include "cow/module_client.h"

static struct event_base  *base;
static struct bufferevent *peers[3];
static int		   accepted, completed, ticks;

static void
reply_fragment(evutil_socket_t fd, short events, void *data)
{
	(void)fd;
	(void)events;
	assert(bufferevent_write(data, "true}\n", 6) == 0);
}

static void
server_read(struct bufferevent *bev, void *data)
{
	(void)data;
	struct evbuffer *input = bufferevent_get_input(bev);
	for (;;) {
		char *line = evbuffer_readln(input, NULL, EVBUFFER_EOL_LF);
		if (!line)
			return;
		if (!strcmp(line, "second")) {
			assert(bufferevent_write(bev, "{\"ok\":", 6) == 0);
			struct timeval delay = { .tv_usec = 10000 };
			assert(event_base_once(base, -1, EV_TIMEOUT, reply_fragment,
			    bev, &delay) == 0);
		}
		free(line);
	}
}

static void
accept_cb(struct evconnlistener *listener, evutil_socket_t fd,
    struct sockaddr *address, int length, void *data)
{
	(void)listener;
	(void)address;
	(void)length;
	(void)data;
	assert(accepted < 3);
	int index    = accepted++;
	peers[index] = bufferevent_socket_new(base, fd, BEV_OPT_CLOSE_ON_FREE);
	assert(peers[index]);
	if (index == 1) {
		bufferevent_setcb(peers[index], server_read, NULL, NULL, NULL);
		bufferevent_enable(peers[index], EV_READ | EV_WRITE);
	} else if (index == 2) {
		bufferevent_free(peers[index]);
		peers[index] = NULL;
	}
	/* The first connection deliberately stalls without reading anything. */
}

static void
reply(const char *response, void *data)
{
	int expected = *(int *)data;
	assert(completed == expected);
	if (expected == 1)
		assert(response && !strcmp(response, "{\"ok\":true}"));
	else
		assert(response == NULL);
	completed++;
	if (completed == 3)
		event_base_loopbreak(base);
}

static void
tick(evutil_socket_t fd, short events, void *data)
{
	(void)fd;
	(void)events;
	(void)data;
	ticks++;
	assert(ticks <
	    200); /* Catch a lost completion without hanging the suite. */
}

int
main(void)
{
	signal(SIGPIPE, SIG_IGN);
	char path[] = "/tmp/cow-client-XXXXXX";
	int  temp   = mkstemp(path);
	assert(temp >= 0);
	close(temp);
	assert(unlink(path) == 0);
	struct sockaddr_un address = { .sun_family = AF_UNIX };
	strcpy(address.sun_path, path);
	assert(setenv("COW_IPC_SOCKET", path, 1) == 0);
	base = event_base_new();
	assert(base);
	struct evconnlistener *listener = evconnlistener_new_bind(base,
	    accept_cb, NULL, LEV_OPT_CLOSE_ON_FREE, 8,
	    (struct sockaddr *)&address, sizeof(address));
	assert(listener);
	struct cow_module_client client;
	cow_module_client_init(&client, base, "test-client");
	int order[] = { 0, 1, 2 };
	assert(cow_module_client_submit(&client, "first", reply, &order[0]));
	assert(cow_module_client_submit(&client, "second", reply, &order[1]));
	assert(cow_module_client_submit(&client, "third", reply, &order[2]));
	struct event  *timer	= event_new(base, -1, EV_PERSIST, tick, NULL);
	struct timeval interval = { .tv_usec = 10000 };
	assert(event_add(timer, &interval) == 0);
	assert(event_base_dispatch(base) == 0);
	assert(completed == 3 && accepted == 3 && ticks >= 2);
	/* Queue limits and cancellation do not call callbacks on released data.
	 */
	for (int i = 0; i < 64; i++)
		assert(cow_module_client_submit(&client, "cancel", reply,
		    &order[0]));
	assert(!cow_module_client_submit(&client, "overflow", NULL, NULL));
	cow_module_client_fini(&client);
	cow_module_client_fini(&client);
	assert(completed == 3);
	event_free(timer);
	for (int i = 0; i < 3; i++)
		if (peers[i])
			bufferevent_free(peers[i]);
	evconnlistener_free(listener);
	event_base_free(base);
	assert(unlink(path) == 0);
	return 0;
}
