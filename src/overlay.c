#include "overlay.h"

#include "document.h"
#include "file_tree.h"
#include "platform.h"
#include "text.h"
#include "toml_text.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

typedef struct overlay_list {
    const char *key;
    size_t offset;
} overlay_list;

typedef struct overlay_section {
    const char *name;
    overlay_list lists[3];
    size_t list_count;
} overlay_section;

static const overlay_list TEXT_KEYS[] = {
    { "setup", offsetof(humno_overlay, setup) },
    { "age_recipient", offsetof(humno_overlay, age_recipient) },
};

static const overlay_section SECTIONS[] = {
    { "apps", { { "add", offsetof(humno_overlay, apps_add) }, { "remove", offsetof(humno_overlay, apps_remove) } }, 2 },
    { "packages",
      { { "pacman", offsetof(humno_overlay, pacman) },
        { "flatpak", offsetof(humno_overlay, flatpak) },
        { "winget", offsetof(humno_overlay, winget) } },
      3 },
    { "services",
      { { "system", offsetof(humno_overlay, services_system) }, { "user", offsetof(humno_overlay, services_user) } },
      2 },
    { "files", { { "keep", offsetof(humno_overlay, files_keep) } }, 1 },
    { "settings",
      { { "add", offsetof(humno_overlay, settings_add) }, { "remove", offsetof(humno_overlay, settings_remove) } },
      2 },
};

static const char *const TOP_KEYS[] = { "setup", "age_recipient", "apps", "packages", "services", "files", "settings" };

static string_list *list_at(humno_overlay *overlay, const overlay_list *list) {
    return (string_list *)((char *)overlay + list->offset);
}

static const string_list *list_at_const(const humno_overlay *overlay, const overlay_list *list) {
    return (const string_list *)((const char *)overlay + list->offset);
}

static char **text_at(humno_overlay *overlay, const overlay_list *key) {
    return (char **)((char *)overlay + key->offset);
}

static char *const *text_at_const(const humno_overlay *overlay, const overlay_list *key) {
    return (char *const *)((const char *)overlay + key->offset);
}

void humno_overlay_init(humno_overlay *overlay) {
    memset(overlay, 0, sizeof *overlay);
    for (size_t section = 0; section < COUNT_OF(SECTIONS); section++) {
        for (size_t index = 0; index < SECTIONS[section].list_count; index++) {
            string_list_init(list_at(overlay, &SECTIONS[section].lists[index]));
        }
    }
}

void humno_overlay_free(humno_overlay *overlay) {
    for (size_t index = 0; index < COUNT_OF(TEXT_KEYS); index++) {
        free(*text_at(overlay, &TEXT_KEYS[index]));
    }
    for (size_t section = 0; section < COUNT_OF(SECTIONS); section++) {
        for (size_t index = 0; index < SECTIONS[section].list_count; index++) {
            string_list_free(list_at(overlay, &SECTIONS[section].lists[index]));
        }
    }
    humno_overlay_init(overlay);
}

static bool read_text(const document_node *root, const overlay_list *key, humno_overlay *overlay,
                      error_list *errors) {
    const char *value = NULL;
    if (!document_optional_string(root, key->key, NULL, &value, errors)) {
        return false;
    }
    if (value != NULL) {
        *text_at(overlay, key) = text_duplicate(value);
    }
    return true;
}

static bool read_section(const document_node *root, const overlay_section *section, humno_overlay *overlay,
                         error_list *errors) {
    const document_node *table = NULL;
    if (!document_optional_table(root, section->name, &table, errors)) {
        return false;
    }
    if (table == NULL) {
        return true;
    }
    const char *keys[COUNT_OF(SECTIONS[0].lists)];
    for (size_t index = 0; index < section->list_count; index++) {
        keys[index] = section->lists[index].key;
    }
    bool valid = document_check_keys(table, keys, section->list_count, errors);
    for (size_t index = 0; index < section->list_count; index++) {
        valid = document_string_list(table, keys[index], list_at(overlay, &section->lists[index]), errors) && valid;
    }
    return valid;
}

static bool read_overlay(const document_node *root, humno_overlay *overlay, error_list *errors) {
    bool valid = document_check_keys(root, TOP_KEYS, COUNT_OF(TOP_KEYS), errors);
    for (size_t index = 0; index < COUNT_OF(TEXT_KEYS); index++) {
        valid = read_text(root, &TEXT_KEYS[index], overlay, errors) && valid;
    }
    for (size_t index = 0; index < COUNT_OF(SECTIONS); index++) {
        valid = read_section(root, &SECTIONS[index], overlay, errors) && valid;
    }
    return valid;
}

