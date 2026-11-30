#include "checks.h"

#include "document.h"
#include "platform.h"
#include "probe.h"
#include "text.h"

#include <stdlib.h>
#include <string.h>

static const char *const PACKAGE_PREFIX = "package:";
static const char *const FLATPAK_PREFIX = "flatpak:";
static const char *const WINGET_PREFIX = "winget:";
static const char *const APP_PREFIX = "app:";
static const char *const FLATPAK_REMOTE = "flathub";

/** What one package manager reports as installed; `known` is false when it could not be asked. */
typedef struct manager_state {
    bool known;
    string_list explicit_names;
    string_list installed;
    string_list group_names;
    string_list group_members;
} manager_state;

typedef struct machine_packages {
    manager_state pacman;
    manager_state flatpak;
    manager_state winget;
} machine_packages;

/** The packages a catalog app's recipe for this OS installs, by manager. */
typedef struct app_recipe {
    string_list packages;
    string_list aur;
    string_list flatpak;
    string_list winget;
} app_recipe;

static void manager_init(manager_state *state) {
    memset(state, 0, sizeof *state);
    string_list_init(&state->explicit_names);
    string_list_init(&state->installed);
    string_list_init(&state->group_names);
    string_list_init(&state->group_members);
}

static void manager_free(manager_state *state) {
    string_list_free(&state->explicit_names);
    string_list_free(&state->installed);
    string_list_free(&state->group_names);
    string_list_free(&state->group_members);
}

static void machine_init(machine_packages *machine) {
    manager_init(&machine->pacman);
    manager_init(&machine->flatpak);
    manager_init(&machine->winget);
}

static void machine_free(machine_packages *machine) {
    manager_free(&machine->pacman);
    manager_free(&machine->flatpak);
    manager_free(&machine->winget);
}

static void recipe_init(app_recipe *recipe) {
    string_list_init(&recipe->packages);
    string_list_init(&recipe->aur);
    string_list_init(&recipe->flatpak);
    string_list_init(&recipe->winget);
}

static void recipe_free(app_recipe *recipe) {
    string_list_free(&recipe->packages);
    string_list_free(&recipe->aur);
    string_list_free(&recipe->flatpak);
    string_list_free(&recipe->winget);
}

static bool starts_with(const char *text, const char *prefix) {
    return strncmp(text, prefix, strlen(prefix)) == 0;
}

/** Runs a probe and splits its lines; false with a note when the program is missing or fails. */
static bool probe_lines(humno_context *context, humno_report *report, const char *const *arguments,
                        string_list *lines) {
    char *output = NULL;
    int status = humno_probe_run(context, arguments, &output);
    char *line = command_line_text(arguments);
    bool usable = status == 0;
    if (humno_probe_is_missing(status)) {
        humno_report_note(report, "packages: %s is not installed", arguments[0]);
    } else if (status != 0) {
        humno_report_note(report, "packages: %s exited with %d", line, status);
    } else {
        humno_probe_lines(output, lines);
    }
    free(line);
    free(output);
    return usable;
}

static void read_groups(humno_context *context, manager_state *pacman) {
    const char *const arguments[] = { "pacman", "-Qg", NULL };
    char *output = NULL;
    int status = humno_probe_run(context, arguments, &output);
    string_list lines;
    string_list_init(&lines);
    if (status == 0) {
        humno_probe_lines(output, &lines);
    }
    for (size_t index = 0; index < lines.count; index++) {
        string_list words;
        string_list_init(&words);
        humno_probe_words(lines.items[index], &words);
        if (words.count == 2) {
            string_list_add(&pacman->group_names, words.items[0]);
            string_list_add(&pacman->group_members, words.items[1]);
        }
        string_list_free(&words);
    }
    string_list_free(&lines);
    free(output);
}

