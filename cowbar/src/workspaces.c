/*
 * Copyright (c) 2026 Thomas Adam
 *
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */
/* River publishes CoW's desks to clients through ext-workspace-v1. */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wayland-client.h>

#include "ext-workspace-v1-client-protocol.h"
#include "workspaces.h"

struct output {
	struct wl_list	  link;
	struct wl_output *proxy;
	uint32_t	  global;
	bool		  removed;
	char		 *name;
};

struct group {
	struct wl_list			      link;
	struct ext_workspace_group_handle_v1 *proxy;
	cJSON				     *outputs;
};

struct workspace {
	struct wl_list			link;
	struct ext_workspace_handle_v1 *proxy;
	struct group		       *group;
	char			       *id, *name;
	uint32_t			nr, state;
	bool				coordinates;
};

static struct wl_display	       *display;
static struct wl_registry	       *registry;
static struct ext_workspace_manager_v1 *manager;
static uint32_t				manager_global;
static struct wl_list			outputs, groups, workspaces;
static cJSON			       *snapshot;
static bool				changed, failed;
static time_t				retry_at;

static void
outputs_collect(void)
{
	struct output *out, *tmp;
	wl_list_for_each_safe(out, tmp, &outputs, link)
	{
		if (!out->removed)
			continue;
		bool	      referenced = false;
		struct group *group;
		wl_list_for_each(group, &groups, link)
		{
			cJSON *global;
			cJSON_ArrayForEach(global, group->outputs)
			{
				if (global->valuedouble == out->global)
					referenced = true;
			}
		}
		if (referenced)
			continue;
		wl_output_release(out->proxy);
		wl_list_remove(&out->link);
		free(out->name);
		free(out);
	}
}

static void
workspace_id(void *data, struct ext_workspace_handle_v1 *proxy, const char *id)
{
	(void)proxy;
	struct workspace *ws = data;
	free(ws->id);
	ws->id = strdup(id);
}

static void
workspace_name(void *data, struct ext_workspace_handle_v1 *proxy,
    const char *name)
{
	(void)proxy;
	struct workspace *ws = data;
	free(ws->name);
	ws->name = strdup(name);
}

static void
workspace_coordinates(void *data, struct ext_workspace_handle_v1 *proxy,
    struct wl_array *coordinates)
{
	(void)proxy;
	struct workspace *ws = data;
	ws->coordinates	     = coordinates->size == sizeof(uint32_t);
	if (ws->coordinates)
		memcpy(&ws->nr, coordinates->data, sizeof(ws->nr));
}

static void
workspace_state(void *data, struct ext_workspace_handle_v1 *proxy,
    uint32_t state)
{
	(void)proxy;
	struct workspace *ws = data;
	ws->state	     = state;
}

static void
workspace_capabilities(void *data, struct ext_workspace_handle_v1 *proxy,
    uint32_t capabilities)
{
	(void)data;
	(void)proxy;
	(void)capabilities;
}

static void
workspace_free(struct workspace *ws)
{
	wl_proxy_destroy((struct wl_proxy *)ws->proxy);
	wl_list_remove(&ws->link);
	free(ws->id);
	free(ws->name);
	free(ws);
}

static void
workspace_removed(void *data, struct ext_workspace_handle_v1 *proxy)
{
	struct workspace *ws = data;
	ext_workspace_handle_v1_destroy(proxy);
	ws->proxy = NULL;
	/* The committed snapshot remains valid until the next done event. */
	wl_list_remove(&ws->link);
	free(ws->id);
	free(ws->name);
	free(ws);
}

static const struct ext_workspace_handle_v1_listener workspace_listener = {
	.id	      = workspace_id,
	.name	      = workspace_name,
	.coordinates  = workspace_coordinates,
	.state	      = workspace_state,
	.capabilities = workspace_capabilities,
	.removed      = workspace_removed,
};

