/* Tests that a client cannot make the server wait for it with a file. A program
 * can serve a file system itself (FUSE), and then not answer. */
#include <errno.h>
#include <linux/fuse.h>
#include <linux/udmabuf.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/uio.h>

#include "pair.h"

#define PAGE 4096
#define DRIVER "/dev/udmabuf"

static char directory[256];
static bool is_mounted;
static char path[300];
static pid_t file_system;
/* In memory that the test shares with the file system. */
static volatile bool *has_given_up;

/* Mounts a file system on the directory. The helper that may do this sends the
 * descriptor back with which to serve it. */
static int
mount_directory(void)
{
	int s[2], fuse = -1;
	char byte, control[CMSG_SPACE(sizeof fuse)];
	struct iovec iov = { &byte, 1 };
	struct msghdr msg = {
		.msg_iov = &iov, .msg_iovlen = 1,
		.msg_control = control, .msg_controllen = sizeof control
	};

	CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, s) == 0);
	pid_t pid = fork();
	if (pid == 0) {
		char number[16];
		snprintf(number, sizeof number, "%d", s[0]);
		setenv("_FUSE_COMMFD", number, 1);
		close(s[1]);
		execlp("fusermount3", "fusermount3", "--", directory, NULL);
		_exit(1);
	}
	close(s[0]);
	if (recvmsg(s[1], &msg, MSG_CMSG_CLOEXEC) > 0 && CMSG_FIRSTHDR(&msg))
		memcpy(&fuse, CMSG_DATA(CMSG_FIRSTHDR(&msg)), sizeof fuse);
	close(s[1]);
	waitpid(pid, NULL, 0);
	return fuse;
}

static void
become_unmount(int signal)
{
	(void)signal;
	execlp("fusermount3", "fusermount3", "-u", "-z", directory, NULL);
	_exit(1);
}

/* Whoever waits for the file system cannot even be killed. So it has to end, no
 * matter what happens to the test. */
static void
give_up(int signal)
{
	*has_given_up = true;
	become_unmount(signal);
}

/* Files that are open stay so. */
static void
unmount_directory(void)
{
	pid_t pid = fork();
	if (pid == 0)
		become_unmount(0);
	waitpid(pid, NULL, 0);
	is_mounted = false;
}

static void
answer(int fuse, uint64_t request, int error, const void *data, size_t size)
{
	struct fuse_out_header header = {
		.len = sizeof header + size, .error = -error, .unique = request
	};
	struct iovec iov[] = { { &header, sizeof header },
			       { (void *)data, size } };
	CHECK(writev(fuse, iov, 2) > 0);
}

/* Serves one file, "memory". It can be opened and mapped, but who reads it,
 * closes it or asks about it gets no answer. */
static void
serve_file(int fuse)
{
	static _Alignas(8) char room[1 << 20];
	const struct fuse_in_header *in = (void *)room;
	struct fuse_attr folder = { .ino = 1, .mode = S_IFDIR | 0700, .nlink = 1,
				    .uid = getuid(), .gid = getgid() };
	struct fuse_attr file = { .ino = 2, .mode = S_IFREG | 0600, .nlink = 1,
				  .uid = getuid(), .gid = getgid(),
				  .size = PAGE };

	while (read(fuse, room, sizeof room) > 0) {
		struct fuse_init_out init = { .major = FUSE_KERNEL_VERSION,
					      .minor = FUSE_KERNEL_MINOR_VERSION,
					      .max_write = PAGE };
		struct fuse_entry_out entry = { .nodeid = 2, .attr = file };
		struct fuse_attr_out attr = { .attr = folder };
		struct fuse_open_out opened = { .fh = 1 };

		switch (in->opcode) {
		case FUSE_INIT:
			answer(fuse, in->unique, 0, &init, sizeof init);
			break;
		case FUSE_LOOKUP:
			answer(fuse, in->unique, 0, &entry, sizeof entry);
			break;
		case FUSE_GETATTR:
			if (in->nodeid == 1)
				answer(fuse, in->unique, 0, &attr, sizeof attr);
			break;
		case FUSE_OPEN:
			answer(fuse, in->unique, 0, &opened, sizeof opened);
			break;
		case FUSE_READ:
		case FUSE_FLUSH:
		/* These do not get any. */
		case FUSE_FORGET:
		case FUSE_BATCH_FORGET:
		case FUSE_INTERRUPT:
			break;
		default:
			answer(fuse, in->unique, ENOSYS, NULL, 0);
		}
	}
	_exit(0);
}

