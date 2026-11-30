#include "carried.h"

#include "catalog_files.h"
#include "checks.h"
#include "file_tree.h"
#include "links.h"
#include "platform.h"
#include "render.h"
#include "sessions.h"
#include "text.h"

#include <stdlib.h>
#include <string.h>

typedef struct carried_class {
    const char *key;
    const char *prefix;
} carried_class;

static const carried_class CARRIED_CLASSES[] = { { "portable", "portable:" }, { "backup", "backup:" } };
static const char *const ALL_CLASSES[] = { "settings", "portable", "backup", "local" };

/** The pattern without its trailing `/`, empty for `.`. */
static char *pattern_folder(const char *pattern) {
    if (strcmp(pattern, ".") == 0) {
        return text_duplicate("");
    }
    return text_ends_with(pattern, "/") ? text_without_suffix(pattern, "/") : text_duplicate(pattern);
}

static char *joined(const char *base, const char *folder) {
    return folder[0] == '\0' ? text_duplicate(base) : text_format("%s/%s", base, folder);
}

/** The part of `inner` below `outer` (both patterns), or NULL when `inner` is not strictly below it. */
static char *below_pattern(const char *outer, const char *inner) {
    if (strcmp(outer, inner) == 0) {
        return NULL;
    }
    if (strcmp(outer, ".") == 0) {
        return text_duplicate(inner);
    }
    size_t length = strlen(outer);
    return strncmp(inner, outer, length) == 0 ? text_duplicate(inner + length) : NULL;
}

static void add_ignore_line(string_list *ignore, const char *relative) {
    char *folder = pattern_folder(relative);
    char *line = text_format("/%s", folder);
    string_list_add_unique(ignore, line);
    free(line);
    free(folder);
}

static void collect_ignore(const document_node *files, const char *app, const char *pattern, string_list *ignore) {
    humno_sessions_ignore_lines(app, pattern, ignore);
    for (size_t class_index = 0; class_index < COUNT_OF(ALL_CLASSES); class_index++) {
        const document_node *list = document_get(files, ALL_CLASSES[class_index]);
        for (size_t index = 0; list != NULL && index < list->child_count; index++) {
            char *relative = below_pattern(pattern, list->children[index]->string_value);
            if (relative != NULL) {
                add_ignore_line(ignore, relative);
            }
            free(relative);
        }
    }
}

static bool has_carried_above(const document_node *files, const char *pattern) {
    for (size_t class_index = 0; class_index < COUNT_OF(CARRIED_CLASSES); class_index++) {
        const document_node *list = document_get(files, CARRIED_CLASSES[class_index].key);
        for (size_t index = 0; list != NULL && index < list->child_count; index++) {
            char *relative = below_pattern(list->children[index]->string_value, pattern);
            bool above = relative != NULL;
            free(relative);
            if (above) {
                return true;
            }
        }
    }
    return false;
}

static humno_carried_path *add_path(humno_carried_survey *survey) {
    survey->paths = memory_reallocate(survey->paths, (survey->count + 1) * sizeof *survey->paths);
    humno_carried_path *path = &survey->paths[survey->count++];
    memset(path, 0, sizeof *path);
    string_list_init(&path->ignore);
    return path;
}

typedef struct carried_app {
    const char *id;
    const char *location;
    const document_node *files;
} carried_app;

static void fill_path(humno_carried_survey *survey, const carried_app *app, const carried_class *class_of_path,
                      const char *pattern) {
    humno_carried_path *path = add_path(survey);
    char *folder = pattern_folder(pattern);
    char *app_folder = text_format("%s/%s", HUMNO_CARRIED_TOP, app->id);
    path->thing = text_format("%s%s/%s", class_of_path->prefix, app->id, pattern);
    path->app = text_duplicate(app->id);
    path->pattern = text_duplicate(pattern);
    path->layout_path = joined(app_folder, folder);
    const document_node *priority = document_get(app->files, "priority");
    bool is_portable = strcmp(class_of_path->key, "portable") == 0;
    path->priority = is_portable && priority != NULL && priority->kind == DOCUMENT_INTEGER ? priority->integer_value : 0;
    collect_ignore(app->files, app->id, pattern, &path->ignore);
    path->live_path = joined(app->location, folder);
    path->outermost = !has_carried_above(app->files, pattern);
    path->layout_priority = -1;
    free(app_folder);
    free(folder);
}