static void
group_capabilities(void *data, struct ext_workspace_group_handle_v1 *proxy,
    uint32_t capabilities)
{
	(void)data;
	(void)proxy;
	(void)capabilities;
}

static void
group_output_enter(void *data, struct ext_workspace_group_handle_v1 *proxy,
    struct wl_output *output)
{
	(void)proxy;
	struct group  *group = data;
	struct output *out   = wl_output_get_user_data(output);
	cJSON_AddItemToArray(group->outputs, cJSON_CreateNumber(out->global));
}

static void
group_output_leave(void *data, struct ext_workspace_group_handle_v1 *proxy,
    struct wl_output *output)
{
	(void)proxy;
	struct group  *group = data;
	struct output *out   = wl_output_get_user_data(output);
	int	       i     = 0;
	cJSON	      *item;
	cJSON_ArrayForEach(item, group->outputs)
	{
		if (item->valuedouble == out->global) {
			cJSON_DeleteItemFromArray(group->outputs, i);
			break;
		}
		i++;
	}
}

static void
group_workspace_enter(void *data, struct ext_workspace_group_handle_v1 *proxy,
    struct ext_workspace_handle_v1 *workspace)
{
	(void)proxy;
	struct workspace *ws = ext_workspace_handle_v1_get_user_data(workspace);
	ws->group	     = data;
}

static void
group_workspace_leave(void *data, struct ext_workspace_group_handle_v1 *proxy,
    struct ext_workspace_handle_v1 *workspace)
{
	(void)data;
	(void)proxy;
	struct workspace *ws = ext_workspace_handle_v1_get_user_data(workspace);
	ws->group	     = NULL;
}

static void
group_free(struct group *group)
{
	struct workspace *ws;
	wl_list_for_each(ws, &workspaces, link)
	{
		if (ws->group == group)
			ws->group = NULL;
	}
	wl_list_remove(&group->link);
	cJSON_Delete(group->outputs);
	free(group);
}

static void
group_removed(void *data, struct ext_workspace_group_handle_v1 *proxy)
{
	ext_workspace_group_handle_v1_destroy(proxy);
	group_free(data);
}

static const struct ext_workspace_group_handle_v1_listener group_listener = {
	.capabilities	 = group_capabilities,
	.output_enter	 = group_output_enter,
	.output_leave	 = group_output_leave,
	.workspace_enter = group_workspace_enter,
	.workspace_leave = group_workspace_leave,
	.removed	 = group_removed,
};

static void
manager_group(void *data, struct ext_workspace_manager_v1 *proxy,
    struct ext_workspace_group_handle_v1 *handle)
{
	(void)data;
	(void)proxy;
	struct group *group = calloc(1, sizeof(*group));
	if (group == NULL) {
		ext_workspace_group_handle_v1_destroy(handle);
		failed = true;
		return;
	}
	group->proxy   = handle;
	group->outputs = cJSON_CreateArray();
	wl_list_insert(groups.prev, &group->link);
	ext_workspace_group_handle_v1_add_listener(handle, &group_listener,
	    group);
}

static void
manager_workspace(void *data, struct ext_workspace_manager_v1 *proxy,
    struct ext_workspace_handle_v1 *handle)
{
	(void)data;
	(void)proxy;
	struct workspace *ws = calloc(1, sizeof(*ws));
	if (ws == NULL) {
		ext_workspace_handle_v1_destroy(handle);
		failed = true;
		return;
	}
	ws->proxy = handle;
	wl_list_insert(workspaces.prev, &ws->link);
	ext_workspace_handle_v1_add_listener(handle, &workspace_listener, ws);
}