/* False if the system does not let us. */
static bool
start_file_system(void)
{
	snprintf(directory, sizeof directory, "%s/fuse-XXXXXX",
		 getenv("XDG_RUNTIME_DIR"));
	CHECK(mkdtemp(directory));
	snprintf(path, sizeof path, "%s/memory", directory);
	int fuse = mount_directory();
	if (fuse < 0) {
		rmdir(directory);
		return false;
	}
	is_mounted = true;
	has_given_up = mmap(NULL, PAGE, PROT_READ | PROT_WRITE,
			    MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	CHECK(has_given_up != MAP_FAILED);
	pid_t test = getpid();
	file_system = fork();
	if (file_system == 0) {
		signal(SIGTERM, give_up);
		signal(SIGALRM, give_up);
		prctl(PR_SET_PDEATHSIG, SIGTERM);
		if (getppid() != test)
			give_up(0);
		alarm(5);
		serve_file(fuse);
	}
	close(fuse);
	return true;
}

static void
stop_file_system(void)
{
	/* The server did not wait for that. */
	CHECK(!*has_given_up);
	kill(file_system, SIGKILL);
	waitpid(file_system, NULL, 0);
	if (is_mounted)
		unmount_directory();
	CHECK(rmdir(directory) == 0);
}

/* The memory of a driver, as videos have it, or -1 if the system does not let
 * us. */
static int
create_dma_buf(void)
{
	struct udmabuf_create wish = { .size = PAGE };
	int driver = open(DRIVER, O_RDWR);

	if (driver < 0)
		return -1;
	wish.memfd = memfd_create("dma-buf", MFD_ALLOW_SEALING);
	CHECK(ftruncate(wish.memfd, PAGE) == 0);
	CHECK(fcntl(wish.memfd, F_ADD_SEALS, F_SEAL_SHRINK) == 0);
	int fd = ioctl(driver, UDMABUF_CREATE, &wish);
	close(wish.memfd);
	close(driver);
	return fd;
}

enum { ACCEPTED, FAILED, REFUSED };

/* Asks for a pool, but the message ends before the size. */
static void
send_half_a_request(int fd)
{
	uint32_t id = wl_proxy_get_id((struct wl_proxy *)shm);
	uint32_t words[3] = { id, sizeof words << 16 | WL_SHM_CREATE_POOL,
			      id + 1 };
	_Alignas(8) char control[CMSG_SPACE(sizeof fd)] = { 0 };
	struct iovec iov = { words, sizeof words };
	struct msghdr msg = {
		.msg_iov = &iov, .msg_iovlen = 1,
		.msg_control = control, .msg_controllen = sizeof control
	};

	/* What the library has not sent yet comes first. */
	CHECK(wl_display_flush(display) >= 0);
	CMSG_FIRSTHDR(&msg)->cmsg_level = SOL_SOCKET;
	CMSG_FIRSTHDR(&msg)->cmsg_type = SCM_RIGHTS;
	CMSG_FIRSTHDR(&msg)->cmsg_len = CMSG_LEN(sizeof fd);
	memcpy(CMSG_DATA(CMSG_FIRSTHDR(&msg)), &fd, sizeof fd);
	CHECK(sendmsg(wl_display_get_fd(display), &msg, 0) == sizeof words);
}

/* The client is this program again. It makes pools of the file, or of what the
 * driver makes, and returns what the server thinks of that. */
static int
run_client(const char *file, int pools)
{
	int fd = strcmp(file, DRIVER) == 0 ? create_dma_buf()
					   : open(file, O_RDWR);
	CHECK(fd >= 0);
	display = wl_display_connect(NULL);
	CHECK(display);
	wl_registry_add_listener(wl_display_get_registry(display),
				 &registry_listener, NULL);
	CHECK(wl_display_roundtrip(display) >= 0 && shm);

	for (int i = 0; i < pools; i++)
		wl_shm_create_pool(shm, fd, PAGE);
	if (pools == 0)
		send_half_a_request(fd);
	if (wl_display_roundtrip(display) >= 0)
		return ACCEPTED;
	const struct wl_interface *interface = NULL;
	uint32_t code = wl_display_get_protocol_error(display, &interface, NULL);
	CHECK(interface);
	if (pools == 0) {
		CHECK(strcmp(interface->name, "wl_display") == 0);
		CHECK(code == WL_DISPLAY_ERROR_INVALID_METHOD);
	} else {
		CHECK(strcmp(interface->name, "wl_shm") == 0);
		CHECK(code == WL_SHM_ERROR_INVALID_FD);
	}
	return REFUSED;
}

static pid_t
start_client(const char *file, int pools, bool in_container)
{
	char self[256] = "", count[16];

	server = wl_display_create();
	CHECK(server && wl_display_init_shm(server) == 0);
	const char *name = wl_display_add_socket_auto(server);
	CHECK(name && setenv("WAYLAND_DISPLAY", name, 1) == 0);
	CHECK(readlink("/proc/self/exe", self, sizeof self - 1) > 0);
	snprintf(count, sizeof count, "%d", pools);
	pid_t pid = fork();
	if (pid == 0) {
		if (in_container)
			execlp("bwrap", "bwrap", "--dev-bind", "/", "/", self,
			       file, count, NULL);
		else
			execl(self, self, file, count, NULL);
		_exit(FAILED);
	}
	return pid;
}

/* Serves the client until it has come and gone. */
static void
run_server(void)
{
	const struct wl_list *clients = wl_display_get_client_list(server);
	bool came = false;

	while (!came || !wl_list_empty(clients)) {
		wl_display_flush_clients(server);
		wl_event_loop_dispatch(wl_display_get_event_loop(server), -1);
		came = came || !wl_list_empty(clients);
	}
	wl_display_destroy(server);
}

static int
result_of(pid_t client_process)
{
	int status;

	CHECK(waitpid(client_process, &status, 0) == client_process);
	CHECK(WIFEXITED(status));
	return WEXITSTATUS(status);
}

static void
accepts(bool in_container)
{
	snprintf(path, sizeof path, "%s/file-XXXXXX", getenv("XDG_RUNTIME_DIR"));
	int fd = mkstemp(path);
	CHECK(fd >= 0 && ftruncate(fd, PAGE) == 0);
	pid_t pid = start_client(path, 1, in_container);
	run_server();
	unlink(path);
	CHECK(result_of(pid) == ACCEPTED);
}

static void accepts_a_file_on_disk(void) { accepts(false); }
static void accepts_a_file_in_a_container(void) { accepts(true); }

static void
accepts_a_dma_buf(void)
{
	pid_t pid = start_client(DRIVER, 1, false);
	run_server();
	CHECK(result_of(pid) == ACCEPTED);
}

static void
refuses(int pools)
{
	CHECK(start_file_system());
	pid_t pid = start_client(path, pools, false);
	run_server();
	/* The client itself waits until now. */
	stop_file_system();
	CHECK(result_of(pid) == REFUSED);
}

static void refuses_a_file_that_is_served(void) { refuses(1); }
/* The second is not looked at any more, but it has to be closed. */
static void refuses_two_at_once(void) { refuses(2); }
static void refuses_one_in_half_a_request(void) { refuses(0); }

static void
refuses_a_file_without_a_mount(void)
{
	CHECK(start_file_system());
	pid_t pid = start_client(path, 1, false);
	/* The client opens the file before it connects. */
	struct pollfd p = {
		wl_event_loop_get_fd(wl_display_get_event_loop(server)), POLLIN, 0
	};
	CHECK(poll(&p, 1, -1) == 1);
	unmount_directory();
	run_server();
	stop_file_system();
	CHECK(result_of(pid) == REFUSED);
}

int
main(int argc, char **argv)
{
	struct test tests[7] = { TEST(accepts_a_file_on_disk) };
	int count = 1;

	if (argc == 3)
		return run_client(argv[1], atoi(argv[2]));

	if (system("bwrap --dev-bind / / true") == 0)
		tests[count++] = (struct test)TEST(accepts_a_file_in_a_container);
	else
		printf("without bwrap, there is no test for files in containers\n");
	int dma_buf = create_dma_buf();
	if (dma_buf >= 0) {
		close(dma_buf);
		tests[count++] = (struct test)TEST(accepts_a_dma_buf);
	} else {
		printf("without " DRIVER ", there is no test for dma-bufs\n");
	}
	if (start_file_system()) {
		stop_file_system();
		tests[count++] = (struct test)TEST(refuses_a_file_that_is_served);
		tests[count++] = (struct test)TEST(refuses_two_at_once);
		tests[count++] = (struct test)TEST(refuses_one_in_half_a_request);
		tests[count++] = (struct test)TEST(refuses_a_file_without_a_mount);
	} else {
		printf("without FUSE, there is no test for files on it\n");
	}
	return run_tests(tests, count);
}
