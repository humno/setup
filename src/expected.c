#include "expected.h"

#include "resolve.h"
#include "setup.h"
#include "text.h"

#include <stdlib.h>
#include <string.h>

static const char *const WINDOWS_RECIPE = "windows";
static const char *const FLATPAK_RECIPE_KEY = "flatpak";

void humno_expected_init(humno_expected *expected) {
    memset(expected, 0, sizeof *expected);
    string_list *lists[] = { &expected->apps, &expected->packages, &expected->aur, &expected->flatpak,
                             &expected->winget, &expected->services_system, &expected->services_user };
    for (size_t index = 0; index < COUNT_OF(lists); index++) {
        string_list_init(lists[index]);
    }
}

void humno_expected_free(humno_expected *expected) {
    free(expected->distro);
    free(expected->aur_helper);
    string_list *lists[] = { &expected->apps, &expected->packages, &expected->aur, &expected->flatpak,
                             &expected->winget, &expected->services_system, &expected->services_user };
    for (size_t index = 0; index < COUNT_OF(lists); index++) {
        string_list_free(lists[index]);
    }
    humno_expected_init(expected);
}

static void add_all(string_list *target, const string_list *values) {
    for (size_t index = 0; index < values->count; index++) {
        string_list_add_unique(target, values->items[index]);
    }
}

static bool array_contains(const document_node *array, const char *text) {
    for (size_t index = 0; index < array->child_count; index++) {
        const document_node *item = array->children[index];
        if (item->kind == DOCUMENT_STRING && strcmp(item->string_value, text) == 0) {
            return true;
        }
    }
    return false;
}

static void array_remove_all(document_node *array, const char *text) {
    for (size_t index = array->child_count; index > 0; index--) {
        const document_node *item = array->children[index - 1];
        if (item->kind == DOCUMENT_STRING && strcmp(item->string_value, text) == 0) {
            document_array_remove_at(array, index - 1);
        }
    }
}

static document_node *apps_array(document_node *merged) {
    document_node *apps = document_get_mutable(merged, "apps");
    if (apps == NULL) {
        apps = document_new_array(NULL, 0);
        document_table_set(merged, "apps", apps);
    }
    return apps;
}

static bool apply_app_changes(document_node *merged, const humno_overlay *overlay, error_list *errors) {
    document_node *apps = apps_array(merged);
    if (apps->kind != DOCUMENT_ARRAY) {
        document_error(errors, apps, "must be an array of app ids");
        return false;
    }
    for (size_t index = 0; index < overlay->apps_add.count; index++) {
        if (!array_contains(apps, overlay->apps_add.items[index])) {
            document_array_append(apps, document_new_string(overlay->apps_add.items[index], NULL, 0));
        }
    }
    for (size_t index = 0; index < overlay->apps_remove.count; index++) {
        array_remove_all(apps, overlay->apps_remove.items[index]);
    }
    return true;
}

static bool resolve_with_overlay(const humno_config *config, const catalog *available, const humno_overlay *overlay,
                                 resolved_setup *resolved, char **aur_helper, error_list *errors) {
    resolved_setup_init(resolved);
    setup loaded;
    if (!setup_load(config->data_directory, overlay->setup, &loaded, errors)) {
        return false;
    }
    bool valid = apply_app_changes(loaded.merged, overlay, errors) && setup_resolve(&loaded, available, resolved, errors);
    const document_node *helper = document_get(loaded.merged, "aur_helper");
    if (helper != NULL && helper->kind == DOCUMENT_STRING) {
        *aur_helper = text_duplicate(helper->string_value);
    }
    setup_free(&loaded);
    return valid;
}

static void take_apps(humno_expected *expected, const string_list *apps, const humno_overlay *overlay) {
    for (size_t index = 0; index < apps->count; index++) {
        if (!string_list_contains(&overlay->apps_remove, apps->items[index])) {
            string_list_add_unique(&expected->apps, apps->items[index]);
        }
    }
}

static void copy_linux(humno_expected *expected, const resolved_setup *resolved, const humno_overlay *overlay) {
    expected->distro = text_duplicate(resolved->distro);
    take_apps(expected, &resolved->apps, overlay);
    add_all(&expected->packages, &resolved->packages);
    add_all(&expected->aur, &resolved->aur);
    add_all(&expected->flatpak, &resolved->flatpak);
    add_all(&expected->services_system, &resolved->services);
    add_all(&expected->services_user, &resolved->user_services);
    add_all(&expected->packages, &overlay->pacman);
    add_all(&expected->flatpak, &overlay->flatpak);
    add_all(&expected->services_system, &overlay->services_system);
    add_all(&expected->services_user, &overlay->services_user);
}

