/* SPDX-License-Identifier: GPL-2.0 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>
#include <jansson.h>
#include "signals.h"

#define FOCUS_ARGS "/usr/bin/gdbus call --session --dest org.gnome.Shell " \
		   "--object-path /org/cse506/Focus --method org.cse506.Focus.GetFocused"
#define AUDIO_ARGS "/usr/bin/pw-dump"

/* A decimal id with nothing else in it: the value goes into a shell command. */
static int parse_id(const char *s, long *out)
{
	char *end;
	long v;

	if (!s || !isdigit((unsigned char)*s))
		return -1;
	v = strtol(s, &end, 10);
	if (*end != '\0' || v <= 0 || v > 0x7fffffffL)
		return -1;
	*out = v;
	return 0;
}

int signals_cmd(char *buf, size_t len, const char *args, uid_t euid,
		const char *sudo_uid, const char *sudo_gid)
{
	long uid, gid;
	int n;

	if (euid == 0 && parse_id(sudo_uid, &uid) == 0 && parse_id(sudo_gid, &gid) == 0)
		n = snprintf(buf, len,
			     "/usr/bin/timeout 2 /usr/bin/setpriv --reuid=%ld --regid=%ld --init-groups "
			     "/usr/bin/env XDG_RUNTIME_DIR=/run/user/%ld "
			     "DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/%ld/bus %s 2>/dev/null",
			     uid, gid, uid, uid, args);
	else
		n = snprintf(buf, len, "/usr/bin/timeout 2 %s 2>/dev/null", args);
	return n > 0 && (size_t)n < len ? 0 : -1;
}

/* Run @args against the desktop session and capture its output. */
static char *run_capture(const char *cmd);
static char *run_session(const char *args)
{
	char cmd[512];

	if (signals_cmd(cmd, sizeof(cmd), args, geteuid(),
			getenv("SUDO_UID"), getenv("SUDO_GID")))
		return NULL;
	return run_capture(cmd);
}

int focus_parse(const char *gdbus_out, pid_t *pid)
{
	const char *p = gdbus_out;
	char *end;
	long v;

	if (!p)
		return -1;
	while (isspace((unsigned char)*p))
		p++;
	if (*p != '(')
		return -1;
	p++;
	while (isspace((unsigned char)*p))
		p++;
	if (!isdigit((unsigned char)*p))
		return -1;
	v = strtol(p, &end, 10);
	if (end == p || *end != ',' || v <= 0)
		return -1;
	*pid = (pid_t)v;
	return 0;
}

/* Read all of a popen'd command into a malloc'd NUL-terminated buffer. */
static char *run_capture(const char *cmd)
{
	FILE *f = popen(cmd, "r");
	char *buf = NULL;
	size_t len = 0, cap = 0;

	if (!f)
		return NULL;
	for (;;) {
		size_t got;

		if (cap - len < 4096) {
			char *grown = realloc(buf, cap ? cap * 2 : 65536);

			if (!grown)
				break;
			buf = grown;
			cap = cap ? cap * 2 : 65536;
		}
		got = fread(buf + len, 1, cap - len - 1, f);
		if (got == 0)
			break;
		len += got;
	}
	pclose(f);
	if (!buf)
		return NULL;
	buf[len] = '\0';
	return buf;
}

pid_t focus_poll(void)
{
	char *out = run_session(FOCUS_ARGS);
	pid_t pid;
	int ret;

	if (!out)
		return -1;
	ret = focus_parse(out, &pid);
	free(out);
	return ret == 0 ? pid : -1;
}

static int has_pid(const pid_t *out, int n, pid_t pid)
{
	for (int i = 0; i < n; i++)
		if (out[i] == pid)
			return 1;
	return 0;
}

/* application.process.id of a pw-dump props object, as number or string; 0 if absent. */
static long props_pid(json_t *props)
{
	json_t *jpid = json_object_get(props, "application.process.id");

	if (json_is_integer(jpid))
		return (long)json_integer_value(jpid);
	if (json_is_string(jpid))
		return strtol(json_string_value(jpid), NULL, 10);
	return 0;
}

/*
 * Pid of the object whose id is client_id. Some applications (Spotify) put no
 * pid on the stream node; it is only on the Client object the node names.
 */
static long client_pid(json_t *root, json_t *client_id)
{
	json_t *obj;
	size_t idx;

	if (!json_is_integer(client_id))
		return 0;
	json_array_foreach(root, idx, obj) {
		json_t *id, *info;

		if (!json_is_object(obj))
			continue;
		id = json_object_get(obj, "id");
		if (!json_is_integer(id) || !json_equal(id, client_id))
			continue;
		info = json_object_get(obj, "info");
		if (!json_is_object(info))
			return 0;
		return props_pid(json_object_get(info, "props"));
	}
	return 0;
}

int audio_parse(const char *json, pid_t *out, int max)
{
	json_t *root, *node;
	json_error_t err;
	size_t idx;
	int n = 0;

	if (!json || max <= 0)
		return 0;
	root = json_loads(json, 0, &err);
	if (!root)
		return 0;
	if (!json_is_array(root)) {
		json_decref(root);
		return 0;
	}
	json_array_foreach(root, idx, node) {
		json_t *info, *props, *state, *mclass;
		const char *s;
		long pid;

		if (!json_is_object(node))
			continue;
		info = json_object_get(node, "info");
		if (!json_is_object(info))
			continue;
		state = json_object_get(info, "state");
		if (!json_is_string(state) || strcmp(json_string_value(state), "running"))
			continue;
		props = json_object_get(info, "props");
		if (!json_is_object(props))
			continue;
		mclass = json_object_get(props, "media.class");
		if (!json_is_string(mclass))
			continue;
		s = json_string_value(mclass);
		if (strncmp(s, "Stream/Output/Audio", strlen("Stream/Output/Audio")))
			continue;
		pid = props_pid(props);
		if (pid <= 0)
			pid = client_pid(root, json_object_get(props, "client.id"));
		if (pid <= 0 || has_pid(out, n, (pid_t)pid))
			continue;
		out[n++] = (pid_t)pid;
		if (n == max)
			break;
	}
	json_decref(root);
	return n;
}

int audio_poll(pid_t *out, int max)
{
	char *json = run_session(AUDIO_ARGS);
	int n;

	if (!json)
		return 0;
	n = audio_parse(json, out, max);
	free(json);
	return n;
}
