/** @implNote opendir and lstat are POSIX, hidden by a strict -std=c17 unless asked for. */
#define _XOPEN_SOURCE 700

#include "render.h"

#include "catalog_files.h"
#include "file_tree.h"
#include "links.h"
#include "platform.h"
#include "text.h"
#include "toml_text.h"

#include <ctype.h>
#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>


static const char *const ENCRYPTED_SUFFIX = ".age";
static const char *const TEMPLATE_SUFFIX = ".tmpl";
static const char *const IDENTITY_MARK = "AGE-SECRET-KEY";

static void append(char **text, const char *addition) {
    char *longer = text_format("%s%s", *text, addition);
    free(*text);
    *text = longer;
}

static char *source_component(const char *name) {
    return name[0] == '.' ? text_format("dot_%s", name + 1) : text_format("literal_%s", name);
}

static char *source_file_name(const char *name, bool encrypted, bool owner_only, bool template_file) {
    char *escaped = source_component(name);
    char *file_name = encrypted ? text_format("encrypted_%s%s.literal.age", owner_only ? "private_" : "", escaped)
                                : text_format("%s.literal%s", escaped, template_file ? TEMPLATE_SUFFIX : "");
    free(escaped);
    return file_name;
}

char *humno_render_source_name(const char *target, bool encrypted, bool owner_only, bool template_file) {
    char *name = text_duplicate("");
    const char *start = target;
    const char *separator = NULL;
    while ((separator = strchr(start, '/')) != NULL) {
        char *component = text_format("%.*s", (int)(separator - start), start);
        char *escaped = source_component(component);
        append(&name, escaped);
        append(&name, "/");
        free(escaped);
        free(component);
        start = separator + 1;
    }
    char *file_name = source_file_name(start, encrypted, owner_only, template_file);
    append(&name, file_name);
    free(file_name);
    return name;
}

static char *forward_slashes(const char *path) {
    char *copy = text_duplicate(path);
    for (char *character = copy; *character != '\0'; character++) {
        *character = *character == '\\' ? '/' : *character;
    }
    size_t length = strlen(copy);
    while (length > 1 && copy[length - 1] == '/') {
        copy[--length] = '\0';
    }
    return copy;
}

static bool lists_any(const document_node *recipe, const char *key) {
    const document_node *list = document_get(recipe, key);
    return list != NULL && list->kind == DOCUMENT_ARRAY && list->child_count > 0;
}

static bool installs_only_as_flatpak(const catalog_entry *app, const char *distro) {
    const document_node *recipe = distro == NULL ? NULL : catalog_app_recipe(app, distro);
    return recipe != NULL && lists_any(recipe, "flatpak") && !lists_any(recipe, "packages") &&
           !lists_any(recipe, "aur");
}

static const char *location_key(const humno_config *config, const humno_expected *expected, const catalog_entry *app) {
    if (config->os == HUMNO_OS_WINDOWS) {
        return "windows";
    }
    if (config->os == HUMNO_OS_MACOS) {
        return "macos";
    }
    return installs_only_as_flatpak(app, expected->distro) ? "flatpak" : "linux";
}

static char *expand_variable(const char *location, char **problem) {
    const char *end = strchr(location + 1, '%');
    if (end == NULL) {
        *problem = text_format("its location '%s' names no variable", location);
        return NULL;
    }
    char *name = text_format("%.*s", (int)(end - location - 1), location + 1);
    const char *value = getenv(name);
    char *expanded = NULL;
    if (value == NULL || value[0] == '\0') {
        *problem = text_format("%%%s%% is not set", name);
    } else {
        expanded = text_format("%s%s", value, end + 1);
    }
    free(name);
    return expanded;
}

static char *expand_location(const humno_config *config, const char *location, char **problem) {
    if (location[0] == '~') {
        return text_format("%s%s", config->home_directory, location + 1);
    }
    if (location[0] == '%') {
        return expand_variable(location, problem);
    }
    return text_duplicate(location);
}

static bool characters_match(char left, char right, bool ignore_case) {
    return ignore_case ? tolower((unsigned char)left) == tolower((unsigned char)right) : left == right;
}