static void
manager_done(void *data, struct ext_workspace_manager_v1 *proxy)
{
	(void)data;
	(void)proxy;
	cJSON		 *next = cJSON_CreateArray();
	struct workspace *ws;
	wl_list_for_each(ws, &workspaces, link)
	{
		if (ws->group == NULL || !ws->coordinates)
			continue;
		cJSON *item = cJSON_CreateObject();
		cJSON_AddNumberToObject(item, "nr", ws->nr);
		cJSON_AddNumberToObject(item, "protocol_state", ws->state);
		cJSON_AddStringToObject(item, "id", ws->id ? ws->id : "");
		cJSON_AddStringToObject(item, "name", ws->name ? ws->name : "");
		cJSON_AddItemToObject(item, "outputs",
		    cJSON_Duplicate(ws->group->outputs, true));
		/* Coordinates define desk order, not object creation order. */
		int    index = 0;
		cJSON *other;
		cJSON_ArrayForEach(other, next)
		{
			if (cJSON_GetObjectItem(other, "nr")->valuedouble >
			    ws->nr)
				break;
			index++;
		}
		cJSON_InsertItemInArray(next, index, item);
	}
	cJSON_Delete(snapshot);
	snapshot = next;
	outputs_collect();
	changed = true;
}

static void
manager_finished(void *data, struct ext_workspace_manager_v1 *proxy)
{
	(void)data;
	(void)proxy;
	failed = true;
}

static const struct ext_workspace_manager_v1_listener manager_listener = {
	.workspace_group = manager_group,
	.workspace	 = manager_workspace,
	.done		 = manager_done,
	.finished	 = manager_finished,
};

static void
output_geometry(void *data, struct wl_output *proxy, int32_t x, int32_t y,
    int32_t width, int32_t height, int32_t subpixel, const char *make,
    const char *model, int32_t transform)
{
	(void)data;
	(void)proxy;
	(void)x;
	(void)y;
	(void)width;
	(void)height;
	(void)subpixel;
	(void)make;
	(void)model;
	(void)transform;
}

static void
output_mode(void *data, struct wl_output *proxy, uint32_t flags, int32_t width,
    int32_t height, int32_t refresh)
{
	(void)data;
	(void)proxy;
	(void)flags;
	(void)width;
	(void)height;
	(void)refresh;
}

static void
output_done(void *data, struct wl_output *proxy)
{
	(void)data;
	(void)proxy;
	changed = true;
}

static void
output_scale(void *data, struct wl_output *proxy, int32_t scale)
{
	(void)data;
	(void)proxy;
	(void)scale;
}

static void
output_name(void *data, struct wl_output *proxy, const char *name)
{
	(void)proxy;
	struct output *out = data;
	free(out->name);
	out->name = strdup(name);
}

static void
output_description(void *data, struct wl_output *proxy, const char *description)
{
	(void)data;
	(void)proxy;
	(void)description;
}

static const struct wl_output_listener output_listener = {
	.geometry    = output_geometry,
	.mode	     = output_mode,
	.done	     = output_done,
	.scale	     = output_scale,
	.name	     = output_name,
	.description = output_description,
};

static void
registry_global(void *data, struct wl_registry *proxy, uint32_t name,
    const char *interface, uint32_t version)
{
	(void)data;
	if (strcmp(interface, ext_workspace_manager_v1_interface.name) == 0 &&
	    manager == NULL) {
		manager_global = name;
		manager	       = wl_registry_bind(proxy, name,
			   &ext_workspace_manager_v1_interface, 1);
		ext_workspace_manager_v1_add_listener(manager,
		    &manager_listener, NULL);
	} else if (strcmp(interface, wl_output_interface.name) == 0 &&
	    version >= 4) {
		struct output *out = calloc(1, sizeof(*out));
		if (out == NULL) {
			failed = true;
			return;
		}
		out->global = name;
		out->proxy = wl_registry_bind(proxy, name, &wl_output_interface,
		    4);
		wl_list_insert(outputs.prev, &out->link);
		wl_output_add_listener(out->proxy, &output_listener, out);
	}
}

static void
registry_remove(void *data, struct wl_registry *proxy, uint32_t name)
{
	(void)data;
	(void)proxy;
	if (manager != NULL && manager_global == name)
		failed = true;
	/* output_leave can follow global_remove. Release the proxy only
	 * after its group membership has gone in a completed batch. */
	struct output *out;
	wl_list_for_each(out, &outputs, link)
	{
		if (out->global == name)
			out->removed = true;
	}
}