static void read_pacman(humno_context *context, humno_report *report, manager_state *pacman) {
    const char *const explicit_arguments[] = { "pacman", "-Qqe", NULL };
    const char *const installed_arguments[] = { "pacman", "-Qq", NULL };
    if (!probe_lines(context, report, explicit_arguments, &pacman->explicit_names) ||
        !probe_lines(context, report, installed_arguments, &pacman->installed)) {
        return;
    }
    read_groups(context, pacman);
    pacman->known = true;
}

static void read_flatpak(humno_context *context, humno_report *report, manager_state *flatpak) {
    const char *const arguments[] = { "flatpak", "list", "--app", "--columns=application", NULL };
    if (probe_lines(context, report, arguments, &flatpak->installed)) {
        for (size_t index = 0; index < flatpak->installed.count; index++) {
            string_list_add(&flatpak->explicit_names, flatpak->installed.items[index]);
        }
        flatpak->known = true;
    }
}

static bool read_winget_export(const char *path, manager_state *winget, error_list *errors) {
    char *text = NULL;
    document_node *root = NULL;
    if (file_read_all(path, &text, errors)) {
        root = document_parse_json(document_skip_byte_order_mark(text), path, errors);
        free(text);
    }
    const document_node *sources = root == NULL ? NULL : document_get(root, "Sources");
    bool valid = sources != NULL && sources->kind == DOCUMENT_ARRAY;
    for (size_t source = 0; valid && source < sources->child_count; source++) {
        const document_node *packages = document_get(sources->children[source], "Packages");
        for (size_t index = 0; packages != NULL && index < packages->child_count; index++) {
            const document_node *identifier = document_get(packages->children[index], "PackageIdentifier");
            if (identifier != NULL && identifier->kind == DOCUMENT_STRING) {
                string_list_add_unique(&winget->installed, identifier->string_value);
                string_list_add_unique(&winget->explicit_names, identifier->string_value);
            }
        }
    }
    document_free(root);
    return valid;
}

/** @implNote winget export exits non-zero when some installed package has no source, yet still writes the file. */
static void read_winget(humno_context *context, humno_report *report, manager_state *winget) {
    error_list errors;
    error_list_init(&errors);
    char *path = platform_temporary_path(&errors);
    if (path == NULL) {
        humno_report_note(report, "packages: no temporary file for winget export");
        error_list_free(&errors);
        return;
    }
    const char *const arguments[] = { "winget", "export", "-o", path, "--accept-source-agreements",
                                      "--disable-interactivity", NULL };
    char *output = NULL;
    int status = humno_probe_run(context, arguments, &output);
    if (humno_probe_is_missing(status)) {
        humno_report_note(report, "packages: winget is not installed");
    } else if (read_winget_export(path, winget, &errors)) {
        winget->known = true;
    } else {
        humno_report_note(report, "packages: winget export wrote nothing readable (exit %d)", status);
    }
    remove(path);
    free(path);
    free(output);
    error_list_free(&errors);
}

static void add_group_members(const manager_state *pacman, const char *name, string_list *names) {
    for (size_t index = 0; index < pacman->group_names.count; index++) {
        if (strcmp(pacman->group_names.items[index], name) == 0) {
            string_list_add_unique(names, pacman->group_members.items[index]);
        }
    }
}

static void expected_pacman_names(const humno_expected *expected, const manager_state *pacman, string_list *names) {
    const string_list *lists[] = { &expected->packages, &expected->aur };
    for (size_t list = 0; list < COUNT_OF(lists); list++) {
        for (size_t index = 0; index < lists[list]->count; index++) {
            string_list_add_unique(names, lists[list]->items[index]);
            add_group_members(pacman, lists[list]->items[index], names);
        }
    }
}

static char *app_detail(humno_context *context, const char *manager, const char *name) {
    const catalog_entry *app = humno_expected_app_of_package(&context->available, &context->expected, manager, name);
    return app == NULL ? NULL : text_format("the catalog app %s installs it", app->id);
}

