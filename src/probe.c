#include "probe.h"

#include "snapshot.h"
#include "text.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static const int SHELL_NOT_FOUND = 127;
static const int WINDOWS_NOT_FOUND = 9009;

int humno_probe_run(humno_context *context, const char *const *arguments, char **output) {
    error_list ignored;
    error_list_init(&ignored);
    char *captured = NULL;
    int status = context->runner->capture(context->runner, arguments, &captured, &ignored);
    error_list_free(&ignored);
    *output = captured == NULL ? text_duplicate("") : captured;
    return status;
}

bool humno_probe_is_missing(int status) {
    return status < 0 || status == SHELL_NOT_FOUND || status == WINDOWS_NOT_FOUND;
}

static void add_trimmed(string_list *lines, const char *start, size_t length) {
    while (length > 0 && (start[length - 1] == '\r' || start[length - 1] == ' ')) {
        length--;
    }
    if (length == 0) {
        return;
    }
    char *line = memory_allocate(length + 1);
    memcpy(line, start, length);
    line[length] = '\0';
    string_list_add(lines, line);
    free(line);
}

void humno_probe_lines(const char *text, string_list *lines) {
    const char *start = text;
    for (const char *cursor = text;; cursor++) {
        if (*cursor == '\n' || *cursor == '\0') {
            add_trimmed(lines, start, (size_t)(cursor - start));
            if (*cursor == '\0') {
                return;
            }
            start = cursor + 1;
        }
    }
}

void humno_probe_words(const char *line, string_list *words) {
    const char *cursor = line;
    while (*cursor != '\0') {
        while (*cursor == ' ' || *cursor == '\t') {
            cursor++;
        }
        const char *start = cursor;
        while (*cursor != '\0' && *cursor != ' ' && *cursor != '\t') {
            cursor++;
        }
        add_trimmed(words, start, (size_t)(cursor - start));
    }
}

bool humno_probe_list_remove(string_list *list, const char *text) {
    for (size_t index = 0; index < list->count; index++) {
        if (strcmp(list->items[index], text) == 0) {
            free(list->items[index]);
            memmove(&list->items[index], &list->items[index + 1], (list->count - index - 1) * sizeof *list->items);
            list->count--;
            return true;
        }
    }
    return false;
}

static bool equal_ignoring_case(const char *left, const char *right) {
    while (*left != '\0' && tolower((unsigned char)*left) == tolower((unsigned char)*right)) {
        left++;
        right++;
    }
    return *left == '\0' && *right == '\0';
}

bool humno_probe_contains_ignoring_case(const string_list *list, const char *text) {
    for (size_t index = 0; index < list->count; index++) {
        if (equal_ignoring_case(list->items[index], text)) {
            return true;
        }
    }
    return false;
}

bool humno_probe_change(humno_context *context, const char *const *arguments, bool privileged, error_list *errors) {
    int status = privileged ? humno_context_run_privileged(context, arguments, errors)
                            : runner_run(context->runner, arguments, errors);
    if (status == 0) {
        return true;
    }
    char *line = command_line_text(arguments);
    error_push(errors, NULL, 0, "%s exited with %d", line, status);
    free(line);
    return false;
}

bool humno_probe_change_in_snapshot(humno_context *context, const char *description, const char *const *arguments,
                                    error_list *errors) {
    size_t errors_before = errors->count;
    humno_snapshot snapshot = humno_snapshot_begin(context, description, errors);
    if (errors->count != errors_before) {
        return false;
    }
    bool changed = humno_probe_change(context, arguments, true, errors);
    humno_snapshot_end(context, snapshot, description, errors);
    return changed && errors->count == errors_before;
}
