/* Runtime data paths for relocatable installations. */
#ifndef COW_RUNTIME_PATHS_H
#define COW_RUNTIME_PATHS_H

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

/* The returned path is replaced by the next call in this source file. */
static inline const char *
cow_runtime_data(const char *name)
{
	static char path[PATH_MAX];
	const char *base = getenv("COW_DATA_DIR");

	if (base == NULL || *base == '\0')
		base = COW_DATADIR;
	int length = snprintf(path, sizeof(path), "%s/%s", base, name);
	if (length < 0 || (size_t)length >= sizeof(path)) {
		fputs("cow: data path too long\n", stderr);
		abort();
	}
	return path;
}

#endif
