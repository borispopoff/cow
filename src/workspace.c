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

#include <string.h>

#include "river-workspace-v1-client-protocol.h"
#include "cow/compat.h"
#include "cow/config.h"
#include "cow/desk_ops.h"
#include "cow/memory.h"
#include "cow/output.h"
#include "cow/update.h"
#include "cow/workspace.h"
#include "cow/wm.h"

/* Protocol objects mirror desks; they never own CoW's desk state. */
struct workspace_group {
	struct wl_list			 link, workspaces, outputs;
	struct river_workspace_group_v1 *proxy;
	struct cow_output *output; /* NULL for the global desktop mode. */
};
struct workspace_output {
	struct wl_list	   link;
	struct cow_output *output;
};
struct workspace {
	struct wl_list		   link;
	struct workspace_group	  *group;
	struct river_workspace_v1 *proxy;
	char			  *name;
	uint8_t			   nr;
	uint32_t		   state;
	bool			   seen;
};
struct workspace_request {
	struct wl_list	  link;
	struct workspace *workspace;
};

static struct river_workspace_manager_v1 *manager;
static uint32_t				  manager_name;
static bool				  global_mode;
static struct wl_list			  groups   = { &groups, &groups };
static struct wl_list			  requests = { &requests, &requests };

static void
workspace_activate(void *data, __unused struct river_workspace_v1 *proxy)
{
	struct workspace_request *request = xcalloc(1, sizeof(*request));
	request->workspace		  = data;
	wl_list_insert(requests.prev, &request->link);
	/* River follows this event with manage_start. */
}

static void
workspace_ignore(__unused void *data, __unused struct river_workspace_v1 *proxy)
{
}

static void
workspace_ignore_assign(__unused void	     *data,
    __unused struct river_workspace_v1	     *proxy,
    __unused struct river_workspace_group_v1 *group)
{
}

static const struct river_workspace_v1_listener workspace_listener = {
	.activate_requested   = workspace_activate,
	.deactivate_requested = workspace_ignore,
	.assign_requested     = workspace_ignore_assign,
	.remove_requested     = workspace_ignore,
};

static void
workspace_ignore_create(__unused void	     *data,
    __unused struct river_workspace_group_v1 *proxy, __unused const char *name)
{
}

static const struct river_workspace_group_v1_listener group_listener = {
	.create_workspace_requested = workspace_ignore_create,
};

static void
workspace_destroy(struct workspace *workspace)
{
	struct workspace_request *request, *next;
	wl_list_for_each_safe(request, next, &requests, link)
	{
		if (request->workspace != workspace)
			continue;
		wl_list_remove(&request->link);
		xfree(request);
	}
	river_workspace_v1_destroy(workspace->proxy);
	wl_list_remove(&workspace->link);
	xfree(workspace->name);
	xfree(workspace);
}

static void
group_destroy(struct workspace_group *group)
{
	struct workspace *workspace, *next;
	wl_list_for_each_safe(workspace, next, &group->workspaces, link)
	    workspace_destroy(workspace);
	struct workspace_output *member, *member_next;
	wl_list_for_each_safe(member, member_next, &group->outputs, link)
	{
		wl_list_remove(&member->link);
		xfree(member);
	}
	river_workspace_group_v1_destroy(group->proxy);
	wl_list_remove(&group->link);
	xfree(group);
}

static void
clear_groups(void)
{
	struct workspace_group *group, *next;
	wl_list_for_each_safe(group, next, &groups, link)
		group_destroy(group);
}

bool
cow_workspace_bind(struct wl_registry *registry, uint32_t name,
    const char *interface)
{
	if (strcmp(interface, river_workspace_manager_v1_interface.name) != 0)
		return (false);
	if (manager == NULL) {
		manager	     = wl_registry_bind(registry, name,
			 &river_workspace_manager_v1_interface, 1);
		manager_name = name;
		cow_update_request(COW_UPDATE_MANAGE);
	}
	return (true);
}

void
cow_workspace_fini(void)
{
	clear_groups();
	if (manager != NULL)
		river_workspace_manager_v1_destroy(manager);
	manager	     = NULL;
	manager_name = 0;
}

void
cow_workspace_remove(uint32_t name)
{
	if (manager != NULL && name == manager_name)
		cow_workspace_fini();
}

void
cow_workspace_output_destroy(struct cow_output *output)
{
	struct workspace_group *group, *next;
	wl_list_for_each_safe(group, next, &groups, link)
	{
		if (group->output == output) {
			group_destroy(group);
			continue;
		}
		struct workspace_output *member, *member_next;
		wl_list_for_each_safe(member, member_next, &group->outputs,
		    link)
		{
			if (member->output != output)
				continue;
			if (cow_wm.sequence == COW_WM_SEQUENCE_MANAGE)
				river_workspace_group_v1_output_remove(
				    group->proxy, output->river_output);
			wl_list_remove(&member->link);
			xfree(member);
		}
		if (wl_list_empty(&group->outputs))
			group_destroy(group);
	}
}