static void report_extras(humno_context *context, humno_report *report, const manager_state *state,
                          const string_list *expected, const char *manager, const char *prefix) {
    for (size_t index = 0; index < state->explicit_names.count; index++) {
        const char *name = state->explicit_names.items[index];
        bool is_expected = strcmp(manager, "winget") == 0 ? humno_probe_contains_ignoring_case(expected, name)
                                                          : string_list_contains(expected, name);
        if (is_expected) {
            continue;
        }
        char *thing = text_format("%s%s", prefix, name);
        char *detail = app_detail(context, manager, name);
        humno_report_add(report, HUMNO_STATE_EXTRA, thing, detail);
        free(detail);
        free(thing);
    }
}

static bool read_recipe(const humno_context *context, const char *app_id, app_recipe *recipe) {
    const catalog_entry *app = catalog_find(&context->available.apps, app_id);
    const char *recipe_name = context->config.os == HUMNO_OS_WINDOWS ? "windows" : context->expected.distro;
    const document_node *node = app == NULL || recipe_name == NULL ? NULL : catalog_app_recipe(app, recipe_name);
    if (node == NULL) {
        return false;
    }
    error_list ignored;
    error_list_init(&ignored);
    document_string_list(node, "packages", &recipe->packages, &ignored);
    document_string_list(node, "aur", &recipe->aur, &ignored);
    document_string_list(node, "flatpak", &recipe->flatpak, &ignored);
    document_string_list(node, "winget", &recipe->winget, &ignored);
    error_list_free(&ignored);
    return true;
}

typedef enum installed_test {
    INSTALLED_BY_PACMAN,
    INSTALLED_EXACTLY,
    INSTALLED_IGNORING_CASE
} installed_test;

static bool has_installed(const manager_state *state, const char *name, installed_test test) {
    if (test == INSTALLED_IGNORING_CASE) {
        return humno_probe_contains_ignoring_case(&state->installed, name);
    }
    return string_list_contains(&state->installed, name) ||
           (test == INSTALLED_BY_PACMAN && string_list_contains(&state->group_names, name));
}

/** How many of the names the manager has installed, or -1 when the manager could not be asked. */
static int count_installed(const manager_state *state, const string_list *names, installed_test test) {
    if (names->count > 0 && !state->known) {
        return -1;
    }
    int found = 0;
    for (size_t index = 0; index < names->count; index++) {
        found += has_installed(state, names->items[index], test) ? 1 : 0;
    }
    return found;
}

static void add_all(string_list *target, const string_list *source) {
    for (size_t index = 0; index < source->count; index++) {
        string_list_add_unique(target, source->items[index]);
    }
}

static void recipe_names(const app_recipe *recipe, string_list *names) {
    add_all(names, &recipe->packages);
    add_all(names, &recipe->aur);
    add_all(names, &recipe->flatpak);
    add_all(names, &recipe->winget);
}

/** True when the recipe names something and the machine has none of it; false too when that cannot be told. */
static bool recipe_is_missing(const machine_packages *machine, const app_recipe *recipe) {
    string_list pacman_names;
    string_list_init(&pacman_names);
    add_all(&pacman_names, &recipe->packages);
    add_all(&pacman_names, &recipe->aur);
    int counts[] = { count_installed(&machine->pacman, &pacman_names, INSTALLED_BY_PACMAN),
                     count_installed(&machine->flatpak, &recipe->flatpak, INSTALLED_EXACTLY),
                     count_installed(&machine->winget, &recipe->winget, INSTALLED_IGNORING_CASE) };
    bool missing = pacman_names.count + recipe->flatpak.count + recipe->winget.count > 0;
    string_list_free(&pacman_names);
    for (size_t index = 0; index < COUNT_OF(counts); index++) {
        missing = missing && counts[index] == 0;
    }
    return missing;
}

