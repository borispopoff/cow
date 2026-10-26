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
/* Owns pending attachment discovery and host-relative slot geometry. */
#include <limits.h>
#include <fnmatch.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include "cow/view.h"
#include "cow/memory.h"
#include "cow/output.h"
#include "cow/stack.h"
#include "cow/update.h"
#include "cow/wm.h"
#include "container_internal.h"

struct pending_attachment {
	struct pending_attachment *next;
	struct cow_view		  *host;
	char			  *name, *app_id, *title;
	struct cow_box		   slot;
	struct timespec		   expires;
	bool			   visible, close;
};
static struct pending_attachment *pending_attachments;

void
cow_container_attach_cancel(struct cow_view *host, const char *name)
{
	struct pending_attachment **link = &pending_attachments;
	while (*link) {
		struct pending_attachment *p = *link;
		if (p->host != host || (name && strcmp(name, p->name))) {
			link = &p->next;
			continue;
		}
		*link = p->next;
		xfree(p->name);
		xfree(p->app_id);
		xfree(p->title);
		xfree(p);
		if (name)
			return;
	}
}

bool
cow_container_attach_wait(struct cow_view *host, const char *name,
    const char *app_id, const char *title, struct cow_box slot, bool visible,
    bool close)
{
	struct cow_container *c = cow_container_window_owner(host);
	if (!host || host->closed || !host->output || !host->desk ||
	    host->container_member || host->parent || (c && !c->attached) ||
	    !name || !*name || !app_id || !*app_id || slot.width < 1 ||
	    slot.width > 32768 || slot.height < 1 || slot.height > 32768)
		return false;
	cow_container_attach_cancel(host, name);
	struct pending_attachment *p = xcalloc(1, sizeof(*p));
	p->host			     = host;
	p->name			     = xstrdup(name);
	p->app_id		     = xstrdup(app_id);
	p->title		     = xstrdup0(title);
	p->slot			     = slot;
	p->visible		     = visible;
	p->close		     = close;
	clock_gettime(CLOCK_MONOTONIC, &p->expires);
	p->expires.tv_sec += 10;
	p->next		    = pending_attachments;
	pending_attachments = p;
	return true;
}

/* Consume only a new client, before its initial configure where possible.
 * Ambiguous matches are left to the module's ordinary discovery path.
 */
void
cow_container_attach_mapped(struct cow_view *view)
{
	/* On-map rules may have changed geometry or decorations since the
	 * initial configure. The attachment still owns both.
	 */
	if (cow_container_is_attached_client(view)) {
		container_apply_layout(cow_view_container(view));
		if (view->pending_resize) {
			view->x = view->pending_x;
			view->y = view->pending_y;
			cow_view_sync_vxy_from_global(view);
		}
		return;
	}
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	struct pending_attachment *match = NULL, *p;
	for (p = pending_attachments; p; p = p->next) {
		if (now.tv_sec > p->expires.tv_sec ||
		    (now.tv_sec == p->expires.tv_sec &&
			now.tv_nsec >= p->expires.tv_nsec) ||
		    !view->app_id || strcasecmp(view->app_id, p->app_id) ||
		    (p->title &&
			fnmatch(p->title, view->title ? view->title : "", 0)))
			continue;
		if (match)
			return;
		match = p;
	}
	if (match &&
	    cow_container_attach(match->host, view, match->name, match->slot,
		match->visible, match->close)) {
		/* Ordinary placement must not move a newly attached client. */
		view->placed = true;
		if (view->pending_resize) {
			view->x = view->pending_x;
			view->y = view->pending_y;
			cow_view_sync_vxy_from_global(view);
		}
		cow_container_attach_cancel(match->host, match->name);
	}
}

/* A module supplies slot rectangles; CoW owns the clients and their shared
 * visibility/stacking. No auxiliary toplevel is needed for these groups.
 */
