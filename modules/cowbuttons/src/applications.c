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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "cow/memory.h"
#include "cow/module_status.h"
#include "applications.h"

bool
command_exists(const char *name)
{
	const char *path = getenv("PATH");
	char *copy, *dir, *save = NULL;
	bool found = false;

	if (name == NULL || *name == '\0' || strchr(name, '/') != NULL)
		return false;
	if (path == NULL || *path == '\0')
		return false;
	copy = strdup(path);
	if (copy == NULL)
		return false;
	for (dir = strtok_r(copy, ":", &save); dir != NULL;
	    dir = strtok_r(NULL, ":", &save)) {
		char *candidate;
		if (*dir == '\0')
			dir = ".";
		if (asprintf(&candidate, "%s/%s", dir, name) < 0)
			continue;
		if (access(candidate, X_OK) == 0)
			found = true;
		free(candidate);
		if (found)
			break;
	}
	free(copy);
	return found;
}

const char *
application_string(const cJSON *app, const char *key)
{
	const cJSON *value = cJSON_GetObjectItemCaseSensitive(app, key);
	return cJSON_IsString(value) ? value->valuestring : "";
}

cJSON *
application_catalogue(void)
{
	if (!command_exists("cow-appmenu"))
		return NULL;
	FILE *pipe = popen("cow-appmenu --format json", "r");
	if (pipe == NULL)
		return NULL;
	char *text = NULL;
	size_t used = 0;
	char chunk[4096];
	size_t n;
	while ((n = fread(chunk, 1, sizeof(chunk), pipe)) != 0) {
		if (used + n > COW_MODULE_STATUS_MAX_LINE)
			break;
		text = xrealloc(text, used + n + 1, 1);
		memcpy(text + used, chunk, n);
		used += n;
		text[used] = '\0';
	}
	bool ok = feof(pipe) && !ferror(pipe);
	int status = pclose(pipe);
	cJSON *root = ok && status == 0 && text ? cJSON_Parse(text) : NULL;
	free(text);
	return root;
}

static bool
application_category(const cJSON *app, const char *category)
{
	const char *p = application_string(app, "Categories");
	size_t length = strlen(category);
	while (*p) {
		size_t n = strcspn(p, ";");
		if (n == length && !strncmp(p, category, n))
			return true;
		p += n;
		if (*p)
			p++;
	}
	return false;
}

static bool
application_usable(const cJSON *app, const char *terminal)
{
	return !cJSON_IsTrue(cJSON_GetObjectItem(app, "selected")) &&
	    cJSON_IsTrue(cJSON_GetObjectItem(app, "available")) &&
	    (!cJSON_IsTrue(cJSON_GetObjectItem(app, "Terminal")) ||
		command_exists(terminal));
}

char *
application_default(const char *category)
{
	static const struct { const char *category, *mime; } roles[] = {
		{"WebBrowser", "x-scheme-handler/https"},
		{"Email", "x-scheme-handler/mailto"},
		{"FileManager", "inode/directory"},
		{"TextEditor", "text/plain"},
	};
	if (!command_exists("xdg-mime"))
		return NULL;
	for (size_t i = 0; i < sizeof(roles) / sizeof(roles[0]); i++) {
		if (strcmp(category, roles[i].category))
			continue;
		char *command, *line = NULL;
		size_t cap = 0;
		/* Only fixed MIME types enter the shell command. */
		xasprintf(&command, "xdg-mime query default %s 2>/dev/null", roles[i].mime);
		FILE *pipe = popen(command, "r");
		free(command);
		if (pipe == NULL)
			return NULL;
		ssize_t len = getline(&line, &cap, pipe);
		int status = pclose(pipe);
		if (len <= 0 || status != 0) {
			free(line);
			return NULL;
		}
		line[strcspn(line, "\r\n")] = '\0';
		return line;
	}
	return NULL;
}

cJSON *
application_select(cJSON *catalogue, const char *category,
    const char *preferred, const char *terminal)
{
	cJSON *app, *best = NULL;
	cJSON_ArrayForEach(app, cJSON_GetObjectItem(catalogue, "applications")) {
		if (!application_usable(app, terminal))
			continue;
		if (preferred != NULL &&
		    !strcmp(application_string(app, "id"), preferred))
			return app;
		if (category != NULL && !application_category(app, category))
			continue;
		/* Prefer graphical launchers, then stable name/ID order. */
		bool console = cJSON_IsTrue(cJSON_GetObjectItem(app, "Terminal"));
		bool best_console = best && cJSON_IsTrue(cJSON_GetObjectItem(best, "Terminal"));
		int order = best ? strcmp(application_string(app, "Name"),
		    application_string(best, "Name")) : -1;
		if (best == NULL || (best_console && !console) ||
		    (console == best_console && (order < 0 || (order == 0 &&
			strcmp(application_string(app, "id"), application_string(best, "id")) < 0))))
			best = app;
	}
	return best;
}

