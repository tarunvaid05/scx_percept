#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "signals.h"

static int failures;
#define CHECK(cond) do { if (!(cond)) { failures++; \
	fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static char *slurp(const char *path)
{
	FILE *f = fopen(path, "r");
	if (!f) { perror(path); exit(2); }
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	rewind(f);
	char *buf = malloc(n + 1);
	if (fread(buf, 1, n, f) != (size_t)n) { perror("fread"); exit(2); }
	buf[n] = '\0';
	fclose(f);
	return buf;
}

static int contains(const pid_t *a, int n, pid_t v)
{
	for (int i = 0; i < n; i++)
		if (a[i] == v)
			return 1;
	return 0;
}

static void test_focus_parse(void)
{
	pid_t pid = 0;
	char *fx = slurp("tests/fixtures/gdbus-focus.txt");

	CHECK(focus_parse("(12345, 'google-chrome', 'Title')", &pid) == 0 && pid == 12345);
	CHECK(focus_parse(fx, &pid) == 0 && pid == 12345);
	CHECK(focus_parse("(0, '', '')", &pid) == -1);		/* no focused window */
	CHECK(focus_parse("(false, '')", &pid) == -1);
	CHECK(focus_parse("", &pid) == -1);
	CHECK(focus_parse("Error: GDBus.Error:org.freedesktop.DBus.Error.UnknownMethod", &pid) == -1);
	free(fx);
}

static void test_pwdump_two_streams(void)
{
	pid_t out[8];
	char *fx = slurp("tests/fixtures/pw-dump-two-streams.json");
	int n = audio_parse(fx, out, 8);

	CHECK(n == 2);
	CHECK(contains(out, n, 14797));
	CHECK(contains(out, n, 2222));		/* pid given as a JSON string */
	CHECK(!contains(out, n, 3333));		/* suspended */
	CHECK(!contains(out, n, 4444));		/* input stream */
	free(fx);
}

/* Spotify: the running stream node has no pid, only client.id; the pid is on
 * the Client object, which pw-dump may list after the node. */
static void test_pwdump_pid_from_client(void)
{
	pid_t out[8];
	char *fx = slurp("tests/fixtures/pw-dump-client-pid.json");
	int n = audio_parse(fx, out, 8);

	CHECK(n == 2);
	CHECK(contains(out, n, 500308));	/* pid on the node itself */
	CHECK(contains(out, n, 578531));	/* pid on the node's client */
	CHECK(!contains(out, n, 7777));		/* client of an idle stream */
	free(fx);
}

static void test_pwdump_empty(void)
{
	pid_t out[8];
	char *fx = slurp("tests/fixtures/pw-dump-empty.json");

	CHECK(audio_parse(fx, out, 8) == 0);
	free(fx);
}

static void test_pwdump_parse_garbage(void)
{
	pid_t out[8];

	CHECK(audio_parse("not json", out, 8) == 0);
	CHECK(audio_parse("", out, 8) == 0);
	CHECK(audio_parse("{\"id\": 1}", out, 8) == 0);		/* object, not array */
	CHECK(audio_parse("[1, \"x\", null, {}]", out, 8) == 0);	/* non-node members */
	CHECK(audio_parse("[{\"info\": {\"state\": \"running\", \"props\": {\"media.class\": \"Stream/Output/Audio\"}}}]", out, 8) == 0); /* no pid */
}

static void test_pwdump_respects_max(void)
{
	pid_t out[1];
	char *fx = slurp("tests/fixtures/pw-dump-two-streams.json");

	CHECK(audio_parse(fx, out, 1) == 1);
	free(fx);
}

static void test_signals_cmd(void)
{
	char b[512], small[16];

	/* not root: run as the caller */
	CHECK(signals_cmd(b, sizeof(b), "/usr/bin/x y", 1000, "1000", "1000") == 0);
	CHECK(strcmp(b, "/usr/bin/timeout 2 /usr/bin/x y 2>/dev/null") == 0);
	/* root under sudo: drop to the desktop user and name its session */
	CHECK(signals_cmd(b, sizeof(b), "/usr/bin/x y", 0, "1000", "1001") == 0);
	CHECK(strstr(b, "setpriv --reuid=1000 --regid=1001 --init-groups ") != NULL);
	CHECK(strstr(b, "XDG_RUNTIME_DIR=/run/user/1000 ") != NULL);
	CHECK(strstr(b, "DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus /usr/bin/x y 2>") != NULL);
	/* root without usable ids: unchanged, never interpolate junk */
	CHECK(signals_cmd(b, sizeof(b), "/usr/bin/x", 0, NULL, NULL) == 0 && !strstr(b, "setpriv"));
	CHECK(signals_cmd(b, sizeof(b), "/usr/bin/x", 0, "1000; rm -rf /", "1000") == 0 && !strstr(b, "rm"));
	CHECK(signals_cmd(b, sizeof(b), "/usr/bin/x", 0, "0", "0") == 0 && !strstr(b, "setpriv"));
	CHECK(signals_cmd(b, sizeof(b), "/usr/bin/x", 0, "", "1000") == 0 && !strstr(b, "setpriv"));
	CHECK(signals_cmd(small, sizeof(small), "/usr/bin/x", 1000, NULL, NULL) == -1);
}

int main(void)
{
	test_signals_cmd();
	test_focus_parse();
	test_pwdump_two_streams();
	test_pwdump_pid_from_client();
	test_pwdump_empty();
	test_pwdump_parse_garbage();
	test_pwdump_respects_max();
	if (failures) {
		fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	printf("test_signals: ok\n");
	return 0;
}
