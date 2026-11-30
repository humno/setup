#include "layout.h"

#include "file_tree.h"
#include "text.h"
#include "toml_text.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/** C-30's categories as the layered sync reads them. */
typedef struct category_rule {
    const char *category;
    long long priority;
} category_rule;

/** drive-sync's root of a device that names none. */
static const char *const DEFAULT_ROOT = "/data";

static const category_rule CATEGORY_PRIORITIES[] = { { "synced", 80 }, { "archive", 30 }, { "local", 0 } };

static void append(char **text, const char *addition) {
    char *longer = text_format("%s%s", *text, addition);
    free(*text);
    *text = longer;
}

char *humno_layout_normal_path(const char *relative_path) {
    char *normal = text_duplicate("");
    const char *start = relative_path;
    while (*start != '\0') {
        size_t length = strcspn(start, "/\\");
        bool is_segment = length > 0 && !(length == 1 && start[0] == '.');
        if (is_segment) {
            char *segment = text_format("%s%.*s", normal[0] == '\0' ? "" : "/", (int)length, start);
            append(&normal, segment);
            free(segment);
        }
        start += length + (start[length] == '\0' ? 0 : 1);
    }
    if (normal[0] == '\0') {
        free(normal);
        return text_duplicate(HUMNO_LAYOUT_TOP);
    }
    return normal;
}

static bool same_path(const char *left, const char *right) {
    char *left_normal = humno_layout_normal_path(left);
    char *right_normal = humno_layout_normal_path(right);
    bool same = strlen(left_normal) == strlen(right_normal);
    for (size_t index = 0; same && left_normal[index] != '\0'; index++) {
        same = tolower((unsigned char)left_normal[index]) == tolower((unsigned char)right_normal[index]);
    }
    free(left_normal);
    free(right_normal);
    return same;
}

/** Whether `ancestor` is the path or a folder above it; the tree root covers everything. */
static bool covers(const char *ancestor, const char *relative_path) {
    char *ancestor_normal = humno_layout_normal_path(ancestor);
    char *path_normal = humno_layout_normal_path(relative_path);
    size_t length = strlen(ancestor_normal);
    bool covered = strcmp(ancestor_normal, HUMNO_LAYOUT_TOP) == 0;
    if (!covered && strlen(path_normal) >= length) {
        covered = (path_normal[length] == '\0' || path_normal[length] == '/');
        for (size_t index = 0; covered && index < length; index++) {
            covered = tolower((unsigned char)ancestor_normal[index]) == tolower((unsigned char)path_normal[index]);
        }
    }
    free(ancestor_normal);
    free(path_normal);
    return covered;
}

static char *root_without_trailing_separator(const char *root) {
    char *copy = text_duplicate(root);
    for (char *character = copy; *character != '\0'; character++) {
        *character = *character == '\\' ? '/' : *character;
    }
    size_t length = strlen(copy);
    while (length > 1 && copy[length - 1] == '/') {
        copy[--length] = '\0';
    }
    return copy;
}

static const document_node *table_at(const document_node *table, const char *key) {
    const document_node *found = document_get(table, key);
    return found != NULL && found->kind == DOCUMENT_TABLE ? found : NULL;
}

static const char *string_at(const document_node *table, const char *key) {
    const document_node *found = document_get(table, key);
    return found != NULL && found->kind == DOCUMENT_STRING ? found->string_value : NULL;
}

static void find_node(humno_layout *layout, const char *device) {
    const document_node *nodes = table_at(layout->root, "nodes");
    for (size_t index = 0; nodes != NULL && index < nodes->child_count; index++) {
        const document_node *node = nodes->children[index];
        const char *node_device = node->kind == DOCUMENT_TABLE ? string_at(node, "device") : NULL;
        if (node_device != NULL && strcmp(node_device, device) == 0) {
            layout->node = node;
            layout->node_id = text_duplicate(node->key);
            return;
        }
    }
}

bool humno_layout_load(const char *path, const char *device, humno_layout *layout, error_list *errors) {
    memset(layout, 0, sizeof *layout);
    layout->path = text_duplicate(path);
    layout->root = document_load_file(path, errors);
    if (layout->root == NULL) {
        return false;
    }
    layout->device = table_at(table_at(layout->root, "devices"), device);
    if (layout->device != NULL) {
        const char *root = string_at(layout->device, "root");
        layout->device_root = root_without_trailing_separator(root == NULL ? DEFAULT_ROOT : root);
    }
    find_node(layout, device);
    return true;
}

