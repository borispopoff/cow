#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <event2/buffer.h>
#include <event2/event.h>
#include "cow/module.h"
#include "cow/module_client.h"

struct bufferevent *
cow_module_event_connect(struct event_base *base, const char *program,
    const char *path, bufferevent_data_cb read_cb,
    bufferevent_event_cb event_cb, void *data)
{
	struct sockaddr_un address = { .sun_family = AF_UNIX };
	if (!program || !*program ||
	    strlen(program) > COW_MODULE_CLIENT_NAME_MAX ||
	    strpbrk(program, "\r\n") ||
	    strlen(path) >= sizeof(address.sun_path))
		return NULL;
	strcpy(address.sun_path, path);
	int fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd < 0)
		return NULL;
	if (evutil_make_socket_nonblocking(fd) < 0 ||
	    evutil_make_socket_closeonexec(fd) < 0) {
		close(fd);
		return NULL;
	}
#ifdef SO_NOSIGPIPE
	int one = 1;
	if (setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one)) < 0) {
		close(fd);
		return NULL;
	}
#endif
	struct bufferevent *bev = bufferevent_socket_new(base, fd,
	    BEV_OPT_CLOSE_ON_FREE | BEV_OPT_DEFER_CALLBACKS);
	if (!bev) {
		close(fd);
		return NULL;
	}
	bufferevent_setcb(bev, read_cb, NULL, event_cb, data);
	if (evbuffer_add_printf(bufferevent_get_output(bev), "%s%s\n",
		COW_MODULE_HELLO, program) < 0 ||
	    bufferevent_enable(bev, EV_READ | EV_WRITE) < 0 ||
	    bufferevent_socket_connect(bev, (struct sockaddr *)&address,
		sizeof(address)) < 0) {
		bufferevent_free(bev);
		return NULL;
	}
	return bev;
}

struct cow_module_request {
	struct cow_module_request *next;
	struct cow_module_client  *client;
	struct bufferevent	  *bev;
	struct event		  *timer;
	char			  *command;
	cow_module_reply_fn	   callback;
	void			  *data;
};

static void start(struct cow_module_request *);

static void
request_free(struct cow_module_request *request)
{
	if (request->bev)
		bufferevent_free(request->bev);
	event_free(request->timer);
	free(request->command);
	free(request);
}

static void
finish(struct cow_module_request *request, const char *response)
{
	struct cow_module_client *client = request->client;
	client->first			 = request->next;
	if (!client->first)
		client->last = NULL;
	client->queued--;
	/* Start the next request before invoking application code, so a
	 * callback submitting another command cannot start the same request
	 * twice.
	 */
	if (client->first)
		start(client->first);
	if (request->callback)
		request->callback(response, request->data);
	request_free(request);
}

static void
read_cb(struct bufferevent *bev, void *data)
{
	struct cow_module_request *request = data;
	struct evbuffer		  *input   = bufferevent_get_input(bev);
	struct evbuffer_ptr	   end = evbuffer_search_eol(input, NULL, NULL,
		   EVBUFFER_EOL_LF);
	if (end.pos < 0) {
		if (evbuffer_get_length(input) > COW_MODULE_RESPONSE_MAX)
			finish(request, NULL);
		return;
	}
	if ((size_t)end.pos > COW_MODULE_RESPONSE_MAX) {
		finish(request, NULL);
		return;
	}
	char *line = evbuffer_readln(input, NULL, EVBUFFER_EOL_LF);
	finish(request, line);
	free(line);
}

static void
event_cb(struct bufferevent *bev, short events, void *data)
{
	(void)bev;
	if (events & (BEV_EVENT_EOF | BEV_EVENT_ERROR | BEV_EVENT_TIMEOUT))
		finish(data, NULL);
}

static void
timeout_cb(evutil_socket_t fd, short events, void *data)
{
	(void)fd;
	(void)events;
	finish(data, NULL);
}

static void
start(struct cow_module_request *request)
{
	struct cow_module_client *client = request->client;
	char			  path[COW_MODULE_SOCKET_PATH_MAX];
	if (cow_module_cmd_path(path, sizeof(path), client->program))
		request->bev = cow_module_event_connect(client->base,
		    client->program, path, read_cb, event_cb, request);
	if (request->bev &&
	    evbuffer_add_printf(bufferevent_get_output(request->bev), "%s\n",
		request->command) >= 0) {
		struct timeval timeout = { .tv_sec = COW_MODULE_TIMEOUT_MS /
			    1000,
			.tv_usec = (COW_MODULE_TIMEOUT_MS % 1000) * 1000 };
		if (evtimer_add(request->timer, &timeout) == 0)
			return;
	}
	/* Keep all completions asynchronous, including immediate connect
	 * failure.
	 */
	event_active(request->timer, EV_TIMEOUT, 0);
}

void
cow_module_client_init(struct cow_module_client *client,
    struct event_base *base, const char *program)
{
	*client = (struct cow_module_client) { .base = base,
		.program			     = program };
}

bool
cow_module_client_submit(struct cow_module_client *client, const char *command,
    cow_module_reply_fn callback, void *data)
{
	if (!client->base || !command || client->queued >= 64 ||
	    strlen(command) > 256 * 1024)
		return false;
	struct cow_module_request *request = calloc(1, sizeof(*request));
	if (!request)
		return false;
	request->client	  = client;
	request->callback = callback;
	request->data	  = data;
	request->command  = strdup(command);
	request->timer	  = evtimer_new(client->base, timeout_cb, request);
	if (!request->command || !request->timer) {
		if (request->timer)
			event_free(request->timer);
		free(request->command);
		free(request);
		return false;
	}
	if (client->last)
		client->last->next = request;
	else
		client->first = request;
	client->last = request;
	client->queued++;
	if (client->first == request)
		start(request);
	return true;
}

void
cow_module_client_fini(struct cow_module_client *client)
{
	while (client->first) {
		struct cow_module_request *next = client->first->next;
		request_free(client->first);
		client->first = next;
	}
	*client = (struct cow_module_client) { 0 };
}