/** The part of the path below the folder ("" for the folder itself), or NULL when it is not inside. */
static const char *below(const char *path, const char *folder, bool ignore_case) {
    size_t length = strlen(folder);
    for (size_t index = 0; index < length; index++) {
        if (path[index] == '\0' || !characters_match(path[index], folder[index], ignore_case)) {
            return NULL;
        }
    }
    if (path[length] == '\0') {
        return path + length;
    }
    return path[length] == '/' ? path + length + 1 : NULL;
}

/** @implNote Windows compares without case, as its file systems do. */
static const char *relative_to_home(const humno_config *config, const char *home, const char *path) {
    return below(path, home, config->os == HUMNO_OS_WINDOWS);
}

static const document_node *location_node(const humno_config *config, const humno_expected *expected,
                                          const catalog_entry *app) {
    const document_node *location =
        document_get(document_get(app->node, "locations"), location_key(config, expected, app));
    return location != NULL && location->kind == DOCUMENT_STRING ? location : NULL;
}

char *humno_render_location(const humno_config *config, const humno_expected *expected, const catalog_entry *app,
                            char **problem) {
    *problem = NULL;
    const document_node *location = location_node(config, expected, app);
    char *expanded = location == NULL ? NULL : expand_location(config, location->string_value, problem);
    if (expanded == NULL) {
        return NULL;
    }
    char *normal = forward_slashes(expanded);
    char *home = forward_slashes(config->home_directory);
    free(expanded);
    if (relative_to_home(config, home, normal) == NULL) {
        *problem = text_format("its location %s is not inside the home folder %s", normal, home);
        free(normal);
        normal = NULL;
    }
    free(home);
    return normal;
}

bool humno_render_is_removed(const humno_overlay *overlay, const char *app, const char *path) {
    char *store_path = text_format("%s/%s", app, path);
    bool removed = false;
    for (size_t index = 0; !removed && index < overlay->settings_remove.count; index++) {
        const char *entry = overlay->settings_remove.items[index];
        size_t length = strlen(entry);
        bool is_folder = length > 0 && entry[length - 1] == '/';
        removed = is_folder ? strncmp(store_path, entry, length) == 0 : strcmp(store_path, entry) == 0;
    }
    free(store_path);
    return removed;
}

static void collect_apps(const humno_context *context, string_list *apps) {
    for (size_t index = 0; index < context->expected.apps.count; index++) {
        string_list_add_unique(apps, context->expected.apps.items[index]);
    }
    const string_list *added = &context->overlay.settings_add;
    for (size_t index = 0; index < added->count; index++) {
        const char *separator = strchr(added->items[index], '/');
        if (separator != NULL) {
            char *app = text_format("%.*s", (int)(separator - added->items[index]), added->items[index]);
            string_list_add_unique(apps, app);
            free(app);
        }
    }
    string_list_sort(apps);
}

static document_node *settings_array(document_node *files) {
    document_node *settings = document_get_mutable(files, "settings");
    if (settings == NULL) {
        settings = document_new_array(NULL, 0);
        document_table_set(files, "settings", settings);
    }
    return settings;
}

document_node *humno_render_app_files(const catalog_entry *app, const humno_overlay *overlay) {
    const document_node *files = document_get(app->node, "files");
    document_node *merged = files != NULL ? document_clone(files) : document_new_table(NULL, 0);
    size_t prefix_length = strlen(app->id);
    for (size_t index = 0; index < overlay->settings_add.count; index++) {
        const char *entry = overlay->settings_add.items[index];
        if (strncmp(entry, app->id, prefix_length) == 0 && entry[prefix_length] == '/') {
            document_array_append(settings_array(merged), document_new_string(entry + prefix_length + 1, NULL, 0));
        }
    }
    return merged;
}

static humno_settings_app *add_plan_app(humno_settings_plan *plan) {
    plan->apps = memory_reallocate(plan->apps, (plan->app_count + 1) * sizeof *plan->apps);
    humno_settings_app *app = &plan->apps[plan->app_count++];
    memset(app, 0, sizeof *app);
    return app;
}

static humno_setting_file *add_plan_file(humno_settings_plan *plan) {
    plan->files = memory_reallocate(plan->files, (plan->file_count + 1) * sizeof *plan->files);
    humno_setting_file *file = &plan->files[plan->file_count++];
    memset(file, 0, sizeof *file);
    return file;
}

typedef struct stored_shape {
    bool sealed;
    bool template_file;
} stored_shape;

