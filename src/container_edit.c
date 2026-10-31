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
/* Layout editing builds a replacement tree before touching live panes. */
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <cJSON.h>
#include "cow/container.h"
#include "cow/json_util.h"
#include "cow/memory.h"
#include "cow/update.h"
#include "cow/view.h"
#include "container_internal.h"

/* This is a change token, not a security hash. Include topology, pane state
 * and membership, but exclude focus and application titles.
 */
static uint64_t
hash_bytes(uint64_t h, const char *s)
{
	for (; s && *s; s++)
		h = (h ^ (unsigned char)*s) * UINT64_C(1099511628211);
	return (h ^ 255) * UINT64_C(1099511628211);
}

static uint64_t
hash_layout(uint64_t h, struct cow_container_layout *n)
{
	struct cow_container_pane *p = container_pane_from_layout(n);
	char			   text[160];
	snprintf(text, sizeof text, "%d:%u:%d:%d:%d:%d:%d", n->axis, n->share,
	    p->id, n->hidden, n->collapsed, p->title_hidden, p->zoom);
	h = hash_bytes(h, text);
	h = hash_bytes(h, p->name);
	if (n->axis != COW_CONTAINER_LEAF) {
		h = hash_layout(h, n->child[0]);
		h = hash_layout(h, n->child[1]);
	} else {
		struct cow_container_member *m;
		wl_list_for_each(m, &p->tabs, pane_link)
		    h = hash_bytes(h, m->view->identifier);
	}
	return h;
}

void
cow_container_edit_token(struct cow_container *c, char token[17])
{
	uint64_t h = hash_bytes(UINT64_C(14695981039346656037), c->name);
	char	 frame[96];
	snprintf(frame, sizeof frame, "%d:%d:%d", c->id, c->frame.width,
	    c->frame.height);
	h = hash_layout(hash_bytes(h, frame), &c->root->layout);
	snprintf(token, 17, "%016" PRIx64, h);
}

struct edit_node {
	struct cow_container_layout saved_layout;
	char			   *saved_name;
	struct cow_container_pane  *pane, *original;
	struct edit_node	   *child[2];
};

static void
edit_free(struct edit_node *n)
{
	if (!n)
		return;
	edit_free(n->child[0]);
	edit_free(n->child[1]);
	if (n->pane) {
		xfree(n->pane->name);
		xfree(n->pane);
	}
	xfree(n);
}

static bool
edit_contains(struct edit_node *n, struct cow_container_pane *p)
{
	return n &&
	    (n->original == p || edit_contains(n->child[0], p) ||
		edit_contains(n->child[1], p));
}

static struct edit_node *
edit_read(struct cow_container *c, cJSON *json, unsigned depth,
    struct cow_container_pane **used, size_t *count)
{
	if (!cJSON_IsObject(json) || depth >= 64 || *count >= 256)
		return NULL;
	struct edit_node *n = xcalloc(1, sizeof *n);
	n->pane		    = container_pane_create();
	cJSON *axis	    = cJSON_GetObjectItemCaseSensitive(json, "axis");
	if (axis) {
		if (!cJSON_IsString(axis))
			goto fail;
		n->pane->layout.axis = !strcmp(axis->valuestring,
					   "horizontal") ?
		    COW_CONTAINER_HORIZONTAL :
		    !strcmp(axis->valuestring, "vertical") ?
		    COW_CONTAINER_VERTICAL :
		    COW_CONTAINER_LEAF;
		long long share;
		if (n->pane->layout.axis == COW_CONTAINER_LEAF ||
		    !cow_json_get_int(json, "share", &share) || share < 1 ||
		    share > 9999)
			goto fail;
		n->pane->layout.share = share;
		const char *keys[]    = { "first", "second" };
		for (int i = 0; i < 2; i++) {
			n->child[i] = edit_read(c,
			    cJSON_GetObjectItemCaseSensitive(json, keys[i]),
			    depth + 1, used, count);
			if (!n->child[i])
				goto fail;
			n->pane->layout.child[i] = &n->child[i]->pane->layout;
			n->child[i]->pane->layout.parent = &n->pane->layout;
		}
	} else {
		cJSON *name = cJSON_GetObjectItemCaseSensitive(json, "name");
		if (!cJSON_IsString(name) || !*name->valuestring ||
		    strlen(name->valuestring) > 255)
			goto fail;
		long long		   id;
		struct cow_container_pane *named = cow_container_pane_find(c,
		    name->valuestring);
		if (cJSON_HasObjectItem(json, "pane") || named) {
			if (!cow_json_get_int(json, "pane", &id) && !named)
				goto fail;
			if (!cJSON_HasObjectItem(json, "pane"))
				id = named->id;
			struct cow_container_pane *p = NULL;
			while ((p = cow_container_pane_next(c, p)))
				if (p->id == id)
					break;
			if (!p)
				goto fail;
			for (size_t i = 0; i < *count; i++)
				if (used[i] == p)
					goto fail;
			n->original		 = p;
			n->pane->layout		 = p->layout;
			n->pane->layout.parent	 = NULL;
			n->pane->layout.child[0] = n->pane->layout.child[1] =
			    NULL;
		} else {
			n->pane->layout.min_width  = 1;
			n->pane->layout.min_height = 1;
		}
		used[(*count)++] = n->original;
		n->pane->name	 = xstrdup(name->valuestring);
	}
	return n;
fail:
	edit_free(n);
	return NULL;
}

