/* SPDX-License-Identifier: GPL-2.0 */
/* Perception signals: focused window (gdbus) and audio streams (pw-dump). */
#ifndef __SIGNALS_H
#define __SIGNALS_H

#include <sys/types.h>

/*
 * Parse gdbus output "(12345, 'wm_class', 'title')" into *pid.
 * Returns 0 on success, -1 if there is no focused window or the text is
 * not in that form.
 */
int focus_parse(const char *gdbus_out, pid_t *pid);

/* Runs gdbus; returns the focused PID, or -1 if none / unavailable. */
pid_t focus_poll(void);

/*
 * Parse pw-dump JSON: PIDs of nodes whose media.class starts with
 * "Stream/Output/Audio" and whose state is "running". Returns the count
 * (deduplicated), 0 for empty/garbage input.
 */
int audio_parse(const char *json, pid_t *out, int max);

/* Runs pw-dump; returns count as audio_parse, 0 if pw-dump unavailable. */
int audio_poll(pid_t *out, int max);

#endif
