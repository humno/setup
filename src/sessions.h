#ifndef HUMNO_SETUP_SESSIONS_H
#define HUMNO_SETUP_SESSIONS_H

#include "string_list.h"

/**
 * Claude Code files a session under its working directory's key, so the same project has a different folder on each
 * OS and drive root. A project whose working directory is below this device's drive root is shared under one neutral
 * name, `drive-<rest>`, and each device links its own key to it: one mapping per root, applied to every project.
 */

/** The catalog app and carried path that hold the sessions. */
#define HUMNO_SESSIONS_APP "claude-code"
#define HUMNO_SESSIONS_PATTERN "projects/"
#define HUMNO_SESSIONS_SHARED_PREFIX "drive-"

/**
 * Claude Code's key of a path: every character outside A-Z, a-z and 0-9 becomes `-`. A key longer than the limit is
 * cut and given a hash of the path; NULL then, since such a key cannot be mapped between roots.
 */
char *humno_sessions_key(const char *path);

/** The shared name of a device key below the root whose key prefix is given, or NULL when it is not below it. */
char *humno_sessions_shared_name(const char *device_key, const char *root_prefix);

/** This device's key of a shared name, or NULL when it would be longer than Claude Code keeps a key whole. */
char *humno_sessions_device_key(const char *shared_name, const char *root_prefix);

/** The ignore lines the sessions' synced folder needs: only shared names sync; aliases and other keys stay local. */
void humno_sessions_ignore_lines(const char *app, const char *pattern, string_list *ignore);

#endif