static const struct wl_registry_listener registry_listener = {
	.global	       = registry_global,
	.global_remove = registry_remove,
};

void
workspaces_finish(void)
{
	if (display == NULL)
		return;
	struct workspace *ws, *ws_tmp;
	wl_list_for_each_safe(ws, ws_tmp, &workspaces, link)
	{
		workspace_free(ws);
	}
	struct group *group, *group_tmp;
	wl_list_for_each_safe(group, group_tmp, &groups, link)
	{
		wl_proxy_destroy((struct wl_proxy *)group->proxy);
		group_free(group);
	}
	struct output *out, *out_tmp;
	wl_list_for_each_safe(out, out_tmp, &outputs, link)
	{
		wl_output_destroy(out->proxy);
		wl_list_remove(&out->link);
		free(out->name);
		free(out);
	}
	if (manager != NULL)
		wl_proxy_destroy((struct wl_proxy *)manager);
	wl_registry_destroy(registry);
	wl_display_disconnect(display);
	display = NULL;
	manager = NULL;
	cJSON_Delete(snapshot);
	snapshot = NULL;
	changed	 = true;
	failed	 = false;
}

void
workspaces_poll(struct pollfd *fd)
{
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	if (failed)
		workspaces_finish();
	if (display == NULL && now.tv_sec >= retry_at) {
		retry_at = now.tv_sec + 1;
		/* Avoid libwayland diagnostics when no Wayland session exists.
		 */
		if (getenv("XDG_RUNTIME_DIR") == NULL &&
		    getenv("WAYLAND_SOCKET") == NULL)
			return;
		display = wl_display_connect(NULL);
		if (display != NULL) {
			wl_list_init(&outputs);
			wl_list_init(&groups);
			wl_list_init(&workspaces);
			registry = wl_display_get_registry(display);
			wl_registry_add_listener(registry, &registry_listener,
			    NULL);
		}
	}
	if (display == NULL)
		return;
	if (wl_display_dispatch_pending(display) < 0 || failed) {
		workspaces_finish();
		return;
	}
	fd->fd	   = wl_display_get_fd(display);
	fd->events = POLLIN;
	if (wl_display_flush(display) < 0) {
		if (errno == EAGAIN)
			fd->events |= POLLOUT;
		else {
			workspaces_finish();
			fd->fd = -1;
		}
	}
}

void
workspaces_dispatch(short events)
{
	if (display == NULL)
		return;
	if ((events & (POLLERR | POLLHUP | POLLNVAL)) ||
	    ((events & POLLIN) && wl_display_dispatch(display) < 0) || failed)
		workspaces_finish();
}

bool
workspaces_changed(void)
{
	bool result = changed;
	changed	    = false;
	return result;
}

static bool
cow_workspace(const cJSON *workspace, const char *output)
{
	const char *id = cJSON_GetStringValue(
	    cJSON_GetObjectItem(workspace, "id"));
	if (id == NULL)
		return false;
	if (strncmp(id, "cow:global:", 11) == 0)
		id += 11;
	else if (strncmp(id, "cow:output:", 11) == 0) {
		id += 11;
		size_t len = strlen(output);
		if (strncmp(id, output, len) != 0 || id[len] != ':')
			return false;
		id += len + 1;
	} else
		return false;
	char nr[32];
	snprintf(nr, sizeof(nr), "%.0f",
	    cJSON_GetObjectItem(workspace, "nr")->valuedouble);
	return strcmp(id, nr) == 0;
}

/* Merge the last complete protocol batch with CoW-only desk attributes.
 * Never take names, membership or visibility from the JSON status stream
 * when the workspace protocol is available. */
