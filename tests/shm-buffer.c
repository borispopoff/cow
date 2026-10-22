/* Exercise real backing memory with a fake compositor that delays releases. */
#undef NDEBUG
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <wayland-client.h>
#include "cow/shm_buffer.h"

static int backing_fd, pool_destroyed, destroyed, attached, damaged, wakeups;
static int fake_pool, fake_buffer, fake_surface;
static const struct wl_buffer_listener *release_listener;
static void *release_data;

static struct wl_shm_pool *
create_pool(struct wl_shm *shm, int fd, int size)
{
	(void)shm;
	assert(size == 4 * 10 * 20);
	assert(fcntl(fd, F_GETFD) >= 0);
	backing_fd = fd;
	return (void *)&fake_pool;
}

static struct wl_buffer *
create_buffer(struct wl_shm_pool *pool, int offset, int width, int height,
    int stride, uint32_t format)
{
	assert(pool == (void *)&fake_pool && offset == 0);
	assert(width == 10 && height == 20 && stride == 40);
	assert(format == WL_SHM_FORMAT_ARGB8888);
	return (void *)&fake_buffer;
}

static int
add_listener(struct wl_buffer *buffer, const struct wl_buffer_listener *listener,
    void *data)
{
	assert(buffer == (void *)&fake_buffer);
	release_listener = listener;
	release_data = data;
	return 0;
}

static void
attach(struct wl_surface *surface, struct wl_buffer *buffer, int x, int y)
{
	assert(surface == (void *)&fake_surface && buffer == (void *)&fake_buffer);
	assert(x == 0 && y == 0);
	assert(((struct cow_shm_buffer *)release_data)->busy);
	attached++;
}

static void
damage(struct wl_surface *surface, int x, int y, int width, int height)
{
	assert(surface == (void *)&fake_surface && x == 0 && y == 0);
	assert(width == 10 && height == 20);
	damaged++;
}

#define wl_shm_create_pool create_pool
#define wl_shm_pool_create_buffer create_buffer
#define wl_shm_pool_destroy(pool) ((void)(pool), pool_destroyed++)
#define wl_buffer_add_listener add_listener
#define wl_buffer_destroy(buffer) ((void)(buffer), destroyed++)
#define wl_surface_attach attach
#define wl_surface_damage_buffer damage
#include "../src/shm_buffer.c"

static void
released(struct cow_shm_buffer *buffer, void *data)
{
	assert(!buffer->busy && data == &wakeups);
	wakeups++;
}

int
main(void)
{
	struct cow_shm_buffer buffer = {0};
	assert(!cow_shm_buffer_init(&buffer, (void *)&fake_pool, "test", 0, 20));
	assert(cow_shm_buffer_init(&buffer, (void *)&fake_pool, "test", 10, 20));
	assert(pool_destroyed == 1 && !buffer.busy);
	assert(fcntl(backing_fd, F_GETFD) == -1 && errno == EBADF);
	buffer.data[0] = 0xff123456;
	buffer.released = released;
	buffer.release_data = &wakeups;
	cow_shm_buffer_attach(&buffer, (void *)&fake_surface);
	assert(attached == 1 && damaged == 1 && buffer.busy);
	/* No buffer may be returned for mutation while the compositor owns it. */
	assert(cow_shm_buffer_next(&buffer, 1, (void *)&fake_pool, "test", 10, 20) == NULL);
	assert(buffer.data[0] == 0xff123456 && wakeups == 0);
	release_listener->release(release_data, buffer.buffer);
	assert(wakeups == 1 && !buffer.busy);
	assert(cow_shm_buffer_next(&buffer, 1, (void *)&fake_pool, "test", 10, 20) == &buffer);
	buffer.data[0] = 0xff654321;
	cow_shm_buffer_attach(&buffer, (void *)&fake_surface);
	assert(attached == 2 && buffer.busy);
	release_listener->release(release_data, buffer.buffer);
	assert(wakeups == 2);
	cow_shm_buffer_fini(&buffer);
	assert(destroyed == 1 && buffer.data == NULL && buffer.buffer == NULL);
	cow_shm_buffer_fini(&buffer);
	assert(destroyed == 1);
	return 0;
}
