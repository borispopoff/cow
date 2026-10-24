#undef NDEBUG
#include <assert.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
#include "cow/module.h"

static void
response_test(const char *text, bool newline, int expected_error)
{
	int pair[2];
	assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
	assert(write(pair[1], text, strlen(text)) == (ssize_t)strlen(text));
	close(pair[1]);
	char *response = cow_module_read_response(pair[0], 1, newline);
	if (expected_error) {
		assert(response == NULL);
		assert(errno == expected_error);
	} else {
		assert(response && strcmp(response, text) == 0);
	}
	free(response);
	close(pair[0]);
}

static void
execute_test(const char *reply, bool expected)
{
	char path[] = "/tmp/cow-transport-XXXXXX";
	int  temp   = mkstemp(path);
	assert(temp >= 0);
	close(temp);
	assert(unlink(path) == 0);
	int server = socket(AF_UNIX, SOCK_STREAM, 0);
	assert(server >= 0);
	struct sockaddr_un address = { .sun_family = AF_UNIX };
	strcpy(address.sun_path, path);
	assert(bind(server, (struct sockaddr *)&address, sizeof(address)) == 0);
	assert(listen(server, 1) == 0);
	assert(setenv("COW_IPC_SOCKET", path, 1) == 0);
	pid_t child = fork();
	assert(child >= 0);
	if (child == 0) {
		int fd = accept(server, NULL, NULL);
		assert(fd >= 0);
		char   data[512];
		size_t used = 0;
		do {
			ssize_t n = read(fd, data + used,
			    sizeof(data) - used - 1);
			assert(n > 0);
			used += n;
			data[used] = '\0';
		} while (!strstr(data, "show version\n"));
		assert(strstr(data, COW_MODULE_HELLO "test-module\n"));
		assert(
		    write(fd, reply, strlen(reply)) == (ssize_t)strlen(reply));
		close(fd);
		_exit(0);
	}
	assert(cow_module_cmd_execute("test-module", "show version", true) ==
	    expected);
	int status;
	assert(waitpid(child, &status, 0) == child);
	assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
	close(server);
	assert(unlink(path) == 0);
}

int
main(void)
{
	response_test("{\"ok\":true}\n", true, 0);
	response_test("{\"ok\":true}", true, EPROTO);
	response_test("", true, EPROTO);
	response_test("complete at EOF", false, 0);
	char large[COW_MODULE_RESPONSE_MAX + 2];
	memset(large, 'x', sizeof(large) - 1);
	large[sizeof(large) - 1] = '\0';
	response_test(large, true, EMSGSIZE);
	int pair[2];
	assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
	assert(!cow_module_read_response(pair[0], 0, true));
	assert(errno == ETIMEDOUT);
	/* A peer that never drains writes must not hold the client forever. */
	char *command = malloc(1024 * 1024);
	assert(command);
	memset(command, 'x', 1024 * 1024 - 1);
	command[1024 * 1024 - 1] = '\0';
	assert(!cow_module_cmd_send(pair[0], command, true));
	assert(errno == ETIMEDOUT);
	free(command);
	close(pair[1]);
	/* Default SIGPIPE disposition must not terminate the caller. */
	signal(SIGPIPE, SIG_DFL);
	assert(!cow_module_cmd_send(pair[0], "x", true));
	close(pair[0]);
	execute_test("{\"ok\":true}\n", true);
	execute_test("{\"ok\":false,\"error\":\"unknown command\"}\n", false);
	execute_test("{}\n", false);
	execute_test("{\"ok\":true} trailing\n", false);
	execute_test("garbage\n", false);
	return 0;
}
