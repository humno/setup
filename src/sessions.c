#include "sessions.h"

#include "carried.h"
#include "checks.h"
#include "file_tree.h"
#include "links.h"
#include "platform.h"
#include "render.h"
#include "text.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static const char *const THING_PREFIX = "session:";
/** Claude Code 2.1.332 keeps a key whole up to this length, and cuts and hashes a longer one. */
static const size_t LONGEST_KEY = 200;

char *humno_sessions_key(const char *path) {
    if (strlen(path) > LONGEST_KEY) {
        return NULL;
    }
    char *key = text_duplicate(path);
    for (char *character = key; *character != '\0'; character++) {
        *character = isalnum((unsigned char)*character) && (unsigned char)*character < 128 ? *character : '-';
    }
    return key;
}

/** @implNote Windows file systems ignore case, so `f--x` and `F--x` are one folder there. */
static bool starts_with_prefix(const char *key, const char *prefix) {
    size_t length = strlen(prefix);
#ifdef _WIN32
    return _strnicmp(key, prefix, length) == 0;
#else
    return strncmp(key, prefix, length) == 0;
#endif
}

char *humno_sessions_shared_name(const char *device_key, const char *root_prefix) {
    bool is_key = strlen(device_key) <= LONGEST_KEY && strchr(device_key, '.') == NULL;
    if (!is_key || !starts_with_prefix(device_key, root_prefix) ||
        starts_with_prefix(device_key, HUMNO_SESSIONS_SHARED_PREFIX)) {
        return NULL;
    }
    return text_format("%s%s", HUMNO_SESSIONS_SHARED_PREFIX, device_key + strlen(root_prefix));
}

char *humno_sessions_device_key(const char *shared_name, const char *root_prefix) {
    char *key = text_format("%s%s", root_prefix, shared_name + strlen(HUMNO_SESSIONS_SHARED_PREFIX));
    if (strlen(key) > LONGEST_KEY) {
        free(key);
        return NULL;
    }
    return key;
}

void humno_sessions_ignore_lines(const char *app, const char *pattern, string_list *ignore) {
    if (strcmp(app, HUMNO_SESSIONS_APP) != 0 || strcmp(pattern, HUMNO_SESSIONS_PATTERN) != 0) {
        return;
    }
    string_list_add_unique(ignore, "!/" HUMNO_SESSIONS_SHARED_PREFIX "*");
    string_list_add_unique(ignore, "/*");
}

typedef struct session_difference {
    humno_state state;
    char *thing;
    /** The folder status names: the device's key for unshared, the shared name for unlinked. */
    char *name;
    char *shared_name;
    char *device_key;
} session_difference;

typedef struct sessions_survey {
    humno_carried_survey carried;
    char *projects;
    char *root_prefix;
    session_difference *differences;
    size_t count;
    size_t too_long;
} sessions_survey;

static void add_difference(sessions_survey *survey, humno_state state, const char *name, const char *shared_name,
                           const char *device_key) {
    survey->differences = memory_reallocate(survey->differences, (survey->count + 1) * sizeof *survey->differences);
    session_difference *difference = &survey->differences[survey->count++];
    difference->state = state;
    difference->thing = text_format("%s%s", THING_PREFIX, name);
    difference->name = text_duplicate(name);
    difference->shared_name = text_duplicate(shared_name);
    difference->device_key = text_duplicate(device_key);
}

static bool is_real_folder(const char *path) {
    return platform_is_directory(path) && !humno_links_is_link(path);
}

static void survey_shared(sessions_survey *survey, const char *shared_name) {
    char *device_key = humno_sessions_device_key(shared_name, survey->root_prefix);
    if (device_key == NULL) {
        survey->too_long++;
        return;
    }
    char *alias = path_join(survey->projects, device_key);
    char *shared = path_join(survey->projects, shared_name);
    if (!is_real_folder(alias) && !humno_links_leads_to(alias, shared)) {
        add_difference(survey, HUMNO_STATE_UNLINKED, shared_name, shared_name, device_key);
    }
    free(shared);
    free(alias);
    free(device_key);
}

/** @implNote A key holds no `.`, so a name with one (a folder drop moved aside) is no project of Claude Code's. */
static void survey_entry(sessions_survey *survey, const char *name) {
    if (strchr(name, '.') != NULL) {
        return;
    }
    char *path = path_join(survey->projects, name);
    if (strncmp(name, HUMNO_SESSIONS_SHARED_PREFIX, strlen(HUMNO_SESSIONS_SHARED_PREFIX)) == 0) {
        if (is_real_folder(path)) {
            survey_shared(survey, name);
        }
    } else if (is_real_folder(path)) {
        char *shared_name = humno_sessions_shared_name(name, survey->root_prefix);
        if (shared_name != NULL) {
            add_difference(survey, HUMNO_STATE_UNSHARED, name, shared_name, name);
        }
        free(shared_name);
    }
    free(path);
}

static bool survey_projects(sessions_survey *survey, error_list *errors) {
    string_list names;
    string_list_init(&names);
    bool valid = platform_list_directories(survey->projects, &names, errors);
    string_list_sort(&names);
    for (size_t index = 0; valid && index < names.count; index++) {
        survey_entry(survey, names.items[index]);
    }
    string_list_free(&names);
    return valid;
}