static void add_app_paths(humno_carried_survey *survey, const carried_app *app) {
    for (size_t class_index = 0; class_index < COUNT_OF(CARRIED_CLASSES); class_index++) {
        const document_node *list = document_get(app->files, CARRIED_CLASSES[class_index].key);
        for (size_t index = 0; list != NULL && index < list->child_count; index++) {
            fill_path(survey, app, &CARRIED_CLASSES[class_index], list->children[index]->string_value);
        }
    }
}

static void add_app(humno_context *context, humno_carried_survey *survey, const catalog_entry *entry) {
    char *problem = NULL;
    char *location = humno_render_location(&context->config, &context->expected, entry, &problem);
    free(problem);
    if (location == NULL) {
        return;
    }
    document_node *files = humno_render_app_files(entry, &context->overlay);
    carried_app app = { entry->id, location, files };
    add_app_paths(survey, &app);
    document_free(files);
    free(location);
}

static void note(humno_carried_survey *survey, char *text) {
    string_list_add(&survey->notes, text);
    free(text);
}

static bool load_layout(humno_context *context, humno_carried_survey *survey, error_list *errors) {
    const char *path = context->config.layout_path;
    if (path == NULL) {
        note(survey, text_format("no layout is configured (init --layout, or HUMNO_LAYOUT): app data is not carried"));
        return true;
    }
    if (!humno_layout_load(path, context->config.device, &survey->layout, errors)) {
        humno_layout_free(&survey->layout);
        return false;
    }
    survey->has_layout = true;
    if (survey->layout.device == NULL) {
        note(survey, text_format("%s has no [devices.%s]: app data is carried once this device has joined", path,
                                 context->config.device));
    }
    return true;
}

static void note_below_threshold(humno_carried_survey *survey, const humno_carried_path *path) {
    long long threshold = humno_layout_threshold(&survey->layout);
    long long pin = humno_layout_pin(&survey->layout, path->layout_path);
    if (path->layout_priority < 0 || path->layout_priority == 0 || path->layout_priority >= threshold ||
        pin >= threshold) {
        return;
    }
    note(survey, text_format("%s is at priority %lld, below node %s's threshold %lld: its files would be handed off "
                             "from this device, so pin it for the node",
                             path->layout_path, path->layout_priority, survey->layout.node_id, threshold));
}

static void place_in_layout(humno_carried_survey *survey, humno_carried_path *path) {
    path->synced_path = humno_layout_folder_location(&survey->layout, path->layout_path);
    path->layout_priority = humno_layout_folder_priority(&survey->layout, path->layout_path);
    if (survey->layout.node != NULL) {
        note_below_threshold(survey, path);
    }
}

bool humno_carried_survey_build(humno_context *context, humno_carried_survey *survey, error_list *errors) {
    memset(survey, 0, sizeof *survey);
    string_list_init(&survey->notes);
    for (size_t index = 0; index < context->expected.apps.count; index++) {
        const catalog_entry *entry = catalog_find(&context->available.apps, context->expected.apps.items[index]);
        if (entry != NULL) {
            add_app(context, survey, entry);
        }
    }
    if (survey->count == 0) {
        return true;
    }
    if (!load_layout(context, survey, errors)) {
        return false;
    }
    for (size_t index = 0; survey->has_layout && survey->layout.device != NULL && index < survey->count; index++) {
        place_in_layout(survey, &survey->paths[index]);
    }
    return true;
}

