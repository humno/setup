#include "settings_fixture.h"

#include "document.h"
#include "file_tree.h"
#include "platform.h"
#include "render.h"
#include "text.h"

#include <stdlib.h>
#include <string.h>

static void make_directory(const char *path) {
    error_list errors;
    error_list_init(&errors);
    directory_make_all(path, &errors);
    error_list_free(&errors);
}

void settings_fixture_create(settings_fixture *fixture, const char *name) {
    fixture->root = path_join(HUMNO_TEST_WORK, name);
    humno_render_remove_tree(fixture->root);
    fixture->data = path_join(fixture->root, "data");
    fixture->home = path_join(fixture->root, "home");
    fixture->state = path_join(fixture->root, "state");
    error_list errors;
    error_list_init(&errors);
    file_tree_copy(SETTINGS_DATA, fixture->data, &errors);
    error_list_free(&errors);
    make_directory(fixture->home);
    make_directory(fixture->state);
}

void settings_fixture_free(settings_fixture *fixture) {
    free(fixture->root);
    free(fixture->data);
    free(fixture->home);
    free(fixture->state);
    memset(fixture, 0, sizeof *fixture);
}

humno_config settings_fixture_config(const settings_fixture *fixture, const char *device, humno_os os) {
    humno_config config;
    memset(&config, 0, sizeof config);
    config.device = text_duplicate(device);
    config.data_directory = text_duplicate(fixture->data);
    config.catalog_directory = text_duplicate(SETTINGS_CATALOG);
    config.state_directory = text_duplicate(fixture->state);
    config.home_directory = text_duplicate(fixture->home);
    config.chezmoi = text_duplicate("chezmoi");
    config.system_root = text_duplicate("/");
    config.os = os;
    return config;
}

void settings_fixture_write(const char *directory, const char *relative, const char *text) {
    char *path = path_join(directory, relative);
    error_list errors;
    error_list_init(&errors);
    humno_render_make_parent(path, &errors);
    file_write_text(path, text, &errors);
    error_list_free(&errors);
    free(path);
}

char *settings_fixture_read(const char *directory, const char *relative) {
    char *path = path_join(directory, relative);
    char *text = NULL;
    error_list errors;
    error_list_init(&errors);
    if (!file_read_all(path, &text, &errors)) {
        text = text_duplicate("(unreadable)");
    }
    error_list_free(&errors);
    free(path);
    return text;
}

bool settings_fixture_exists(const char *directory, const char *relative) {
    char *path = path_join(directory, relative);
    bool exists = platform_is_file(path);
    free(path);
    return exists;
}

static const char *const WINDOWS_VARIABLES[] = { "APPDATA", "LOCALAPPDATA", "USERPROFILE" };
static char *saved_values[COUNT_OF(WINDOWS_VARIABLES)];
static bool saved;

static void save_windows_environment(void) {
    for (size_t index = 0; !saved && index < COUNT_OF(WINDOWS_VARIABLES); index++) {
        const char *value = getenv(WINDOWS_VARIABLES[index]);
        saved_values[index] = text_duplicate(value == NULL ? "" : value);
    }
    saved = true;
}

void settings_fixture_windows_environment(const settings_fixture *fixture) {
    save_windows_environment();
    char *roaming = path_join(fixture->home, "AppData/Roaming");
    char *local = path_join(fixture->home, "AppData/Local");
    platform_set_environment("APPDATA", roaming);
    platform_set_environment("LOCALAPPDATA", local);
    platform_set_environment("USERPROFILE", fixture->home);
    free(roaming);
    free(local);
}

void settings_fixture_restore_environment(void) {
    for (size_t index = 0; saved && index < COUNT_OF(WINDOWS_VARIABLES); index++) {
        platform_set_environment(WINDOWS_VARIABLES[index], saved_values[index]);
        free(saved_values[index]);
    }
    saved = false;
}
