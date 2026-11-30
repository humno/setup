#include "snapshot.h"

#include "probe.h"
#include "text.h"

#include <stdlib.h>
#include <string.h>

static bool root_is_btrfs(humno_context *context) {
    const char *const arguments[] = { "findmnt", "-no", "FSTYPE", "/", NULL };
    char *output = NULL;
    int status = humno_probe_run(context, arguments, &output);
    string_list lines;
    string_list_init(&lines);
    humno_probe_lines(output, &lines);
    bool btrfs = status == 0 && lines.count > 0 && strcmp(lines.items[0], "btrfs") == 0;
    string_list_free(&lines);
    free(output);
    return btrfs;
}

static bool snapper_runs(humno_context *context) {
    const char *const arguments[] = { "snapper", "--version", NULL };
    char *output = NULL;
    int status = humno_probe_run(context, arguments, &output);
    free(output);
    return status == 0;
}

static void report_failure(const char *const *arguments, int status, error_list *errors) {
    char *line = command_line_text(arguments);
    error_push(errors, NULL, 0, "%s did not create a snapshot (exit %d)", line, status);
    free(line);
}

/** @implNote Captured through runner_capture, not probed: creating a snapshot is a change and belongs in the log. */
static long create_snapshot(humno_context *context, const char *const *snapper_arguments, error_list *errors) {
    size_t count = 0;
    while (snapper_arguments[count] != NULL) {
        count++;
    }
    const char **arguments = memory_allocate((count + 2) * sizeof *arguments);
    size_t offset = context->administrator ? 0 : 1;
    arguments[0] = "sudo";
    memcpy(arguments + offset, snapper_arguments, (count + 1) * sizeof *arguments);
    char *output = NULL;
    int status = runner_capture(context->runner, arguments, &output, errors);
    char *end = output;
    long number = status == 0 ? strtol(output, &end, 10) : 0;
    if (number <= 0 || end == output) {
        report_failure(arguments, status, errors);
        number = 0;
    }
    free(output);
    free(arguments);
    return number;
}

humno_snapshot humno_snapshot_begin(humno_context *context, const char *description, error_list *errors) {
    humno_snapshot snapshot = { 0 };
    if (!root_is_btrfs(context) || !snapper_runs(context)) {
        return snapshot;
    }
    const char *const arguments[] = { "snapper", "-c", "root", "create", "--type", "pre",
                                      "--cleanup-algorithm", "number", "--print-number", "--description",
                                      description, NULL };
    snapshot.number = create_snapshot(context, arguments, errors);
    return snapshot;
}

void humno_snapshot_end(humno_context *context, humno_snapshot snapshot, const char *description,
                        error_list *errors) {
    if (snapshot.number == 0) {
        return;
    }
    char *pre_number = text_format("%ld", snapshot.number);
    const char *const arguments[] = { "snapper", "-c", "root", "create", "--type", "post",
                                      "--cleanup-algorithm", "number", "--print-number", "--pre-number",
                                      pre_number, "--description", description, NULL };
    create_snapshot(context, arguments, errors);
    free(pre_number);
}