void humno_carried_survey_free(humno_carried_survey *survey) {
    for (size_t index = 0; index < survey->count; index++) {
        humno_carried_path *path = &survey->paths[index];
        free(path->thing);
        free(path->app);
        free(path->pattern);
        free(path->layout_path);
        free(path->live_path);
        free(path->synced_path);
        string_list_free(&path->ignore);
    }
    free(survey->paths);
    string_list_free(&survey->notes);
    if (survey->has_layout) {
        humno_layout_free(&survey->layout);
    }
    memset(survey, 0, sizeof *survey);
}

const humno_carried_path *humno_carried_find(const humno_carried_survey *survey, const char *app,
                                             const char *pattern) {
    for (size_t index = 0; index < survey->count; index++) {
        if (strcmp(survey->paths[index].app, app) == 0 && strcmp(survey->paths[index].pattern, pattern) == 0) {
            return &survey->paths[index];
        }
    }
    return NULL;
}

bool humno_carried_is_linked(const humno_carried_path *path) {
    if (path->synced_path == NULL || path->layout_priority < 0) {
        return false;
    }
    return !path->outermost || humno_links_leads_to(path->live_path, path->synced_path);
}

static bool exists(const char *path) {
    return platform_is_directory(path) || platform_is_file(path) || humno_links_is_link(path);
}

static const char *machine_side(const humno_carried_path *path) {
    if (humno_links_is_link(path->live_path)) {
        return "a link elsewhere";
    }
    if (platform_is_directory(path->live_path)) {
        return "a folder of its own";
    }
    return platform_is_file(path->live_path) ? "a file" : "absent";
}

static void report_path(const humno_carried_path *path, humno_report *report) {
    if (path->synced_path == NULL) {
        return;
    }
    if (path->layout_priority < 0) {
        char *detail = text_format("%s at priority %lld", path->layout_path, path->priority);
        humno_report_add(report, HUMNO_STATE_UNDECLARED, path->thing, detail);
        free(detail);
    } else if (!humno_carried_is_linked(path)) {
        char *detail = text_format("%s is %s, not a link to %s", path->live_path, machine_side(path),
                                   path->synced_path);
        humno_report_add(report, HUMNO_STATE_UNLINKED, path->thing, detail);
        free(detail);
    }
}

bool humno_carried_check(humno_context *context, humno_report *report, error_list *errors) {
    humno_carried_survey survey;
    bool valid = humno_carried_survey_build(context, &survey, errors);
    for (size_t index = 0; valid && index < survey.count; index++) {
        report_path(&survey.paths[index], report);
    }
    for (size_t index = 0; valid && index < survey.notes.count; index++) {
        humno_report_note(report, "%s", survey.notes.items[index]);
    }
    humno_carried_survey_free(&survey);
    return valid;
}

static const humno_carried_path *find_thing(const humno_carried_survey *survey, const char *thing) {
    for (size_t index = 0; index < survey->count; index++) {
        if (strcmp(survey->paths[index].thing, thing) == 0) {
            return &survey->paths[index];
        }
    }
    return NULL;
}

static bool declare(humno_context *context, const humno_carried_survey *survey, const humno_carried_path *path,
                    error_list *errors) {
    char *table = humno_layout_folder_text(path->layout_path, path->priority, &path->ignore);
    bool written = humno_layout_append(survey->layout.path, table, errors);
    free(table);
    if (written) {
        fprintf(context->output, "wrote [folders.\"%s\"] into %s; commit it in its repo with git\n", path->layout_path,
                survey->layout.path);
    }
    return written;
}

static bool link_path(const humno_carried_path *path, error_list *errors) {
    if (humno_links_is_link(path->live_path) && !humno_links_remove(path->live_path, errors)) {
        return false;
    }
    return directory_make_all(path->synced_path, errors) &&
           humno_links_make(path->live_path, path->synced_path, errors);
}

