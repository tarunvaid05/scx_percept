#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include "proctree.h"

static int failures;
#define CHECK(cond) do { if (!(cond)) { failures++; \
	fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static int contains(const pid_t *a, int n, pid_t v)
{
	for (int i = 0; i < n; i++)
		if (a[i] == v)
			return 1;
	return 0;
}

static void test_walk_self(void)
{
	pid_t out[64];
	int n = proctree_descendants(getpid(), out, 64);

	CHECK(n >= 1);
	CHECK(contains(out, n, getpid()));

	pid_t child = fork();
	if (child == 0) {
		pause();
		_exit(0);
	}
	usleep(20000);
	n = proctree_descendants(getpid(), out, 64);
	CHECK(n == 2);
	CHECK(contains(out, n, child));
	kill(child, SIGKILL);
	waitpid(child, NULL, 0);
}

static void test_walk_grandchild(void)
{
	pid_t out[64];
	pid_t child = fork();

	if (child == 0) {
		pid_t gc = fork();
		if (gc == 0) {
			pause();
			_exit(0);
		}
		pause();
		_exit(0);
	}
	usleep(50000);
	int n = proctree_descendants(getpid(), out, 64);
	CHECK(n == 3);
	kill(child, SIGKILL);
	waitpid(child, NULL, 0);
	/* grandchild is reparented and still alive; reap via its own death */
	for (int i = 0; i < n; i++)
		if (out[i] != getpid() && out[i] != child)
			kill(out[i], SIGKILL);
}

static void test_walk_missing_pid(void)
{
	pid_t out[8];

	CHECK(proctree_descendants(999999, out, 8) == 0);
	CHECK(proctree_descendants(0, out, 8) == 0);
}

static void test_walk_respects_max(void)
{
	pid_t out[1];

	CHECK(proctree_descendants(1, out, 1) == 1);	/* init has children; must not overflow */
	CHECK(out[0] == 1);
}

static void test_comm_self(void)
{
	char comm[16];

	CHECK(proctree_comm(getpid(), comm) == 0);
	CHECK(strcmp(comm, "test_proctree") == 0);
	CHECK(proctree_comm(999999, comm) == -1);
}

/* I4: audio stream PIDs are leaves (Chrome AudioService); climb to the app root. */
static int stop_at_my_parent(pid_t ppid, const char *pcomm)
{
	return ppid == getppid();
}

static void test_app_root_climbs_to_launcher_child(void)
{
	pid_t child = fork();

	if (child == 0) {
		pid_t gc = fork();

		if (gc == 0) {
			pause();
			_exit(0);
		}
		/* print grandchild pid for the parent, then wait */
		printf("%d\n", (int)gc);
		fflush(stdout);
		pause();
		kill(gc, SIGKILL);
		_exit(0);
	}
	usleep(50000);
	pid_t out[64];
	int n = proctree_descendants(child, out, 64);
	pid_t gc = 0;

	CHECK(n == 2);
	for (int i = 0; i < n; i++)
		if (out[i] != child)
			gc = out[i];
	CHECK(gc > 0);
	CHECK(proctree_climb(gc, stop_at_my_parent) == getpid());
	CHECK(proctree_climb(child, stop_at_my_parent) == getpid());
	CHECK(proctree_climb(getpid(), stop_at_my_parent) == getpid());
	CHECK(proctree_climb(999999, stop_at_my_parent) == 999999);	/* unknown pid: itself */
	kill(gc, SIGKILL);
	kill(child, SIGKILL);
	waitpid(child, NULL, 0);
}

static void test_launcher_comms(void)
{
	CHECK(proctree_is_launcher_comm("systemd") == 1);
	CHECK(proctree_is_launcher_comm("gnome-shell") == 1);
	CHECK(proctree_is_launcher_comm("bash") == 1);
	CHECK(proctree_is_launcher_comm("zsh") == 1);
	CHECK(proctree_is_launcher_comm("gnome-terminal-") == 1);
	CHECK(proctree_is_launcher_comm("chrome") == 0);
	CHECK(proctree_is_launcher_comm("pipewire") == 0);
}

static void test_app_root_default_stops_at_pid1(void)
{
	/* pid 1's root is itself; nothing climbs above init. */
	CHECK(proctree_app_root(1) == 1);
}

int main(void)
{
	test_app_root_climbs_to_launcher_child();
	test_launcher_comms();
	test_app_root_default_stops_at_pid1();
	test_walk_self();
	test_walk_grandchild();
	test_walk_missing_pid();
	test_walk_respects_max();
	test_comm_self();
	if (failures) {
		fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	printf("test_proctree: ok\n");
	return 0;
}