static bool build_linux(const humno_config *config, const catalog *available, const humno_overlay *overlay,
                        humno_expected *expected, error_list *errors) {
    if (overlay->setup == NULL) {
        char *path = humno_config_overlay_path(config);
        error_push(errors, path, 0, "names no setup: on Linux the overlay's 'setup' says which setup and distro "
                                    "this device follows");
        free(path);
        return false;
    }
    resolved_setup resolved;
    bool valid = resolve_with_overlay(config, available, overlay, &resolved, &expected->aur_helper, errors);
    if (valid) {
        copy_linux(expected, &resolved, overlay);
    }
    resolved_setup_free(&resolved);
    return valid;
}

static bool require_known_apps(const humno_config *config, const catalog *available, const string_list *apps,
                               error_list *errors) {
    bool valid = true;
    for (size_t index = 0; index < apps->count; index++) {
        if (catalog_find(&available->apps, apps->items[index]) == NULL) {
            char *path = humno_config_overlay_path(config);
            error_push(errors, path, 0, "apps.add: unknown app '%s'", apps->items[index]);
            free(path);
            valid = false;
        }
    }
    return valid;
}

static bool candidate_apps(const humno_config *config, const catalog *available, const humno_overlay *overlay,
                           string_list *apps, error_list *errors) {
    if (!require_known_apps(config, available, &overlay->apps_add, errors)) {
        return false;
    }
    if (overlay->setup != NULL) {
        resolved_setup resolved;
        char *ignored_helper = NULL;
        bool valid = resolve_with_overlay(config, available, overlay, &resolved, &ignored_helper, errors);
        add_all(apps, &resolved.apps);
        free(ignored_helper);
        resolved_setup_free(&resolved);
        if (!valid) {
            return false;
        }
    }
    add_all(apps, &overlay->apps_add);
    return true;
}

static const document_node *windows_recipe(const catalog_entry *app) {
    return catalog_app_recipe(app, WINDOWS_RECIPE);
}

static bool add_winget_ids(humno_expected *expected, const document_node *recipe, error_list *errors) {
    return document_string_list(recipe, "winget", &expected->winget, errors);
}

static bool build_without_distro(const humno_config *config, const catalog *available, const humno_overlay *overlay,
                                 humno_expected *expected, error_list *errors) {
    string_list apps;
    string_list_init(&apps);
    bool valid = candidate_apps(config, available, overlay, &apps, errors);
    for (size_t index = 0; valid && index < apps.count; index++) {
        if (string_list_contains(&overlay->apps_remove, apps.items[index])) {
            continue;
        }
        const document_node *recipe = windows_recipe(catalog_find(&available->apps, apps.items[index]));
        if (config->os == HUMNO_OS_MACOS) {
            string_list_add_unique(&expected->apps, apps.items[index]);
        } else if (recipe != NULL) {
            string_list_add_unique(&expected->apps, apps.items[index]);
            valid = add_winget_ids(expected, recipe, errors) && valid;
        }
    }
    if (config->os == HUMNO_OS_WINDOWS) {
        add_all(&expected->winget, &overlay->winget);
    }
    string_list_free(&apps);
    return valid;
}

bool humno_expected_build(const humno_config *config, const catalog *available, const humno_overlay *overlay,
                          humno_expected *expected, error_list *errors) {
    humno_expected_init(expected);
    if (config->os == HUMNO_OS_LINUX) {
        return build_linux(config, available, overlay, expected, errors);
    }
    return build_without_distro(config, available, overlay, expected, errors);
}

static bool recipe_lists(const document_node *recipe, const char *key, const char *name) {
    const document_node *list = document_get(recipe, key);
    return list != NULL && list->kind == DOCUMENT_ARRAY && array_contains(list, name);
}

static bool installs_package(const catalog_entry *app, const humno_expected *expected, const char *manager,
                             const char *name) {
    if (strcmp(manager, "winget") == 0) {
        return recipe_lists(windows_recipe(app), "winget", name);
    }
    if (expected->distro == NULL) {
        return false;
    }
    const document_node *recipe = catalog_app_recipe(app, expected->distro);
    if (recipe == NULL) {
        return false;
    }
    if (strcmp(manager, "flatpak") == 0) {
        return recipe_lists(recipe, FLATPAK_RECIPE_KEY, name);
    }
    return strcmp(manager, "pacman") == 0 && (recipe_lists(recipe, "packages", name) || recipe_lists(recipe, "aur", name));
}

const catalog_entry *humno_expected_app_of_package(const catalog *available, const humno_expected *expected,
                                                   const char *manager, const char *name) {
    for (size_t index = 0; index < expected->apps.count; index++) {
        const catalog_entry *app = catalog_find(&available->apps, expected->apps.items[index]);
        if (app != NULL && installs_package(app, expected, manager, name)) {
            return app;
        }
    }
    for (size_t index = 0; index < available->apps.count; index++) {
        if (installs_package(&available->apps.items[index], expected, manager, name)) {
            return &available->apps.items[index];
        }
    }
    return NULL;
}