/** @implNote Sessions are looked at only once projects/ itself is linked: before, they are the carried path's. */
static bool survey_build(humno_context *context, sessions_survey *survey, error_list *errors) {
    memset(survey, 0, sizeof *survey);
    if (!humno_carried_survey_build(context, &survey->carried, errors)) {
        return false;
    }
    const humno_carried_path *projects =
        humno_carried_find(&survey->carried, HUMNO_SESSIONS_APP, HUMNO_SESSIONS_PATTERN);
    if (projects == NULL || !humno_carried_is_linked(projects)) {
        return true;
    }
    survey->projects = text_duplicate(projects->synced_path);
    char *root = text_format("%s/", survey->carried.layout.device_root);
    survey->root_prefix = humno_sessions_key(root);
    free(root);
    return survey_projects(survey, errors);
}

static void survey_free(sessions_survey *survey) {
    for (size_t index = 0; index < survey->count; index++) {
        free(survey->differences[index].thing);
        free(survey->differences[index].name);
        free(survey->differences[index].shared_name);
        free(survey->differences[index].device_key);
    }
    free(survey->differences);
    free(survey->projects);
    free(survey->root_prefix);
    humno_carried_survey_free(&survey->carried);
    memset(survey, 0, sizeof *survey);
}

bool humno_sessions_check(humno_context *context, humno_report *report, error_list *errors) {
    sessions_survey survey;
    bool valid = survey_build(context, &survey, errors);
    for (size_t index = 0; valid && index < survey.count; index++) {
        const session_difference *difference = &survey.differences[index];
        char *detail = difference->state == HUMNO_STATE_UNSHARED
                           ? text_format("shared as %s", difference->shared_name)
                           : text_format("no alias %s here", difference->device_key);
        humno_report_add(report, difference->state, difference->thing, detail);
        free(detail);
    }
    if (valid && survey.too_long > 0) {
        humno_report_note(report, "%zu shared Claude project%s would have a key longer than %zu characters here, "
                                  "which Claude Code hashes: not linked",
                          survey.too_long, survey.too_long == 1 ? "" : "s", LONGEST_KEY);
    }
    survey_free(&survey);
    return valid;
}

static bool link_alias(const sessions_survey *survey, const session_difference *difference, error_list *errors) {
    char *alias = path_join(survey->projects, difference->device_key);
    char *shared = path_join(survey->projects, difference->shared_name);
    bool linked = (!humno_links_is_link(alias) || humno_links_remove(alias, errors)) &&
                  directory_make_all(shared, errors) && humno_links_make(alias, shared, errors);
    free(shared);
    free(alias);
    return linked;
}

static bool share(humno_context *context, const sessions_survey *survey, const session_difference *difference,
                  error_list *errors) {
    char *own = path_join(survey->projects, difference->device_key);
    char *shared = path_join(survey->projects, difference->shared_name);
    bool moved = humno_links_move_contents(own, shared, errors);
    if (moved) {
        humno_render_remove_tree(own);
        fprintf(context->output, "moved the sessions of %s into %s\n", difference->device_key,
                difference->shared_name);
    }
    free(shared);
    free(own);
    return moved && link_alias(survey, difference, errors);
}

static bool set_aside(humno_context *context, const sessions_survey *survey, const session_difference *difference,
                      error_list *errors) {
    char *own = path_join(survey->projects, difference->device_key);
    char *aside = humno_links_move_aside(own, errors);
    free(own);
    if (aside == NULL) {
        return false;
    }
    fprintf(context->output, "moved %s aside to %s\n", difference->device_key, aside);
    free(aside);
    return link_alias(survey, difference, errors);
}

static bool act(humno_context *context, const humno_item *item, bool keep, error_list *errors) {
    sessions_survey survey;
    bool valid = survey_build(context, &survey, errors);
    const session_difference *found = NULL;
    for (size_t index = 0; valid && index < survey.count; index++) {
        found = strcmp(survey.differences[index].thing, item->thing) == 0 ? &survey.differences[index] : found;
    }
    if (valid && found == NULL) {
        error_push(errors, NULL, 0, "'%s' no longer differs on this machine: status lists what does", item->thing);
        valid = false;
    } else if (valid && found->state == HUMNO_STATE_UNSHARED) {
        valid = keep ? share(context, &survey, found, errors) : set_aside(context, &survey, found, errors);
    } else if (valid) {
        valid = link_alias(&survey, found, errors);
    }
    survey_free(&survey);
    return valid;
}

bool humno_sessions_keep(humno_context *context, const humno_item *item, error_list *errors) {
    return act(context, item, true, errors);
}

bool humno_sessions_drop(humno_context *context, const humno_item *item, error_list *errors) {
    return act(context, item, false, errors);
}

bool humno_sessions_apply(humno_context *context, error_list *errors) {
    sessions_survey survey;
    bool valid = survey_build(context, &survey, errors);
    size_t linked = 0;
    for (size_t index = 0; valid && index < survey.count; index++) {
        const session_difference *difference = &survey.differences[index];
        char *alias = path_join(survey.projects, difference->device_key);
        if (difference->state == HUMNO_STATE_UNLINKED && !platform_is_directory(alias) &&
            !humno_links_is_link(alias)) {
            valid = link_alias(&survey, difference, errors);
            linked++;
        }
        free(alias);
    }
    if (valid && survey.projects != NULL) {
        fprintf(context->output, "linked %zu shared Claude project%s\n", linked, linked == 1 ? "" : "s");
    }
    survey_free(&survey);
    return valid;
}