static void report_missing_apps(humno_context *context, humno_report *report, const machine_packages *machine) {
    for (size_t index = 0; index < context->expected.apps.count; index++) {
        const char *app_id = context->expected.apps.items[index];
        app_recipe recipe;
        recipe_init(&recipe);
        if (read_recipe(context, app_id, &recipe) && recipe_is_missing(machine, &recipe)) {
            string_list names;
            string_list_init(&names);
            recipe_names(&recipe, &names);
            char *joined = string_list_join(&names, ", ");
            char *detail = text_format("none installed: %s", joined);
            char *thing = text_format("%s%s", APP_PREFIX, app_id);
            humno_report_add(report, HUMNO_STATE_MISSING, thing, detail);
            free(thing);
            free(detail);
            free(joined);
            string_list_free(&names);
        }
        recipe_free(&recipe);
    }
}

static void check_linux(humno_context *context, humno_report *report, machine_packages *machine) {
    read_pacman(context, report, &machine->pacman);
    read_flatpak(context, report, &machine->flatpak);
    if (machine->pacman.known) {
        string_list expected;
        string_list_init(&expected);
        expected_pacman_names(&context->expected, &machine->pacman, &expected);
        report_extras(context, report, &machine->pacman, &expected, "pacman", PACKAGE_PREFIX);
        string_list_free(&expected);
    }
    if (machine->flatpak.known) {
        report_extras(context, report, &machine->flatpak, &context->expected.flatpak, "flatpak", FLATPAK_PREFIX);
    }
}

static void check_windows(humno_context *context, humno_report *report, machine_packages *machine) {
    read_winget(context, report, &machine->winget);
    if (machine->winget.known) {
        report_extras(context, report, &machine->winget, &context->expected.winget, "winget", WINGET_PREFIX);
    }
}

bool humno_packages_check(humno_context *context, humno_report *report, error_list *errors) {
    (void)errors;
    machine_packages machine;
    machine_init(&machine);
    if (context->config.os == HUMNO_OS_LINUX) {
        check_linux(context, report, &machine);
    } else if (context->config.os == HUMNO_OS_WINDOWS) {
        check_windows(context, report, &machine);
    }
    report_missing_apps(context, report, &machine);
    machine_free(&machine);
    return true;
}

static void keep_app(humno_context *context, const char *app_id) {
    if (!humno_probe_list_remove(&context->overlay.apps_remove, app_id)) {
        string_list_add_unique(&context->overlay.apps_add, app_id);
    }
}

static void forget_app(humno_context *context, const char *app_id) {
    if (!humno_probe_list_remove(&context->overlay.apps_add, app_id)) {
        string_list_add_unique(&context->overlay.apps_remove, app_id);
    }
}

static void keep_package(humno_context *context, const char *manager, const char *name, string_list *overlay_list) {
    const catalog_entry *app = humno_expected_app_of_package(&context->available, &context->expected, manager, name);
    if (app != NULL) {
        keep_app(context, app->id);
    } else {
        string_list_add_unique(overlay_list, name);
    }
}

bool humno_packages_keep(humno_context *context, const humno_item *item, error_list *errors) {
    const char *thing = item->thing;
    humno_overlay *overlay = &context->overlay;
    if (starts_with(thing, APP_PREFIX)) {
        forget_app(context, thing + strlen(APP_PREFIX));
    } else if (starts_with(thing, PACKAGE_PREFIX)) {
        keep_package(context, "pacman", thing + strlen(PACKAGE_PREFIX), &overlay->pacman);
    } else if (starts_with(thing, FLATPAK_PREFIX)) {
        keep_package(context, "flatpak", thing + strlen(FLATPAK_PREFIX), &overlay->flatpak);
    } else if (starts_with(thing, WINGET_PREFIX)) {
        keep_package(context, "winget", thing + strlen(WINGET_PREFIX), &overlay->winget);
    } else {
        error_push(errors, NULL, 0, "keep %s: not a package", thing);
        return false;
    }
    context->overlay_changed = true;
    return true;
}

