#include "config.h"

#include "document.h"
#include "file_tree.h"
#include "identifier.h"
#include "platform.h"
#include "text.h"
#include "toml_text.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

static const char *const SETUP_FILE_NAME = "setup.toml";
static const char *const DEFAULT_CHEZMOI = "chezmoi";

typedef struct config_field {
    const char *key;
    const char *environment;
    size_t offset;
    bool required;
} config_field;

static const config_field FIELDS[] = {
    { "device", "HUMNO_DEVICE", offsetof(humno_config, device), true },
    { "data", "HUMNO_DATA", offsetof(humno_config, data_directory), true },
    { "catalog", "HUMNO_CATALOG", offsetof(humno_config, catalog_directory), true },
    { "chezmoi", "HUMNO_CHEZMOI", offsetof(humno_config, chezmoi), true },
    { "layout", "HUMNO_LAYOUT", offsetof(humno_config, layout_path), false },
};

static const char *const SETUP_KEYS[] = { "device", "data", "catalog", "chezmoi", "layout" };

humno_os humno_config_current_os(void) {
#if defined(_WIN32)
    return HUMNO_OS_WINDOWS;
#elif defined(__APPLE__)
    return HUMNO_OS_MACOS;
#else
    return HUMNO_OS_LINUX;
#endif
}

static char **field_at(humno_config *config, const config_field *field) {
    return (char **)((char *)config + field->offset);
}

static char *const *field_at_const(const humno_config *config, const config_field *field) {
    return (char *const *)((const char *)config + field->offset);
}

/** @implNote An empty value counts as unset, since Windows cannot hold an empty environment variable. */
static const char *environment_value(const char *name) {
    const char *value = getenv(name);
    return value == NULL || value[0] == '\0' ? NULL : value;
}

static void replace_text(char **field, const char *value) {
    free(*field);
    *field = text_duplicate(value);
}

static char *home_directory(void) {
    const char *home = environment_value(humno_config_current_os() == HUMNO_OS_WINDOWS ? "USERPROFILE" : "HOME");
    return home == NULL ? NULL : text_duplicate(home);
}

static char *default_state_directory(humno_os os, const char *home) {
    if (os == HUMNO_OS_WINDOWS) {
        const char *local = environment_value("LOCALAPPDATA");
        return local == NULL ? NULL : path_join(local, "humno");
    }
    if (home == NULL) {
        return NULL;
    }
    if (os == HUMNO_OS_MACOS) {
        return text_format("%s/Library/Application Support/humno", home);
    }
    const char *state_home = environment_value("XDG_STATE_HOME");
    return state_home != NULL ? path_join(state_home, "humno") : text_format("%s/.local/state/humno", home);
}

static char *state_directory(humno_os os, const char *home) {
    const char *chosen = environment_value("HUMNO_STATE");
    return chosen != NULL ? text_duplicate(chosen) : default_state_directory(os, home);
}

static bool read_setup_field(humno_config *config, const document_node *root, const config_field *field,
                             error_list *errors) {
    const char *value = NULL;
    if (!document_optional_string(root, field->key, NULL, &value, errors)) {
        return false;
    }
    if (value != NULL) {
        replace_text(field_at(config, field), value);
    }
    return true;
}

static bool read_setup_file(humno_config *config, error_list *errors) {
    char *path = path_join(config->state_directory, SETUP_FILE_NAME);
    if (!platform_is_file(path)) {
        free(path);
        return true;
    }
    document_node *root = document_load_file(path, errors);
    free(path);
    if (root == NULL) {
        return false;
    }
    bool valid = document_check_keys(root, SETUP_KEYS, COUNT_OF(SETUP_KEYS), errors);
    for (size_t index = 0; index < COUNT_OF(FIELDS); index++) {
        valid = read_setup_field(config, root, &FIELDS[index], errors) && valid;
    }
    document_free(root);
    return valid;
}

static void apply_environment(humno_config *config) {
    for (size_t index = 0; index < COUNT_OF(FIELDS); index++) {
        const char *value = environment_value(FIELDS[index].environment);
        if (value != NULL) {
            replace_text(field_at(config, &FIELDS[index]), value);
        }
    }
}