static void fill_file(const humno_context *context, const humno_settings_app *app, const char *path,
                      const char *store_path, bool encrypted, bool template_file, humno_setting_file *file) {
    file->app = text_duplicate(app->id);
    file->path = text_duplicate(path);
    file->store_path = text_duplicate(store_path);
    file->target = app->relative_location[0] == '\0' ? text_duplicate(path)
                                                      : text_format("%s/%s", app->relative_location, path);
    char *home = forward_slashes(context->config.home_directory);
    file->live_path = text_format("%s/%s", home, file->target);
    free(home);
    file->encrypted = encrypted;
    file->template_file = template_file;
}

static bool check_stored_shape(const char *store_path, stored_shape shape, bool encrypted, error_list *errors) {
    if (shape.template_file && encrypted) {
        error_push(errors, store_path, 0, "is a template, but the setting is encrypted: a secret is not templated");
        return false;
    }
    bool sealed = shape.sealed;
    if (sealed == encrypted) {
        return true;
    }
    if (encrypted) {
        error_push(errors, store_path, 0, "is stored as plain text, but the setting is encrypted: store it as %s.age",
                   store_path);
    } else {
        error_push(errors, store_path, 0, "is age ciphertext, but the setting is not encrypted: store it without .age");
    }
    return false;
}

static bool is_placeholder(const char *stored) {
    const char *slash = strrchr(stored, '/');
    return strcmp(slash == NULL ? stored : slash + 1, ".gitkeep") == 0;
}

static bool add_stored_file(const humno_context *context, humno_settings_plan *plan, size_t app_index,
                            const char *directory, const char *stored, size_t *not_settings, error_list *errors) {
    stored_shape shape = { text_ends_with(stored, ENCRYPTED_SUFFIX), false };
    shape.template_file = !shape.sealed && text_ends_with(stored, TEMPLATE_SUFFIX);
    const char *suffix = shape.sealed ? ENCRYPTED_SUFFIX : shape.template_file ? TEMPLATE_SUFFIX : NULL;
    char *path = suffix != NULL ? text_without_suffix(stored, suffix) : text_duplicate(stored);
    char *store_path = path_join(directory, stored);
    catalog_file_match match = catalog_files_classify(plan->apps[app_index].files, path);
    bool valid = true;
    if (match.file_class != CATALOG_FILE_SETTINGS) {
        (*not_settings)++;
    } else if (!check_stored_shape(store_path, shape, match.encrypted, errors)) {
        valid = false;
    } else if (!humno_render_is_removed(&context->overlay, plan->apps[app_index].id, path)) {
        fill_file(context, &plan->apps[app_index], path, store_path, match.encrypted, shape.template_file,
                  add_plan_file(plan));
    }
    catalog_files_match_free(&match);
    free(store_path);
    free(path);
    return valid;
}

static void note_not_settings(humno_settings_plan *plan, const char *app, size_t count) {
    char *note = text_format("%zu stored file(s) of %s are no setting on this device (neither in the catalog's "
                             "settings nor in this overlay's settings.add)",
                             count, app);
    string_list_add(&plan->notes, note);
    free(note);
}

static bool add_stored_files(const humno_context *context, humno_settings_plan *plan, size_t app_index,
                             error_list *errors) {
    char *store = humno_config_store_directory(&context->config);
    char *directory = path_join(store, plan->apps[app_index].id);
    free(store);
    string_list stored;
    string_list_init(&stored);
    bool valid = !platform_is_directory(directory) || humno_render_walk(directory, &stored, errors);
    size_t not_settings = 0;
    for (size_t index = 0; index < stored.count; index++) {
        if (!is_placeholder(stored.items[index])) {
            valid = add_stored_file(context, plan, app_index, directory, stored.items[index], &not_settings, errors) &&
                    valid;
        }
    }
    if (not_settings > 0) {
        note_not_settings(plan, plan->apps[app_index].id, not_settings);
    }
    string_list_free(&stored);
    free(directory);
    return valid;
}

static void note_unusable(humno_settings_plan *plan, const char *app, const char *problem) {
    char *note = text_format("%s: %s", app, problem);
    string_list_add(&plan->notes, note);
    free(note);
}

