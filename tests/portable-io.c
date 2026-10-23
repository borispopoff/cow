/* Exercise the actual shared-memory allocator and IPC socket helpers. */
#include "cow/portable-socket.h"
#include "cow/shm_util.h"
#include "cow/util.h"
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

static void
check_socket(int fd, int flags)
{
	assert(fd >= 0);
	assert(!!(fcntl(fd, F_GETFL) & O_NONBLOCK) == !!(flags & SOCK_NONBLOCK));
	assert(!!(fcntl(fd, F_GETFD) & FD_CLOEXEC) == !!(flags & SOCK_CLOEXEC));
}

int
main(int argc, char **argv)
{
	assert(argc == 1 || (argc == 2 &&
	    (strcmp(argv[1], "--shm") == 0 || strcmp(argv[1], "--socket") == 0)));
	char dir[] = "/tmp/cow-io-XXXXXX";
	assert(mkdtemp(dir) != NULL);
	assert(setenv("TMPDIR", dir, 1) == 0);
	assert(setenv("XDG_RUNTIME_DIR", dir, 1) == 0);
	assert(setenv("WAYLAND_DISPLAY", "port-test", 1) == 0);
	if (argc == 1 || strcmp(argv[1], "--shm") == 0) {
		assert(cow_shm_file_create("", 4096) == -1 && errno == EINVAL);
		assert(cow_shm_file_create("cow", 0) == -1 && errno == EINVAL);
		int fd = cow_shm_file_create("cow-test", 4096);
		assert(fd >= 0);
		assert((fcntl(fd, F_GETFD) & FD_CLOEXEC) != 0);
		struct stat st;
		assert(fstat(fd, &st) == 0);
		assert(S_ISREG(st.st_mode));
		assert(st.st_nlink == 0);
#if COW_PORTABLE_IO
		assert((st.st_mode & 0777) == 0600);
#endif
		char *map = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
		assert(map != MAP_FAILED);
		memcpy(map + 11, "pixel", 5);
		char bytes[5];
		assert(pread(fd, bytes, sizeof(bytes), 11) == sizeof(bytes));
		assert(memcmp(bytes, "pixel", 5) == 0);
		assert(munmap(map, 4096) == 0);
		close(fd);
#if COW_PORTABLE_IO
		assert(setenv("TMPDIR", "/dev/null/no-directory", 1) == 0);
		assert(cow_shm_file_create("cow-test", 4096) == -1);
#endif
	}
	if (argc == 1 || strcmp(argv[1], "--socket") == 0) {
		/* Test the environment independently of cow_unix_listen. Permission
		 * errors from our own helper must still fail when raw bind is allowed.
		 */
		int probe = socket(AF_UNIX, SOCK_STREAM, 0);
		assert(probe >= 0);
		struct sockaddr_un probe_address = { .sun_family = AF_UNIX };
		assert(snprintf(probe_address.sun_path, sizeof(probe_address.sun_path),
		    "%s/probe", dir) < (int)sizeof(probe_address.sun_path));
		int bound = bind(probe, (struct sockaddr *)&probe_address, sizeof(probe_address));
		int bind_errno = errno;
		close(probe);
		if (bound < 0 && (bind_errno == EPERM || bind_errno == EACCES)) {
			fprintf(stderr, "SKIP: raw Unix bind denied by execution environment: %s\n",
			    strerror(bind_errno));
			assert(rmdir(dir) == 0);
			return 77;
		}
		assert(bound == 0);
		assert(unlink(probe_address.sun_path) == 0);
		char bytes[1];
		char path[108];
		int listener = cow_unix_listen("test", path, sizeof(path), 4);
		check_socket(listener, SOCK_NONBLOCK | SOCK_CLOEXEC);
		assert(accept4(listener, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC) == -1);
		assert(errno == EAGAIN || errno == EWOULDBLOCK);
		int combinations[] = {0, SOCK_CLOEXEC, SOCK_NONBLOCK,
		    SOCK_CLOEXEC | SOCK_NONBLOCK};
		for (size_t i = 0; i < sizeof(combinations) / sizeof(combinations[0]); i++) {
			int flags = combinations[i];
			int fd = socket(AF_UNIX, SOCK_STREAM | flags, 0);
			check_socket(fd, flags);
			close(fd);
			int pair[2];
			assert(socketpair(AF_UNIX, SOCK_STREAM | flags, 0, pair) == 0);
			check_socket(pair[0], flags);
			check_socket(pair[1], flags);
			assert(write(pair[0], "p", 1) == 1);
			assert(read(pair[1], bytes, 1) == 1 && bytes[0] == 'p');
			close(pair[0]);
			close(pair[1]);
			int client = socket(AF_UNIX, SOCK_STREAM, 0);
			assert(client >= 0);
			struct sockaddr_un address = { .sun_family = AF_UNIX };
			assert(strlen(path) < sizeof(address.sun_path));
			memcpy(address.sun_path, path, strlen(path) + 1);
			assert(connect(client, (struct sockaddr *)&address, sizeof(address)) == 0);
			assert(accept4(listener, NULL, NULL, -1) == -1 && errno == EINVAL);
			struct sockaddr_un remote;
			socklen_t length = sizeof(remote);
			int peer = accept4(listener, (struct sockaddr *)&remote, &length, flags);
			assert(length > 0 && remote.sun_family == AF_UNIX);
			check_socket(peer, flags);
			assert(write(client, "x", 1) == 1);
			assert(read(peer, bytes, 1) == 1 && bytes[0] == 'x');
			close(peer);
			close(client);
		}
		assert(accept4(-1, NULL, NULL, 0) == -1 && errno == EBADF);
		assert(socket(-1, SOCK_STREAM | SOCK_CLOEXEC, 0) == -1);
		int pair[2];
		assert(socketpair(-1, SOCK_STREAM | SOCK_NONBLOCK, 0, pair) == -1);
		close(listener);
		assert(unlink(path) == 0);
	}
	assert(rmdir(dir) == 0); /* Includes detection of leaked buffer files. */
	return 0;
}