static bool require_field(const humno_config *config, const config_field *field, error_list *errors) {
    if (!field->required || *field_at_const(config, field) != NULL) {
        return true;
    }
    error_push(errors, NULL, 0, "no %s is known: run humno-setup init --%s, or set %s", field->key, field->key,
               field->environment);
    return false;
}

static bool check_device(const humno_config *config, error_list *errors) {
    if (identifier_is_valid(config->device)) {
        return true;
    }
    error_push(errors, NULL, 0, "'%s' is not a device name: %s", config->device, IDENTIFIER_RULE);
    return false;
}

static bool check_complete(const humno_config *config, error_list *errors) {
    bool complete = true;
    for (size_t index = 0; index < COUNT_OF(FIELDS); index++) {
        complete = require_field(config, &FIELDS[index], errors) && complete;
    }
    return complete && check_device(config, errors);
}

static bool fill_folders(humno_config *config, error_list *errors) {
    config->home_directory = home_directory();
    config->state_directory = state_directory(config->os, config->home_directory);
    if (config->home_directory == NULL) {
        error_push(errors, NULL, 0, "no home folder: set %s", config->os == HUMNO_OS_WINDOWS ? "USERPROFILE" : "HOME");
    }
    if (config->state_directory == NULL) {
        error_push(errors, NULL, 0, "no folder for humno's state: set HUMNO_STATE");
    }
    return config->home_directory != NULL && config->state_directory != NULL;
}

bool humno_config_load(humno_config *config, error_list *errors) {
    memset(config, 0, sizeof *config);
    config->os = humno_config_current_os();
    config->system_root = text_duplicate("/");
    config->chezmoi = text_duplicate(DEFAULT_CHEZMOI);
    if (!fill_folders(config, errors)) {
        apply_environment(config);
        return false;
    }
    bool valid = read_setup_file(config, errors);
    apply_environment(config);
    return check_complete(config, errors) && valid;
}

static void append_line(char **text, const char *key, const char *value) {
    char *quoted = humno_toml_text_quote(value);
    char *longer = text_format("%s%s = %s\n", *text, key, quoted);
    free(quoted);
    free(*text);
    *text = longer;
}

static char *setup_file_text(const humno_config *config) {
    char *text = text_duplicate("");
    for (size_t index = 0; index < COUNT_OF(FIELDS); index++) {
        const char *value = *field_at_const(config, &FIELDS[index]);
        if (value != NULL) {
            append_line(&text, FIELDS[index].key, value);
        }
    }
    return text;
}

bool humno_config_save(const humno_config *config, error_list *errors) {
    if (!check_complete(config, errors) || !directory_make_all(config->state_directory, errors)) {
        return false;
    }
    char *path = path_join(config->state_directory, SETUP_FILE_NAME);
    char *text = setup_file_text(config);
    bool written = file_write_text(path, text, errors);
    free(text);
    free(path);
    return written;
}

void humno_config_free(humno_config *config) {
    free(config->device);
    free(config->data_directory);
    free(config->catalog_directory);
    free(config->state_directory);
    free(config->home_directory);
    free(config->chezmoi);
    free(config->layout_path);
    free(config->system_root);
    memset(config, 0, sizeof *config);
}

static char *in_data(const humno_config *config, const char *relative) {
    return path_join(config->data_directory, relative);
}

char *humno_config_overlays_directory(const humno_config *config) {
    return in_data(config, "devices");
}

char *humno_config_overlay_path(const humno_config *config) {
    char *directory = humno_config_overlays_directory(config);
    char *file_name = text_format("%s.toml", config->device);
    char *path = path_join(directory, file_name);
    free(file_name);
    free(directory);
    return path;
}

char *humno_config_store_directory(const humno_config *config) {
    return in_data(config, "settings");
}

char *humno_config_key_path(const humno_config *config) {
    return path_join(config->state_directory, "age.key");
}

char *humno_config_chezmoi_state_path(const humno_config *config) {
    return path_join(config->state_directory, "chezmoi.boltdb");
}