static bool
edit_names(struct edit_node *n, const char **names, size_t *count)
{
	if (n->child[0])
		return edit_names(n->child[0], names, count) &&
		    edit_names(n->child[1], names, count);
	for (size_t i = 0; i < *count; i++)
		if (!strcmp(names[i], n->pane->name))
			return false;
	names[(*count)++] = n->pane->name;
	return true;
}

static void
free_branches(struct cow_container_layout *n)
{
	if (n->axis == COW_CONTAINER_LEAF)
		return;
	free_branches(n->child[0]);
	free_branches(n->child[1]);
	xfree(container_pane_from_layout(n));
}

static struct cow_container_pane *
edit_link(struct edit_node *n, struct cow_container_layout *parent)
{
	struct cow_container_pane *p = n->pane;
	if (n->original) {
		p		= n->original;
		n->saved_layout = p->layout;
		n->saved_name	= p->name;
		p->name		= n->pane->name;
	}
	p->layout.parent = parent;
	for (int i = 0; i < 2; i++)
		if (n->child[i])
			p->layout.child[i] =
			    &edit_link(n->child[i], &p->layout)->layout;
	return p;
}

static void
edit_finish(struct edit_node *n, bool commit)
{
	if (!n)
		return;
	edit_finish(n->child[0], commit);
	edit_finish(n->child[1], commit);
	if (n->original) {
		if (commit) {
			xfree(n->saved_name);
			n->pane->name = NULL;
		} else {
			n->original->layout = n->saved_layout;
			n->original->name   = n->saved_name;
		}
	} else if (commit) {
		n->pane = NULL;
	}
}

bool
cow_container_edit(struct cow_container *c, const char *text,
    const char *expected)
{
	if (!c || c->attached || c->shaded || strlen(text) > 65536)
		return false;
	char token[17];
	cow_container_edit_token(c, token);
	if (expected && strcmp(expected, token))
		return false;
	struct cow_container_member *member;
	wl_list_for_each(member, &c->members, link)
	{
		if (cow_container_window_owner(member->view))
			return false;
	}
	if (!container_pane_minimum(c->root, true))
		return false;
	cJSON			  *json = cJSON_ParseWithOpts(text, NULL, true);
	struct cow_container_pane *used[256];
	size_t			   count = 0;
	struct edit_node	  *tree	 = edit_read(c, json, 0, used, &count);
	cJSON_Delete(json);
	const char *names[256];
	size_t	    names_count = 0;
	if (!tree || !edit_names(tree, names, &names_count))
		goto fail;
	struct cow_container_pane *p	    = NULL;
	while ((p = cow_container_pane_next(c, p))) {
		if (p->zoom != COW_CONTAINER_ZOOM_NONE ||
		    (!edit_contains(tree, p) &&
			cow_container_pane_window_count(p)))
			goto fail;
	}
	int width, height;
	if (!cow_container_layout_minimum(&tree->pane->layout, 0, &width,
		&height) ||
	    tree->pane->layout.hidden)
		goto fail;
	/* A not-yet-mapped empty container has no frame size yet. */
	if (c->frame.width > 0 && c->frame.height > 0 &&
	    !cow_container_layout_arrange(&tree->pane->layout, c->frame, 0))
		goto fail;
	struct cow_container_pane *removed[256];
	size_t			   removed_count = 0;
	p					 = NULL;
	while ((p = cow_container_pane_next(c, p))) {
		if (!edit_contains(tree, p)) {
			if (removed_count == 256)
				goto fail;
			removed[removed_count++] = p;
		}
	}
	struct cow_container_pane *old_root   = c->root;
	bool			   persistent = c->persistent;
	struct cow_box		   frame      = c->frame;
	c->root				      = edit_link(tree, NULL);
	c->persistent			      = true;
	/* Check actual decoration minima in the proposed topology too. No
	 * panes or names have been freed, so a failure can restore the tree.
	 */
	if (frame.width > 0 && frame.height > 0 &&
	    !cow_container_arrange(c, frame)) {
		edit_finish(tree, false);
		c->root	      = old_root;
		c->persistent = persistent;
		(void)cow_container_arrange(c, frame);
		goto fail;
	}
	free_branches(&old_root->layout);
	edit_finish(tree, true);
	edit_free(tree);
	for (size_t i = 0; i < removed_count; i++) {
		removed[i]->layout.parent = NULL;
		container_pane_destroy(removed[i]);
	}
	cow_update_request(COW_UPDATE_MANAGE | COW_UPDATE_STATUS);
	return true;
fail:
	edit_free(tree);
	return false;
}
