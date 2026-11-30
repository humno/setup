/** @implNote opendir and lstat are POSIX, hidden by a strict -std=c17 unless asked for. */
#define _XOPEN_SOURCE 700

#include "probe_tree.h"

#include "text.h"

#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include <dirent.h>
#include <sys/stat.h>
#endif

char *humno_probe_tree_on_root(const char *root, const char *path) {
    size_t length = strlen(root);
    while (length > 0 && root[length - 1] == '/') {
        length--;
    }
    return text_format("%.*s%s", (int)length, root, path);
}

#ifndef _WIN32
static void walk(const char *directory, const char *shown, string_list *paths, size_t *unreadable) {
    DIR *handle = opendir(directory);
    if (handle == NULL) {
        (*unreadable)++;
        return;
    }
    struct dirent *entry = NULL;
    while ((entry = readdir(handle)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }
        char *path = text_format("%s/%s", directory, entry->d_name);
        char *shown_path = text_format("%s/%s", shown, entry->d_name);
        struct stat information;
        bool known = lstat(path, &information) == 0;
        if (known && S_ISDIR(information.st_mode)) {
            walk(path, shown_path, paths, unreadable);
        } else if (known && (S_ISREG(information.st_mode) || S_ISLNK(information.st_mode))) {
            string_list_add(paths, shown_path);
        }
        free(shown_path);
        free(path);
    }
    closedir(handle);
}
#endif

void humno_probe_tree_walk(const char *root, const char *folder, string_list *paths, size_t *unreadable) {
#ifdef _WIN32
    (void)root;
    (void)folder;
    (void)paths;
    (void)unreadable;
#else
    char *shown = text_format("/%s", folder);
    char *directory = humno_probe_tree_on_root(root, shown);
    walk(directory, shown, paths, unreadable);
    string_list_sort(paths);
    free(directory);
    free(shown);
#endif
}
