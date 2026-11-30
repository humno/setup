#include "checks.h"

#include "catalog_files.h"
#include "file_tree.h"
#include "platform.h"
#include "render.h"
#include "text.h"

#include <stdlib.h>
#include <string.h>

static const char *const THING_PREFIX = "setting:";

typedef struct setting_difference {
    humno_state state;
    char *thing;
    char *app;
    char *path;
    char *live_path;
    /** Where the stored copy is or goes, `.age` included for an encrypted setting. */
    char *store_path;
    bool encrypted;
    bool template_file;
} setting_difference;

typedef struct settings_survey {
    humno_settings_plan plan;
    humno_render render;
    bool rendered;
    setting_difference *differences;
    size_t count;
} settings_survey;

static const char *plural(size_t count) {
    return count == 1 ? "" : "s";
}

static setting_difference *add_difference(settings_survey *survey, humno_state state, const char *app,
                                          const char *thing_path) {
    survey->differences = memory_reallocate(survey->differences, (survey->count + 1) * sizeof *survey->differences);
    setting_difference *difference = &survey->differences[survey->count++];
    memset(difference, 0, sizeof *difference);
    difference->state = state;
    difference->app = text_duplicate(app);
    difference->thing = text_format("%s%s/%s", THING_PREFIX, app, thing_path);
    return difference;
}

static void add_stored_difference(settings_survey *survey, humno_state state, const humno_setting_file *file) {
    setting_difference *difference = add_difference(survey, state, file->app, file->path);
    difference->path = text_duplicate(file->path);
    difference->live_path = text_duplicate(file->live_path);
    difference->store_path = text_duplicate(file->store_path);
    difference->encrypted = file->encrypted;
    difference->template_file = file->template_file;
}

static void add_status_differences(settings_survey *survey, const string_list *targets, humno_state state) {
    for (size_t index = 0; index < targets->count; index++) {
        const humno_setting_file *file = humno_render_find(&survey->render, targets->items[index]);
        if (file != NULL) {
            add_stored_difference(survey, state, file);
        }
    }
}

static bool survey_status(humno_context *context, settings_survey *survey, error_list *errors) {
    const char *const command[] = { "status", "--include", "files", NULL };
    char *output = NULL;
    if (!humno_render_chezmoi(context->runner, &context->config, &survey->render, NULL, command, &output, errors)) {
        return false;
    }
    string_list modified;
    string_list absent;
    string_list_init(&modified);
    string_list_init(&absent);
    humno_render_parse_status(output, &modified, &absent);
    add_status_differences(survey, &modified, HUMNO_STATE_MODIFIED);
    add_status_differences(survey, &absent, HUMNO_STATE_ABSENT);
    string_list_free(&modified);
    string_list_free(&absent);
    free(output);
    return true;
}

static char *store_path_of(const humno_context *context, const char *app, const char *path, bool encrypted) {
    char *store = humno_config_store_directory(&context->config);
    char *stored = text_format("%s/%s/%s%s", store, app, path, encrypted ? ".age" : "");
    free(store);
    return stored;
}

static void add_new_file(humno_context *context, settings_survey *survey, const humno_settings_app *app,
                         const char *path) {
    if (humno_render_plan_stores(&survey->plan, app->id, path) ||
        humno_render_is_removed(&context->overlay, app->id, path)) {
        return;
    }
    catalog_file_match match = catalog_files_classify(app->files, path);
    if (match.file_class == CATALOG_FILE_SETTINGS) {
        setting_difference *difference = add_difference(survey, HUMNO_STATE_NEW, app->id, match.instance);
        difference->path = text_duplicate(path);
        difference->live_path = text_format("%s/%s", app->location, path);
        difference->store_path = store_path_of(context, app->id, path, match.encrypted);
        difference->encrypted = match.encrypted;
    }
    catalog_files_match_free(&match);
}

static bool survey_new_files(humno_context *context, settings_survey *survey, error_list *errors) {
    bool valid = true;
    for (size_t app_index = 0; app_index < survey->plan.app_count; app_index++) {
        const humno_settings_app *app = &survey->plan.apps[app_index];
        string_list live;
        string_list_init(&live);
        if (platform_is_directory(app->location)) {
            valid = humno_render_walk(app->location, &live, errors) && valid;
        }
        for (size_t index = 0; index < live.count; index++) {
            add_new_file(context, survey, app, live.items[index]);
        }
        string_list_free(&live);
    }
    return valid;
}

static bool survey_render(humno_context *context, settings_survey *survey, error_list *errors) {
    if (survey->rendered) {
        return true;
    }
    survey->rendered = true;
    return humno_render_create(&context->config, &survey->plan, &survey->render, errors);
}