static bool refuse_file(const humno_carried_path *path, error_list *errors) {
    error_push(errors, path->live_path, 0, "is a file, but %s carries a folder", path->thing);
    return false;
}

static bool take_machine_files(humno_context *context, const humno_carried_path *path, error_list *errors) {
    if (!humno_links_move_contents(path->live_path, path->synced_path, errors)) {
        return false;
    }
    humno_render_remove_tree(path->live_path);
    fprintf(context->output, "moved the files of %s into %s\n", path->live_path, path->synced_path);
    return true;
}

static bool keep_unlinked(humno_context *context, const humno_carried_path *path, error_list *errors) {
    bool is_folder = platform_is_directory(path->live_path) && !humno_links_is_link(path->live_path);
    if (platform_is_file(path->live_path) && !humno_links_is_link(path->live_path)) {
        return refuse_file(path, errors);
    }
    if (is_folder && !(directory_make_all(path->synced_path, errors) && take_machine_files(context, path, errors))) {
        return false;
    }
    return link_path(path, errors);
}

static bool drop_unlinked(humno_context *context, const humno_carried_path *path, error_list *errors) {
    if (exists(path->live_path) && !humno_links_is_link(path->live_path)) {
        char *aside = humno_links_move_aside(path->live_path, errors);
        if (aside == NULL) {
            return false;
        }
        fprintf(context->output, "moved %s aside to %s\n", path->live_path, aside);
        free(aside);
    }
    return link_path(path, errors);
}

static bool refuse_unknown(const humno_item *item, error_list *errors) {
    error_push(errors, NULL, 0, "'%s' no longer differs on this machine: status lists what does", item->thing);
    return false;
}

static bool act(humno_context *context, const humno_item *item, bool keep, error_list *errors) {
    humno_carried_survey survey;
    bool valid = humno_carried_survey_build(context, &survey, errors);
    const humno_carried_path *path = valid ? find_thing(&survey, item->thing) : NULL;
    if (valid && path == NULL) {
        valid = refuse_unknown(item, errors);
    } else if (valid && item->state == HUMNO_STATE_UNDECLARED && keep) {
        valid = declare(context, &survey, path, errors);
    } else if (valid && item->state == HUMNO_STATE_UNDECLARED) {
        error_push(errors, NULL, 0, "'%s' is not in the layout, and nothing on the machine goes back: keep declares it",
                   item->thing);
        valid = false;
    } else if (valid) {
        valid = keep ? keep_unlinked(context, path, errors) : drop_unlinked(context, path, errors);
    }
    humno_carried_survey_free(&survey);
    return valid;
}

bool humno_carried_keep(humno_context *context, const humno_item *item, error_list *errors) {
    return act(context, item, true, errors);
}

bool humno_carried_drop(humno_context *context, const humno_item *item, error_list *errors) {
    return act(context, item, false, errors);
}

static bool needs_only_a_link(const humno_carried_path *path) {
    return path->synced_path != NULL && path->layout_priority >= 0 && path->outermost && !exists(path->live_path);
}

bool humno_carried_apply(humno_context *context, error_list *errors) {
    humno_carried_survey survey;
    bool valid = humno_carried_survey_build(context, &survey, errors);
    size_t linked = 0;
    size_t waiting = 0;
    for (size_t index = 0; valid && index < survey.count; index++) {
        const humno_carried_path *path = &survey.paths[index];
        if (needs_only_a_link(path)) {
            valid = link_path(path, errors);
            linked++;
        } else if (path->synced_path != NULL && !humno_carried_is_linked(path)) {
            waiting++;
        }
    }
    if (valid) {
        fprintf(context->output, "linked %zu carried path%s\n", linked, linked == 1 ? "" : "s");
        if (waiting > 0) {
            fprintf(context->output, "note: %zu carried path%s need keep or drop first (status lists them)\n", waiting,
                    waiting == 1 ? "" : "s");
        }
    }
    humno_carried_survey_free(&survey);
    return valid;
}