void
cow_workspace_apply_requests(void)
{
	bool global = cow_config->desktop_config == COW_DESKTOP_GLOBAL;
	/* Requests referring to the previous desktop model are obsolete. */
	if (global != global_mode) {
		clear_groups();
		global_mode = global;
	}
	while (!wl_list_empty(&requests)) {
		struct workspace_request *request;
		request = wl_container_of(requests.next, request, link);
		struct workspace  *workspace = request->workspace;
		struct cow_output *output    = workspace->group->output;
		if (output == NULL) {
			struct workspace_output *member;
			wl_list_for_each(member, &workspace->group->outputs,
			    link)
			{
				if (cow_desk_by_nr(member->output,
					workspace->nr) != NULL) {
					output = member->output;
					break;
				}
			}
		}
		uint8_t nr = workspace->nr;
		wl_list_remove(&request->link);
		xfree(request);
		if (output != NULL)
			cow_desk_switch(output, nr);
	}
}

static struct workspace_group *
group_for_output(struct cow_output *output)
{
	struct cow_output	*key = global_mode ? NULL : output;
	struct workspace_group	*group;
	struct workspace_output *member;
	wl_list_for_each(group, &groups, link)
	{
		if (group->output == key)
			goto found;
	}
	group	      = xcalloc(1, sizeof(*group));
	group->output = key;
	wl_list_init(&group->workspaces);
	wl_list_init(&group->outputs);
	group->proxy =
	    river_workspace_manager_v1_create_workspace_group(manager, 0);
	river_workspace_group_v1_add_listener(group->proxy, &group_listener,
	    group);
	wl_list_insert(groups.prev, &group->link);
found:
	wl_list_for_each(member, &group->outputs, link)
	{
		if (member->output == output)
			return (group);
	}
	member	       = xcalloc(1, sizeof(*member));
	member->output = output;
	wl_list_insert(group->outputs.prev, &member->link);
	river_workspace_group_v1_output_add(group->proxy, output->river_output);
	return (group);
}

static struct workspace *
workspace_for_desk(struct workspace_group *group, struct cow_desk *desk)
{
	struct workspace *workspace;
	wl_list_for_each(workspace, &group->workspaces, link)
	{
		if (workspace->nr == desk->nr)
			return (workspace);
	}
	workspace	 = xcalloc(1, sizeof(*workspace));
	workspace->group = group;
	workspace->nr	 = desk->nr;
	workspace->name	 = xstrdup(desk->name);
	char *id	 = NULL;
	if (global_mode)
		xasprintf(&id, "cow:global:%u", desk->nr);
	else if (desk->output->name != NULL)
		xasprintf(&id, "cow:output:%s:%u", desk->output->name,
		    desk->nr);
	workspace->proxy =
	    river_workspace_group_v1_create_workspace(group->proxy, id,
		desk->name, RIVER_WORKSPACE_V1_CAPABILITIES_ACTIVATE);
	xfree(id);
	river_workspace_v1_add_listener(workspace->proxy, &workspace_listener,
	    workspace);
	uint32_t	coordinate  = desk->nr;
	struct wl_array coordinates = {
		.size = sizeof(coordinate),
		.data = &coordinate,
	};
	river_workspace_v1_set_coordinates(workspace->proxy, &coordinates);
	wl_list_insert(group->workspaces.prev, &workspace->link);
	return (workspace);
}

void
cow_workspace_sync(void)
{
	if (manager == NULL)
		return;
	bool global = cow_config->desktop_config == COW_DESKTOP_GLOBAL;
	if (global != global_mode) {
		clear_groups();
		global_mode = global;
	}
	struct workspace_group *group;
	struct workspace       *workspace, *next;
	wl_list_for_each(group, &groups, link)
	{
		wl_list_for_each(workspace, &group->workspaces, link)
		    workspace->seen = false;
	}
	struct cow_output *output;
	wl_list_for_each(output, &cow_wm.outputs, wm_link)
	{
		if (output->removed)
			continue;
		group = group_for_output(output);
		struct cow_desk *desk;
		wl_list_for_each(desk, &output->desk_set.desks, set_link)
		{
			workspace = workspace_for_desk(group, desk);
			/* In global mode use the first output's name for each
			 * desk. */
			if (!workspace->seen &&
			    strcmp(workspace->name, desk->name) != 0) {
				xstrset(&workspace->name, desk->name);
				river_workspace_v1_set_name(workspace->proxy,
				    desk->name);
			}
			workspace->seen = true;
		}
	}
	wl_list_for_each(group, &groups, link)
	{
		wl_list_for_each_safe(workspace, next, &group->workspaces, link)
		{
			if (!workspace->seen) {
				workspace_destroy(workspace);
				continue;
			}
			uint32_t		 state = 0;
			struct workspace_output *member;
			wl_list_for_each(member, &group->outputs, link)
			{
				output = member->output;
				if ((output->current_desk != NULL &&
					output->current_desk->nr ==
					    workspace->nr) ||
				    (workspace->nr < 32 &&
					(output->collected_desks &
					    (1U << workspace->nr))))
					state |=
					    RIVER_WORKSPACE_V1_STATE_ACTIVE;
			}
			if (state != workspace->state) {
				workspace->state = state;
				river_workspace_v1_set_state(workspace->proxy,
				    state);
			}
		}
	}
}