static bool refuse_unknown_app(const humno_context *context, const char *id, error_list *errors) {
    char *overlay_path = humno_config_overlay_path(&context->config);
    error_push(errors, overlay_path, 0, "settings.add: unknown app '%s'", id);
    free(overlay_path);
    return false;
}

static bool add_app(const humno_context *context, const char *id, humno_settings_plan *plan, error_list *errors) {
    const catalog_entry *entry = catalog_find(&context->available.apps, id);
    if (entry == NULL) {
        return refuse_unknown_app(context, id, errors);
    }
    char *problem = NULL;
    char *location = humno_render_location(&context->config, &context->expected, entry, &problem);
    if (location == NULL) {
        if (problem != NULL) {
            note_unusable(plan, id, problem);
        }
        free(problem);
        return true;
    }
    char *home = forward_slashes(context->config.home_directory);
    humno_settings_app *app = add_plan_app(plan);
    app->id = text_duplicate(id);
    app->location = location;
    app->relative_location = text_duplicate(relative_to_home(&context->config, home, location));
    app->files = humno_render_app_files(entry, &context->overlay);
    free(home);
    return add_stored_files(context, plan, plan->app_count - 1, errors);
}

bool humno_render_plan(const humno_context *context, humno_settings_plan *plan, error_list *errors) {
    memset(plan, 0, sizeof *plan);
    string_list_init(&plan->notes);
    string_list apps;
    string_list_init(&apps);
    collect_apps(context, &apps);
    bool valid = true;
    for (size_t index = 0; index < apps.count; index++) {
        valid = add_app(context, apps.items[index], plan, errors) && valid;
    }
    string_list_free(&apps);
    return valid;
}

static void free_file(humno_setting_file *file) {
    free(file->app);
    free(file->path);
    free(file->store_path);
    free(file->target);
    free(file->live_path);
}

void humno_render_plan_free(humno_settings_plan *plan) {
    for (size_t index = 0; index < plan->app_count; index++) {
        free(plan->apps[index].id);
        free(plan->apps[index].location);
        free(plan->apps[index].relative_location);
        document_free(plan->apps[index].files);
    }
    for (size_t index = 0; index < plan->file_count; index++) {
        free_file(&plan->files[index]);
    }
    free(plan->apps);
    free(plan->files);
    string_list_free(&plan->notes);
    memset(plan, 0, sizeof *plan);
}

bool humno_render_plan_stores(const humno_settings_plan *plan, const char *app, const char *path) {
    for (size_t index = 0; index < plan->file_count; index++) {
        if (strcmp(plan->files[index].app, app) == 0 && strcmp(plan->files[index].path, path) == 0) {
            return true;
        }
    }
    return false;
}

static char *quoted_list(const string_list *values) {
    char *text = text_duplicate("[");
    for (size_t index = 0; index < values->count; index++) {
        char *quoted = humno_toml_text_quote(values->items[index]);
        append(&text, index == 0 ? "" : ", ");
        append(&text, quoted);
        free(quoted);
    }
    append(&text, "]");
    return text;
}

static void append_setting(char **text, const char *key, const char *value) {
    char *line = text_format("%s = %s\n", key, value);
    append(text, line);
    free(line);
}

char *humno_render_chezmoi_config(const char *identity_path, const string_list *recipients) {
    char *text = text_duplicate("encryption = \"age\"\nuseBuiltinAge = \"true\"\n\n[age]\n");
    if (identity_path != NULL) {
        char *quoted = humno_toml_text_quote(identity_path);
        append_setting(&text, "identity", quoted);
        free(quoted);
    }
    char *list = quoted_list(recipients);
    append_setting(&text, "recipients", list);
    free(list);
    return text;
}

static bool write_config(const humno_config *config, humno_render *render, error_list *errors) {
    string_list recipients;
    string_list_init(&recipients);
    char *overlays = humno_config_overlays_directory(config);
    bool valid = humno_overlay_recipients(overlays, &recipients, errors);
    free(overlays);
    char *key_path = humno_config_key_path(config);
    render->has_identity = platform_is_file(key_path);
    char *text = humno_render_chezmoi_config(render->has_identity ? key_path : NULL, &recipients);
    valid = valid && file_write_text(render->config_path, text, errors);
    free(text);
    free(key_path);
    string_list_free(&recipients);
    return valid;
}