bool humno_overlay_load(const char *path, humno_overlay *overlay, error_list *errors) {
    humno_overlay_init(overlay);
    if (!platform_is_file(path)) {
        return true;
    }
    document_node *root = document_load_file(path, errors);
    if (root == NULL) {
        return false;
    }
    bool valid = read_overlay(root, overlay, errors);
    document_free(root);
    return valid;
}

static void append(char **text, const char *addition) {
    char *longer = text_format("%s%s", *text, addition);
    free(*text);
    *text = longer;
}

static char *array_text(const string_list *values) {
    string_list sorted;
    string_list_init(&sorted);
    for (size_t index = 0; index < values->count; index++) {
        string_list_add_unique(&sorted, values->items[index]);
    }
    string_list_sort(&sorted);
    char *text = text_duplicate("[");
    for (size_t index = 0; index < sorted.count; index++) {
        char *quoted = humno_toml_text_quote(sorted.items[index]);
        append(&text, index == 0 ? "" : ", ");
        append(&text, quoted);
        free(quoted);
    }
    append(&text, "]");
    string_list_free(&sorted);
    return text;
}

static bool section_is_empty(const humno_overlay *overlay, const overlay_section *section) {
    for (size_t index = 0; index < section->list_count; index++) {
        if (list_at_const(overlay, &section->lists[index])->count > 0) {
            return false;
        }
    }
    return true;
}

static char *section_text(const humno_overlay *overlay, const overlay_section *section) {
    char *text = text_format("[%s]\n", section->name);
    for (size_t index = 0; index < section->list_count; index++) {
        const string_list *values = list_at_const(overlay, &section->lists[index]);
        if (values->count == 0) {
            continue;
        }
        char *array = array_text(values);
        char *line = text_format("%s = %s\n", section->lists[index].key, array);
        append(&text, line);
        free(line);
        free(array);
    }
    return text;
}

static char *top_text(const humno_overlay *overlay) {
    char *text = text_duplicate("");
    for (size_t index = 0; index < COUNT_OF(TEXT_KEYS); index++) {
        const char *value = *text_at_const(overlay, &TEXT_KEYS[index]);
        if (value == NULL) {
            continue;
        }
        char *quoted = humno_toml_text_quote(value);
        char *line = text_format("%s = %s\n", TEXT_KEYS[index].key, quoted);
        append(&text, line);
        free(line);
        free(quoted);
    }
    return text;
}

char *humno_overlay_to_toml(const humno_overlay *overlay) {
    char *text = top_text(overlay);
    for (size_t index = 0; index < COUNT_OF(SECTIONS); index++) {
        if (section_is_empty(overlay, &SECTIONS[index])) {
            continue;
        }
        char *section = section_text(overlay, &SECTIONS[index]);
        append(&text, text[0] == '\0' ? "" : "\n");
        append(&text, section);
        free(section);
    }
    return text;
}

static char *parent_directory(const char *path) {
    char *parent = text_duplicate(path);
    char *last = strrchr(parent, '/');
    char *last_backslash = strrchr(parent, '\\');
    if (last_backslash != NULL && (last == NULL || last_backslash > last)) {
        last = last_backslash;
    }
    if (last == NULL) {
        free(parent);
        return NULL;
    }
    *last = '\0';
    return parent;
}

bool humno_overlay_save(const char *path, const humno_overlay *overlay, error_list *errors) {
    char *directory = parent_directory(path);
    bool ready = directory == NULL || directory[0] == '\0' || directory_make_all(directory, errors);
    free(directory);
    if (!ready) {
        return false;
    }
    char *text = humno_overlay_to_toml(overlay);
    bool written = file_write_text(path, text, errors);
    free(text);
    return written;
}

static bool add_recipient_of(const char *directory, const char *file_name, string_list *recipients,
                             error_list *errors) {
    char *path = path_join(directory, file_name);
    humno_overlay overlay;
    bool valid = humno_overlay_load(path, &overlay, errors);
    if (valid && overlay.age_recipient != NULL) {
        string_list_add_unique(recipients, overlay.age_recipient);
    }
    humno_overlay_free(&overlay);
    free(path);
    return valid;
}

bool humno_overlay_recipients(const char *overlays_directory, string_list *recipients, error_list *errors) {
    if (!platform_is_directory(overlays_directory)) {
        return true;
    }
    string_list files;
    string_list_init(&files);
    bool valid = platform_list_files(overlays_directory, &files, errors);
    for (size_t index = 0; index < files.count; index++) {
        if (text_ends_with(files.items[index], ".toml")) {
            valid = add_recipient_of(overlays_directory, files.items[index], recipients, errors) && valid;
        }
    }
    string_list_free(&files);
    string_list_sort(recipients);
    return valid;
}