void
cow_container_attachment_sync(struct cow_container *c)
{
	struct cow_view *host = c->frame_view;
	if (!host || host->closed || !host->output || !host->desk)
		return;
	struct cow_box frame = { host->x, host->y, host->content_width,
		host->content_height };
	if (host->pending_resize)
		frame = (struct cow_box) { host->pending_x, host->pending_y,
			host->pending_width, host->pending_height };
	bool changed = memcmp(&frame, &c->frame, sizeof(frame)) != 0;
	c->frame     = frame;
	c->output    = host->output;
	c->desk	     = host->desk;
	c->flags     = host->flags;
	struct cow_container_member *m;
	wl_list_for_each(m, &c->members, link)
	{
		struct cow_view *v   = m->view;
		struct cow_box	 box = m->pane->attachment;
		int64_t		 x   = (int64_t)frame.x + box.x;
		int64_t		 y   = (int64_t)frame.y + box.y;
		if (x < INT_MIN || x > INT_MAX - box.width || y < INT_MIN ||
		    y > INT_MAX - box.height)
			continue;
		box.x = (int)x;
		box.y = (int)y;
		changed |= memcmp(&box, &m->pane->layout.box, sizeof(box)) != 0;
		m->pane->layout.box = box;
		if (v->output != host->output || v->desk != host->desk) {
			wl_list_remove(&v->desk_views);
			wl_list_remove(&v->output_views);
			v->output = host->output;
			v->desk	  = host->desk;
			wl_list_insert(&v->desk->views, &v->desk_views);
			wl_list_insert(&v->output->visible_views,
			    &v->output_views);
			changed = true;
		}
		uint32_t mask  = COW_VIEW_STICKY_DESK_FLAG |
		    COW_VIEW_STICKY_PAGE_FLAG | COW_VIEW_ICONIFIED_FLAG;
		uint32_t flags = (v->flags & ~mask) | (host->flags & mask);
		changed |= flags != v->flags || v->layer != host->layer;
		v->flags = flags;
		v->layer = host->layer;
	}
	if (changed) {
		container_apply_layout(c);
		cow_stack_mark_dirty();
	}
}

bool
cow_container_attach(struct cow_view *host, struct cow_view *view,
    const char *name, struct cow_box slot, bool visible, bool close_with_host)
{
	struct cow_container *c = cow_container_window_owner(host);
	if (!host || host->closed || !host->output || !host->desk ||
	    host->container_member || host->parent || (c && !c->attached) ||
	    !name || !*name || slot.width < 1 || slot.height < 1 ||
	    slot.width > 32768 || slot.height > 32768)
		return false;
	struct cow_container_pane *pane = c ? cow_container_pane_find(c, name) :
					      NULL;
	if (!view && (!pane || !pane->active))
		return false;
	if (view &&
	    (view == host || view->closed || view->parent || view->fullscreen ||
		cow_container_window_view(view) ||
		(view->container_member && cow_view_pane(view) != pane) ||
		(pane && pane->active && pane->active->view != view)))
		return false;
	if (pane && pane->active && pane->layout.hidden == !visible &&
	    pane->close_with_host == close_with_host &&
	    memcmp(&pane->attachment, &slot, sizeof(slot)) == 0) {
		cow_container_attachment_sync(c);
		return true;
	}
	if (!c) {
		c = xcalloc(1, sizeof(*c));
		wl_list_init(&c->members);
		c->id	    = container_allocate_id();
		c->root	    = container_pane_create();
		c->attached = c->framed = c->persistent = true;
		c->output				= host->output;
		c->desk					= host->desk;
		c->flags				= host->flags;
		wl_list_insert(&cow_wm.containers, &c->wm_link);
		cow_container_set_frame(c, host);
	}
	if (!pane) {
		pane = c->root;
		if (pane->name || pane->layout.axis != COW_CONTAINER_LEAF) {
			pane = container_pane_create();
			struct cow_container_pane *branch =
			    container_pane_create();
			container_pane_branch_insert(c, &c->root->layout, &branch->layout,
			    &pane->layout, COW_CONTAINER_HORIZONTAL, false);
		}
		pane->name = xstrdup(name);
	}
	pane->attachment    = slot;
	pane->close_with_host = close_with_host;
	pane->layout.hidden = !visible;
	if (view && !view->container_member && !container_member_add(c, pane, view))
		return false;
	if (!c->active)
		c->active = pane->active;
	cow_container_attachment_sync(c);
	container_apply_layout(c);
	if (!visible && cow_wm_effective_focus() == pane->active->view)
		cow_wm_request_focus(host);
	cow_stack_mark_dirty();
	cow_update_request(COW_UPDATE_MANAGE | COW_UPDATE_STATUS);
	return true;
}