/**
 * @implNote chezmoi compares a private_ file's mode too, so a secret already on the machine readable by others would
 * stay modified after every keep; such a file keeps its mode, and only a secret chezmoi creates is written owner-only.
 */
static bool is_readable_by_others(const char *path) {
    struct stat information;
    return stat(path, &information) == 0 && (information.st_mode & 077) != 0;
}

static bool render_file(humno_render *render, const humno_setting_file *file, error_list *errors) {
    if (file->encrypted && !render->has_identity) {
        render->encrypted_left_out++;
        return true;
    }
    bool owner_only = file->encrypted && !is_readable_by_others(file->live_path);
    char *name = humno_render_source_name(file->target, file->encrypted, owner_only, file->template_file);
    char *path = path_join(render->source, name);
    bool written = humno_render_make_parent(path, errors) && file_copy(file->store_path, path, errors);
    free(path);
    free(name);
    if (written) {
        render->files = memory_reallocate(render->files, (render->file_count + 1) * sizeof *render->files);
        render->files[render->file_count++] = file;
    }
    return written;
}

bool humno_render_create(const humno_config *config, const humno_settings_plan *plan, humno_render *render,
                         error_list *errors) {
    memset(render, 0, sizeof *render);
    render->directory = humno_render_temporary_directory(errors);
    if (render->directory == NULL) {
        return false;
    }
    render->source = path_join(render->directory, "source");
    render->config_path = path_join(render->directory, "chezmoi.toml");
    render->cache = path_join(render->directory, "cache");
    render->state_path = path_join(render->directory, "state.boltdb");
    bool valid = platform_make_directory(render->source, errors) && write_config(config, render, errors);
    for (size_t index = 0; valid && plan != NULL && index < plan->file_count; index++) {
        valid = render_file(render, &plan->files[index], errors);
    }
    return valid;
}

void humno_render_destroy(humno_render *render) {
    if (render->directory != NULL) {
        humno_render_remove_tree(render->directory);
    }
    free(render->directory);
    free(render->source);
    free(render->config_path);
    free(render->cache);
    free(render->state_path);
    free(render->files);
    memset(render, 0, sizeof *render);
}

const humno_setting_file *humno_render_find(const humno_render *render, const char *target) {
    for (size_t index = 0; index < render->file_count; index++) {
        if (strcmp(render->files[index]->target, target) == 0) {
            return render->files[index];
        }
    }
    return NULL;
}

/** @implNote Failure output is shown to the user, so a line that could be an identity never is. */
static char *without_identity_lines(const char *output) {
    char *kept = text_duplicate("");
    const char *line = output;
    while (line != NULL && *line != '\0') {
        const char *end = strchr(line, '\n');
        size_t length = end == NULL ? strlen(line) : (size_t)(end - line);
        char *copy = text_format("%.*s", (int)length, line);
        if (length > 0 && strstr(copy, IDENTITY_MARK) == NULL) {
            append(&kept, kept[0] == '\0' ? "" : "; ");
            append(&kept, copy);
        }
        free(copy);
        line = end == NULL ? NULL : end + 1;
    }
    return kept;
}

static const char **chezmoi_arguments(const humno_config *config, const humno_render *render, const char *state_path,
                                      const char *destination, const char *const *command) {
    size_t command_count = 0;
    while (command[command_count] != NULL) {
        command_count++;
    }
    const char *flags[] = { "--config",  render->config_path, "--source", render->source, "--destination",
                            destination, "--persistent-state",
                            state_path == NULL ? render->state_path : state_path, "--cache", render->cache, "--no-tty",
                            "--color=false" };
    const char **arguments = memory_allocate((command_count + COUNT_OF(flags) + 2) * sizeof *arguments);
    arguments[0] = config->chezmoi;
    memcpy(arguments + 1, command, command_count * sizeof *arguments);
    memcpy(arguments + 1 + command_count, flags, sizeof flags);
    arguments[1 + command_count + COUNT_OF(flags)] = NULL;
    return arguments;
}

bool humno_render_chezmoi(command_runner *runner, const humno_config *config, const humno_render *render,
                          const char *state_path, const char *const *command, char **output, error_list *errors) {
    char *destination = forward_slashes(config->home_directory);
    const char **arguments = chezmoi_arguments(config, render, state_path, destination, command);
    char *captured = NULL;
    int status = runner->capture(runner, arguments, &captured, errors);
    free(arguments);
    free(destination);
    if (status > 0) {
        char *shown = without_identity_lines(captured);
        error_push(errors, NULL, 0, "chezmoi %s failed with exit status %d: %s", command[0], status, shown);
        free(shown);
    }
    if (status == 0 && output != NULL) {
        *output = captured;
    } else {
        free(captured);
    }
    return status == 0;
}

