#ifndef COW_MODULE_CLIENT_H
#define COW_MODULE_CLIENT_H

#include <stdbool.h>
#include <stddef.h>
#include <event2/bufferevent.h>

struct cow_module_request;
struct cow_module_client {
	struct event_base	  *base;
	const char		  *program;
	struct cow_module_request *first, *last;
	size_t			   queued;
};

/* Asynchronous connect plus client identity; caller owns the returned bev. */
struct bufferevent *cow_module_event_connect(struct event_base *, const char *,
    const char *, bufferevent_data_cb, bufferevent_event_cb, void *);

/* Requests are FIFO and never retried. A NULL reply means the outcome is
 * unknown. Callbacks may enqueue requests, but must not destroy the client.
 * fini cancels outstanding callbacks before the caller releases their data.
 */
typedef void (*cow_module_reply_fn)(const char *, void *);
void cow_module_client_init(struct cow_module_client *, struct event_base *,
    const char *);
bool cow_module_client_submit(struct cow_module_client *, const char *,
    cow_module_reply_fn, void *);
void cow_module_client_fini(struct cow_module_client *);

#endif