static bool uninstall(humno_context *context, const char *thing, error_list *errors) {
    if (starts_with(thing, PACKAGE_PREFIX)) {
        const char *const arguments[] = { "pacman", "-Rns", "--noconfirm", thing + strlen(PACKAGE_PREFIX), NULL };
        return humno_probe_change(context, arguments, true, errors);
    }
    if (starts_with(thing, FLATPAK_PREFIX)) {
        const char *const arguments[] = { "flatpak", "uninstall", "--noninteractive", thing + strlen(FLATPAK_PREFIX),
                                          NULL };
        return humno_probe_change(context, arguments, false, errors);
    }
    const char *const arguments[] = { "winget", "uninstall", "--id", thing + strlen(WINGET_PREFIX), "--exact",
                                      "--silent", "--disable-interactivity", NULL };
    return humno_probe_change(context, arguments, true, errors);
}

/** Runs the command once with every name appended after the fixed arguments; nothing to do is success. */
static bool install_all(humno_context *context, const char *const *fixed, size_t fixed_count,
                        const string_list *names, bool privileged, error_list *errors) {
    if (names->count == 0) {
        return true;
    }
    const char **arguments = memory_allocate((fixed_count + names->count + 1) * sizeof *arguments);
    memcpy(arguments, fixed, fixed_count * sizeof *arguments);
    for (size_t index = 0; index < names->count; index++) {
        arguments[fixed_count + index] = names->items[index];
    }
    arguments[fixed_count + names->count] = NULL;
    bool installed = humno_probe_change(context, arguments, privileged, errors);
    free(arguments);
    return installed;
}

static bool install_winget(humno_context *context, const string_list *identifiers, error_list *errors) {
    bool installed = true;
    for (size_t index = 0; installed && index < identifiers->count; index++) {
        const char *const arguments[] = { "winget", "install", "--id", identifiers->items[index], "--exact",
                                          "--silent", "--accept-package-agreements", "--accept-source-agreements",
                                          NULL };
        installed = humno_probe_change(context, arguments, true, errors);
    }
    return installed;
}

static void refuse_aur(const humno_context *context, const char *app_id, const string_list *aur,
                       error_list *errors) {
    char *joined = string_list_join(aur, " ");
    const char *helper = context->expected.aur_helper == NULL ? "an AUR helper" : context->expected.aur_helper;
    error_push(errors, NULL, 0,
               "drop app:%s: %s come%s from the AUR, which humno-setup does not install as root; install %s "
               "with %s as your user",
               app_id, joined, aur->count == 1 ? "s" : "", aur->count == 1 ? "it" : "them", helper);
    free(joined);
}

static bool install_app(humno_context *context, const char *app_id, error_list *errors) {
    app_recipe recipe;
    recipe_init(&recipe);
    bool installed = read_recipe(context, app_id, &recipe);
    if (!installed) {
        error_push(errors, NULL, 0, "drop app:%s: the catalog has no recipe for this system", app_id);
    } else if (recipe.aur.count > 0) {
        refuse_aur(context, app_id, &recipe.aur, errors);
        installed = false;
    } else {
        const char *const pacman[] = { "pacman", "-S", "--needed", "--noconfirm" };
        const char *const flatpak[] = { "flatpak", "install", "--noninteractive", FLATPAK_REMOTE };
        installed = install_all(context, pacman, COUNT_OF(pacman), &recipe.packages, true, errors) &&
                    install_all(context, flatpak, COUNT_OF(flatpak), &recipe.flatpak, false, errors) &&
                    install_winget(context, &recipe.winget, errors);
    }
    recipe_free(&recipe);
    return installed;
}

bool humno_packages_drop(humno_context *context, const humno_item *item, error_list *errors) {
    if (starts_with(item->thing, APP_PREFIX)) {
        return install_app(context, item->thing + strlen(APP_PREFIX), errors);
    }
    return uninstall(context, item->thing, errors);
}
