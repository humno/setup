#include "checks.h"

#include "probe.h"
#include "text.h"

#include <stdlib.h>
#include <string.h>

static const char *const SYSTEM_PREFIX = "service:";
static const char *const USER_PREFIX = "user-service:";

/** The systemctl arguments of one service manager and what the overlay expects of it. */
typedef struct service_scope {
    const char *prefix;
    bool user;
    const string_list *expected;
} service_scope;

static bool starts_with(const char *text, const char *prefix) {
    return strncmp(text, prefix, strlen(prefix)) == 0;
}

/** A line is "unit state preset"; the unit counts when no preset enabled it. */
static void report_line(humno_report *report, const service_scope *scope, const char *line) {
    string_list words;
    string_list_init(&words);
    humno_probe_words(line, &words);
    bool by_preset = words.count >= 3 && strcmp(words.items[2], "enabled") == 0;
    if (words.count >= 2 && !by_preset && !string_list_contains(scope->expected, words.items[0])) {
        char *thing = text_format("%s%s", scope->prefix, words.items[0]);
        char *detail = text_format("preset %s", words.count >= 3 ? words.items[2] : "unknown");
        humno_report_add(report, HUMNO_STATE_ENABLED, thing, detail);
        free(detail);
        free(thing);
    }
    string_list_free(&words);
}

/** @implNote systemctl list-unit-files exits 1 when no unit matches the state, which is no failure. */
static bool lists_units(int status, const string_list *lines) {
    return status == 0 || (status == 1 && lines->count == 0);
}

static void check_scope(humno_context *context, humno_report *report, const service_scope *scope) {
    const char *const system_arguments[] = { "systemctl", "list-unit-files", "--state=enabled", "--no-legend",
                                             "--no-pager", NULL };
    const char *const user_arguments[] = { "systemctl", "--user", "list-unit-files", "--state=enabled",
                                           "--no-legend", "--no-pager", NULL };
    char *output = NULL;
    int status = humno_probe_run(context, scope->user ? user_arguments : system_arguments, &output);
    const char *which = scope->user ? "user services" : "services";
    string_list lines;
    string_list_init(&lines);
    humno_probe_lines(output, &lines);
    if (humno_probe_is_missing(status)) {
        humno_report_note(report, "%s: systemctl is not installed", which);
    } else if (!lists_units(status, &lines)) {
        humno_report_note(report, "%s: systemctl exited with %d", which, status);
    } else {
        for (size_t index = 0; index < lines.count; index++) {
            report_line(report, scope, lines.items[index]);
        }
    }
    string_list_free(&lines);
    free(output);
}

bool humno_services_check(humno_context *context, humno_report *report, error_list *errors) {
    (void)errors;
    if (context->config.os != HUMNO_OS_LINUX) {
        return true;
    }
    service_scope system = { SYSTEM_PREFIX, false, &context->expected.services_system };
    check_scope(context, report, &system);
    if (context->administrator) {
        humno_report_note(report, "user services: running as root, which has no user session to ask");
        return true;
    }
    service_scope user = { USER_PREFIX, true, &context->expected.services_user };
    check_scope(context, report, &user);
    return true;
}

bool humno_services_keep(humno_context *context, const humno_item *item, error_list *errors) {
    if (starts_with(item->thing, USER_PREFIX)) {
        string_list_add_unique(&context->overlay.services_user, item->thing + strlen(USER_PREFIX));
    } else if (starts_with(item->thing, SYSTEM_PREFIX)) {
        string_list_add_unique(&context->overlay.services_system, item->thing + strlen(SYSTEM_PREFIX));
    } else {
        error_push(errors, NULL, 0, "keep %s: not a service", item->thing);
        return false;
    }
    context->overlay_changed = true;
    return true;
}

/** @implNote A user unit lives in the home folder, outside the root snapshot, so only the system one is wrapped. */
bool humno_services_drop(humno_context *context, const humno_item *item, error_list *errors) {
    if (starts_with(item->thing, USER_PREFIX)) {
        const char *const arguments[] = { "systemctl", "--user", "disable", "--now",
                                          item->thing + strlen(USER_PREFIX), NULL };
        return humno_probe_change(context, arguments, false, errors);
    }
    if (!starts_with(item->thing, SYSTEM_PREFIX)) {
        error_push(errors, NULL, 0, "drop %s: not a service", item->thing);
        return false;
    }
    const char *const arguments[] = { "systemctl", "disable", "--now", item->thing + strlen(SYSTEM_PREFIX), NULL };
    char *description = text_format("humno-setup drop %s", item->thing);
    bool dropped = humno_probe_change_in_snapshot(context, description, arguments, errors);
    free(description);
    return dropped;
}