/** @implNote chezmoi is not run at all when nothing is stored, so a device without the store needs no chezmoi. */
static bool survey_build(humno_context *context, settings_survey *survey, error_list *errors) {
    memset(survey, 0, sizeof *survey);
    if (!humno_render_plan(context, &survey->plan, errors)) {
        return false;
    }
    if (survey->plan.file_count > 0) {
        if (!survey_render(context, survey, errors)) {
            return false;
        }
        if (survey->render.file_count > 0 && !survey_status(context, survey, errors)) {
            return false;
        }
    }
    return survey_new_files(context, survey, errors);
}

static void survey_free(settings_survey *survey) {
    for (size_t index = 0; index < survey->count; index++) {
        setting_difference *difference = &survey->differences[index];
        free(difference->thing);
        free(difference->app);
        free(difference->path);
        free(difference->live_path);
        free(difference->store_path);
    }
    free(survey->differences);
    if (survey->rendered) {
        humno_render_destroy(&survey->render);
    }
    humno_render_plan_free(&survey->plan);
    memset(survey, 0, sizeof *survey);
}

static void note_left_out(const humno_render *render, const char *what, string_list *notes) {
    if (render->encrypted_left_out == 0) {
        return;
    }
    char *note = text_format("%zu encrypted setting%s%s, since this device has no age key (run humno-setup init)",
                             render->encrypted_left_out, plural(render->encrypted_left_out), what);
    string_list_add(notes, note);
    free(note);
}

static size_t new_files_of(const settings_survey *survey, const char *thing) {
    size_t count = 0;
    for (size_t index = 0; index < survey->count; index++) {
        count += strcmp(survey->differences[index].thing, thing) == 0 ? 1 : 0;
    }
    return count;
}

static void report_difference(const settings_survey *survey, const setting_difference *difference,
                              humno_report *report) {
    if (difference->state != HUMNO_STATE_NEW) {
        humno_report_add(report, difference->state, difference->thing, difference->live_path);
        return;
    }
    if (humno_report_find(report, difference->thing) == NULL) {
        size_t count = new_files_of(survey, difference->thing);
        char *detail = text_format("%zu file%s", count, plural(count));
        humno_report_add(report, HUMNO_STATE_NEW, difference->thing, detail);
        free(detail);
    }
}

static void report_notes(const string_list *notes, humno_report *report) {
    for (size_t index = 0; index < notes->count; index++) {
        humno_report_note(report, "%s", notes->items[index]);
    }
}

bool humno_settings_check(humno_context *context, humno_report *report, error_list *errors) {
    settings_survey survey;
    bool valid = survey_build(context, &survey, errors);
    if (valid) {
        for (size_t index = 0; index < survey.count; index++) {
            report_difference(&survey, &survey.differences[index], report);
        }
        note_left_out(&survey.render, "", &survey.plan.notes);
        report_notes(&survey.plan.notes, report);
    }
    survey_free(&survey);
    return valid;
}

static bool require_recipients(const humno_context *context, error_list *errors) {
    string_list recipients;
    string_list_init(&recipients);
    char *overlays = humno_config_overlays_directory(&context->config);
    bool valid = humno_overlay_recipients(overlays, &recipients, errors);
    free(overlays);
    bool found = recipients.count > 0;
    string_list_free(&recipients);
    if (valid && !found) {
        error_push(errors, NULL, 0, "no device has an age_recipient to encrypt to: run humno-setup init first");
    }
    return valid && found;
}

static bool store_encrypted(humno_context *context, settings_survey *survey, const setting_difference *difference,
                            error_list *errors) {
    if (!require_recipients(context, errors) || !survey_render(context, survey, errors)) {
        return false;
    }
    const char *const command[] = { "encrypt", "--output", difference->store_path, difference->live_path, NULL };
    return humno_render_chezmoi(context->runner, &context->config, &survey->render, NULL, command, NULL, errors);
}

static bool store_copy(humno_context *context, settings_survey *survey, const setting_difference *difference,
                       error_list *errors) {
    if (!humno_render_make_parent(difference->store_path, errors)) {
        return false;
    }
    bool stored = difference->encrypted ? store_encrypted(context, survey, difference, errors)
                                        : file_copy(difference->live_path, difference->store_path, errors);
    if (stored) {
        fprintf(context->output, "stored %s\n", difference->store_path);
    }
    return stored;
}

static bool refuse_template(const setting_difference *difference, error_list *errors) {
    error_push(errors, difference->store_path, 0,
               "is a template, which keep cannot write back: edit it there, and drop writes it onto this machine");
    return false;
}

