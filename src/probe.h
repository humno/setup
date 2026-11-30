#ifndef HUMNO_SETUP_PROBE_H
#define HUMNO_SETUP_PROBE_H

#include "context.h"

#include <stdbool.h>

/**
 * Runs a read-only command and returns its exit status; *output is always set, empty when nothing came back.
 *
 * @implNote Goes to runner->capture directly, so a probe is never written to the log the way a change is.
 */
int humno_probe_run(humno_context *context, const char *const *arguments, char **output);

/** True for the status of a program that is not installed: it could not start, or the shell did not find it. */
bool humno_probe_is_missing(int status);

/** The text's non-empty lines, each without its line end. */
void humno_probe_lines(const char *text, string_list *lines);

/** The line's words, split at spaces and tabs. */
void humno_probe_words(const char *line, string_list *words);

bool humno_probe_list_remove(string_list *list, const char *text);
bool humno_probe_contains_ignoring_case(const string_list *list, const char *text);

/** Runs a change, privileged or not, and pushes an error naming the command when it does not exit 0. */
bool humno_probe_change(humno_context *context, const char *const *arguments, bool privileged, error_list *errors);

/** A privileged change between a snapper pre and post snapshot; nothing runs when the pre snapshot fails. */
bool humno_probe_change_in_snapshot(humno_context *context, const char *description, const char *const *arguments,
                                    error_list *errors);

#endif