void humno_layout_free(humno_layout *layout) {
    free(layout->path);
    document_free(layout->root);
    free(layout->device_root);
    free(layout->node_id);
    memset(layout, 0, sizeof *layout);
}

static const char *own_path(const humno_layout *layout, const char *relative_path) {
    const document_node *paths = table_at(layout->device, "paths");
    for (size_t index = 0; paths != NULL && index < paths->child_count; index++) {
        const document_node *entry = paths->children[index];
        if (entry->kind == DOCUMENT_STRING && same_path(entry->key, relative_path)) {
            return entry->string_value;
        }
    }
    return NULL;
}

char *humno_layout_folder_location(const humno_layout *layout, const char *relative_path) {
    const char *own = own_path(layout, relative_path);
    if (own != NULL) {
        return root_without_trailing_separator(own);
    }
    char *normal = humno_layout_normal_path(relative_path);
    bool is_root = layout->device_root[0] == '/' && layout->device_root[1] == '\0';
    char *location = text_format("%s/%s", is_root ? "" : layout->device_root, normal);
    free(normal);
    return location;
}

long long humno_layout_threshold(const humno_layout *layout) {
    const document_node *threshold = layout->node == NULL ? NULL : document_get(layout->node, "threshold");
    return threshold != NULL && threshold->kind == DOCUMENT_INTEGER ? threshold->integer_value : 0;
}

long long humno_layout_pin(const humno_layout *layout, const char *relative_path) {
    const document_node *pins = layout->node == NULL ? NULL : table_at(layout->node, "pins");
    long long highest = -1;
    for (size_t index = 0; pins != NULL && index < pins->child_count; index++) {
        const document_node *pin = pins->children[index];
        if (pin->kind == DOCUMENT_INTEGER && covers(pin->key, relative_path) && pin->integer_value > highest) {
            highest = pin->integer_value;
        }
    }
    return highest;
}

char *humno_layout_folder_text(const char *relative_path, long long priority, const string_list *ignore) {
    char *key = humno_toml_text_quote(relative_path);
    char *text = text_format("[folders.%s]\npriority = %lld\n", key, priority);
    free(key);
    if (ignore->count == 0) {
        return text;
    }
    append(&text, "ignore = [\n");
    for (size_t index = 0; index < ignore->count; index++) {
        char *line = humno_toml_text_quote(ignore->items[index]);
        char *entry = text_format("    %s,\n", line);
        append(&text, entry);
        free(entry);
        free(line);
    }
    append(&text, "]\n");
    return text;
}

bool humno_layout_append(const char *path, const char *table_text, error_list *errors) {
    char *current = NULL;
    if (!file_read_all(path, &current, errors)) {
        return false;
    }
    size_t length = strlen(current);
    const char *separator = length == 0 ? "" : current[length - 1] == '\n' ? "\n" : "\n\n";
    char *text = text_format("%s%s%s", current, separator, table_text);
    bool written = file_write_text(path, text, errors);
    free(text);
    free(current);
    return written;
}

static long long category_priority(const char *category) {
    for (size_t index = 0; category != NULL && index < COUNT_OF(CATEGORY_PRIORITIES); index++) {
        if (strcmp(CATEGORY_PRIORITIES[index].category, category) == 0) {
            return CATEGORY_PRIORITIES[index].priority;
        }
    }
    return 0;
}

long long humno_layout_folder_priority(const humno_layout *layout, const char *relative_path) {
    const document_node *folders = table_at(layout->root, "folders");
    for (size_t index = 0; folders != NULL && index < folders->child_count; index++) {
        const document_node *folder = folders->children[index];
        if (folder->kind == DOCUMENT_TABLE && same_path(folder->key, relative_path)) {
            const document_node *priority = document_get(folder, "priority");
            return priority != NULL && priority->kind == DOCUMENT_INTEGER ? priority->integer_value
                                                                           : category_priority(string_at(folder, "category"));
        }
    }
    return -1;
}