static void parse_status_line(const char *line, size_t length, string_list *modified, string_list *absent) {
    while (length > 0 && (line[length - 1] == '\r' || line[length - 1] == ' ')) {
        length--;
    }
    if (length < 4 || line[2] != ' ' || strchr(" ADMR", line[0]) == NULL) {
        return;
    }
    char *target = text_format("%.*s", (int)(length - 3), line + 3);
    if (line[1] == 'M') {
        string_list_add(modified, target);
    } else if (line[1] == 'A') {
        string_list_add(absent, target);
    }
    free(target);
}

void humno_render_parse_status(const char *output, string_list *modified, string_list *absent) {
    const char *line = output;
    while (line != NULL && *line != '\0') {
        const char *end = strchr(line, '\n');
        parse_status_line(line, end == NULL ? strlen(line) : (size_t)(end - line), modified, absent);
        line = end == NULL ? NULL : end + 1;
    }
}

static bool is_dot_entry(const char *name) {
    return strcmp(name, ".") == 0 || strcmp(name, "..") == 0;
}

static bool walk_entry(const char *root, const char *relative, const char *name, string_list *paths,
                       error_list *errors);

static bool walk_into(const char *root, const char *relative, string_list *paths, error_list *errors) {
    char *directory = relative[0] == '\0' ? text_duplicate(root) : path_join(root, relative);
    DIR *handle = opendir(directory);
    if (handle == NULL) {
        error_push(errors, directory, 0, "cannot open the folder");
        free(directory);
        return false;
    }
    bool valid = true;
    struct dirent *entry = NULL;
    while (valid && (entry = readdir(handle)) != NULL) {
        valid = is_dot_entry(entry->d_name) || walk_entry(root, relative, entry->d_name, paths, errors);
    }
    closedir(handle);
    free(directory);
    return valid;
}

static bool walk_entry(const char *root, const char *relative, const char *name, string_list *paths,
                       error_list *errors) {
    char *child = relative[0] == '\0' ? text_duplicate(name) : text_format("%s/%s", relative, name);
    char *path = path_join(root, child);
    bool valid = true;
    if (platform_is_directory(path)) {
        valid = humno_links_is_link(path) || walk_into(root, child, paths, errors);
    } else if (platform_is_file(path)) {
        string_list_add(paths, child);
    }
    free(path);
    free(child);
    return valid;
}

bool humno_render_walk(const char *directory, string_list *paths, error_list *errors) {
    bool valid = walk_into(directory, "", paths, errors);
    string_list_sort(paths);
    return valid;
}

static void remove_children(const char *path) {
    DIR *handle = opendir(path);
    if (handle == NULL) {
        return;
    }
    struct dirent *entry = NULL;
    while ((entry = readdir(handle)) != NULL) {
        if (!is_dot_entry(entry->d_name)) {
            char *child = path_join(path, entry->d_name);
            humno_render_remove_tree(child);
            free(child);
        }
    }
    closedir(handle);
}

/** @implNote A linked folder is removed as a link (a junction on Windows needs rmdir), never by its contents. */
void humno_render_remove_tree(const char *path) {
    if (platform_is_directory(path) && !humno_links_is_link(path)) {
        remove_children(path);
        rmdir(path);
    } else if (remove(path) != 0 && humno_links_is_link(path)) {
        rmdir(path);
    }
}

char *humno_render_temporary_directory(error_list *errors) {
    char *path = platform_temporary_path(errors);
    if (path == NULL) {
        return NULL;
    }
    remove(path);
    if (!platform_make_directory(path, errors)) {
        free(path);
        return NULL;
    }
    return path;
}

bool humno_render_make_parent(const char *path, error_list *errors) {
    char *parent = forward_slashes(path);
    char *last = strrchr(parent, '/');
    bool made = true;
    if (last != NULL && last != parent) {
        *last = '\0';
        made = directory_make_all(parent, errors);
    }
    free(parent);
    return made;
}