static bool keep_difference(humno_context *context, settings_survey *survey, const setting_difference *difference,
                            error_list *errors) {
    if (difference->template_file && difference->state == HUMNO_STATE_MODIFIED) {
        return refuse_template(difference, errors);
    }
    if (difference->state != HUMNO_STATE_ABSENT) {
        return store_copy(context, survey, difference, errors);
    }
    char *removed = text_format("%s/%s", difference->app, difference->path);
    string_list_add_unique(&context->overlay.settings_remove, removed);
    free(removed);
    context->overlay_changed = true;
    return true;
}

static bool refuse_unknown(const humno_item *item, error_list *errors) {
    error_push(errors, NULL, 0, "'%s' no longer differs on this machine: status lists what does", item->thing);
    return false;
}

bool humno_settings_keep(humno_context *context, const humno_item *item, error_list *errors) {
    settings_survey survey;
    bool valid = survey_build(context, &survey, errors);
    bool found = false;
    for (size_t index = 0; valid && index < survey.count; index++) {
        if (strcmp(survey.differences[index].thing, item->thing) == 0) {
            found = true;
            valid = keep_difference(context, &survey, &survey.differences[index], errors);
        }
    }
    if (valid && !found) {
        valid = refuse_unknown(item, errors);
    } else if (valid && item->state != HUMNO_STATE_ABSENT) {
        fprintf(context->output, "commit settings/ in %s with git\n", context->config.data_directory);
    }
    survey_free(&survey);
    return valid;
}

static bool make_state_directory(const humno_context *context, error_list *errors) {
    return directory_make_all(context->config.state_directory, errors);
}

static bool apply_targets(humno_context *context, const humno_render *render, const string_list *targets,
                          error_list *errors) {
    const char **command = memory_allocate((targets->count + 3) * sizeof *command);
    command[0] = "apply";
    command[1] = "--force";
    for (size_t index = 0; index < targets->count; index++) {
        command[2 + index] = targets->items[index];
    }
    command[2 + targets->count] = NULL;
    char *state = humno_config_chezmoi_state_path(&context->config);
    bool applied = make_state_directory(context, errors) &&
                   humno_render_chezmoi(context->runner, &context->config, render, state, command, NULL, errors);
    free(state);
    free(command);
    return applied;
}

static bool delete_live_file(const setting_difference *difference, error_list *errors) {
    if (remove(difference->live_path) == 0) {
        return true;
    }
    error_push(errors, difference->live_path, 0, "cannot delete the file");
    return false;
}

bool humno_settings_drop(humno_context *context, const humno_item *item, error_list *errors) {
    settings_survey survey;
    bool valid = survey_build(context, &survey, errors);
    string_list targets;
    string_list_init(&targets);
    bool found = false;
    for (size_t index = 0; valid && index < survey.count; index++) {
        const setting_difference *difference = &survey.differences[index];
        if (strcmp(difference->thing, item->thing) != 0) {
            continue;
        }
        found = true;
        if (difference->state == HUMNO_STATE_NEW) {
            valid = delete_live_file(difference, errors);
        } else {
            string_list_add(&targets, difference->live_path);
        }
    }
    if (valid && !found) {
        valid = refuse_unknown(item, errors);
    }
    if (valid && targets.count > 0) {
        valid = apply_targets(context, &survey.render, &targets, errors);
    }
    string_list_free(&targets);
    survey_free(&survey);
    return valid;
}

static void print_notes(FILE *output, const string_list *notes) {
    for (size_t index = 0; index < notes->count; index++) {
        fprintf(output, "note: %s\n", notes->items[index]);
    }
}

bool humno_settings_apply(humno_context *context, error_list *errors) {
    humno_settings_plan plan;
    if (!humno_render_plan(context, &plan, errors)) {
        humno_render_plan_free(&plan);
        return false;
    }
    humno_render render;
    memset(&render, 0, sizeof render);
    bool valid = plan.file_count == 0 || humno_render_create(&context->config, &plan, &render, errors);
    if (valid && render.file_count > 0) {
        string_list none;
        string_list_init(&none);
        valid = apply_targets(context, &render, &none, errors);
        string_list_free(&none);
    }
    if (valid) {
        fprintf(context->output, "applied %zu setting%s to %s\n", render.file_count, plural(render.file_count),
                context->config.home_directory);
        note_left_out(&render, " not applied", &plan.notes);
        print_notes(context->output, &plan.notes);
    }
    humno_render_destroy(&render);
    humno_render_plan_free(&plan);
    return valid;
}