bool
workspaces_apply(cJSON *state)
{
	if (snapshot == NULL)
		return false;
	cJSON *output;
	cJSON_ArrayForEach(output, cJSON_GetObjectItem(state, "outputs"))
	{
		const char *name = cJSON_GetStringValue(
		    cJSON_GetObjectItem(output, "name"));
		if (name == NULL)
			continue;
		cJSON	*desks	      = cJSON_CreateArray();
		unsigned active_count = 0;
		cJSON	*workspace;
		cJSON_ArrayForEach(workspace, snapshot)
		{
			bool   matches = false;
			cJSON *global;
			cJSON_ArrayForEach(global,
			    cJSON_GetObjectItem(workspace, "outputs"))
			{
				struct output *out;
				wl_list_for_each(out, &outputs, link)
				{
					if (out->global ==
						global->valuedouble &&
					    out->name != NULL &&
					    strcmp(out->name, name) == 0)
						matches = true;
				}
			}
			uint32_t flags = cJSON_GetObjectItem(workspace,
			    "protocol_state")
					     ->valuedouble;
			if (!matches ||
			    (flags & EXT_WORKSPACE_HANDLE_V1_STATE_HIDDEN))
				continue;
			cJSON *desk = cJSON_Duplicate(workspace, true);
			cJSON_DeleteItemFromObject(desk, "outputs");
			cJSON *nr	 = cJSON_GetObjectItem(desk, "nr");
			bool   collected = false;
			int    windows	 = 0;
			cJSON *extra;
			cJSON *metadata = cow_workspace(workspace, name) ?
			    cJSON_GetObjectItem(output, "desks") :
			    NULL;
			cJSON_ArrayForEach(extra, metadata)
			{
				cJSON *other = cJSON_GetObjectItem(extra, "nr");
				if (!cJSON_IsNumber(other) ||
				    other->valuedouble != nr->valuedouble)
					continue;
				collected = cJSON_IsTrue(
				    cJSON_GetObjectItem(extra, "collected"));
				cJSON *count = cJSON_GetObjectItem(extra,
				    "windows");
				if (cJSON_IsNumber(count))
					windows = count->valueint;
				break;
			}
			bool active = flags &
			    EXT_WORKSPACE_HANDLE_V1_STATE_ACTIVE;
			if (active)
				active_count++;
			cJSON *current = cJSON_GetObjectItem(output,
			    "current_desk");
			/* Both current and collected desks have the protocol's
			 * active bit. CoW's status distinguishes their colours.
			 */
			collected = active && collected &&
			    (!cJSON_IsNumber(current) ||
				current->valuedouble != nr->valuedouble);
			cJSON_AddBoolToObject(desk, "active",
			    active && !collected);
			cJSON_AddBoolToObject(desk, "collected", collected);
			cJSON_AddNumberToObject(desk, "windows", windows);
			cJSON_AddItemToArray(desks, desk);
		}
		cJSON *current	  = cJSON_GetObjectItem(output, "current_desk");
		cJSON *current_nr = NULL;
		cJSON *desk;
		cJSON_ArrayForEach(desk, desks)
		{
			cJSON *nr = cJSON_GetObjectItem(desk, "nr");
			/* A global group can include desks collected on another
			 * output. Use CoW's current desk to resolve multiple
			 * active workspaces without colouring those desks as
			 * current here. */
			if (active_count > 1 && cow_workspace(desk, name) &&
			    cJSON_IsNumber(current) &&
			    current->valuedouble != nr->valuedouble)
				cJSON_ReplaceItemInObject(desk, "active",
				    cJSON_CreateBool(false));
			if (cJSON_IsTrue(cJSON_GetObjectItem(desk, "active")))
				current_nr = nr;
		}
		cJSON_DeleteItemFromObject(output, "current_desk");
		cJSON_AddItemToObject(output, "current_desk",
		    current_nr != NULL ? cJSON_Duplicate(current_nr, false) :
					 cJSON_CreateNull());
		cJSON_DeleteItemFromObject(output, "desks");
		cJSON_AddItemToObject(output, "desks", desks);
	}
	return true;
}
