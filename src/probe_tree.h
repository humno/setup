#ifndef HUMNO_SETUP_PROBE_TREE_H
#define HUMNO_SETUP_PROBE_TREE_H

#include "string_list.h"

#include <stddef.h>

/**
 * Adds every file and symbolic link below <root>/<folder> to `paths` as "/<folder>/...", sorted, without following
 * a link into a folder; `unreadable` counts the folders that could not be opened.
 *
 * @implNote Adds nothing on Windows, which has no /etc: only the Linux checks walk a tree.
 */
void humno_probe_tree_walk(const char *root, const char *folder, string_list *paths, size_t *unreadable);

/** The path as it lies under the system root: "/etc/x" itself when the root is "/". */
char *humno_probe_tree_on_root(const char *root, const char *path);

#endif
