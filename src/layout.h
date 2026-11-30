#ifndef HUMNO_SETUP_LAYOUT_H
#define HUMNO_SETUP_LAYOUT_H

#include "document.h"
#include "error.h"
#include "string_list.h"

#include <stdbool.h>

/**
 * The layered sync's layout (`drive-sync.toml` in storage-compose's setup repo), read for one device: its folders,
 * the device's root and own paths, and the threshold and pins of the node on it. storage-compose's dashboard is the
 * other reader and writer; `images/dashboard/src/setupRepo.ts` there is the format's reference.
 */
typedef struct humno_layout {
    char *path;
    document_node *root;
    /** `[devices.<device>]`, borrowed from root; NULL when the device is not in the layout. */
    const document_node *device;
    /** The device's root with forward slashes and no trailing one. */
    char *device_root;
    /** The node whose `device` is this device, borrowed from root, or NULL. */
    const document_node *node;
    char *node_id;
} humno_layout;

/** The tree root's spelling in a layout path. */
#define HUMNO_LAYOUT_TOP "."

bool humno_layout_load(const char *path, const char *device, humno_layout *layout, error_list *errors);
void humno_layout_free(humno_layout *layout);

/** Separators as `/`, no empty or `.` segment; the tree root is `.`. As the dashboard's normaliseRelativePath. */
char *humno_layout_normal_path(const char *relative_path);

/**
 * The priority of `[folders."<relative>"]` (C-30's category read as the layered sync does), or -1 when the layout has
 * no such folder; paths are compared without case, as the folder IDs are.
 */
long long humno_layout_folder_priority(const humno_layout *layout, const char *relative_path);

/** Where the folder is on this device: its `[devices.<device>.paths]` entry, else the root joined with it. */
char *humno_layout_folder_location(const humno_layout *layout, const char *relative_path);

/** The node's threshold, 0 without a node, as the dashboard reads it. */
long long humno_layout_threshold(const humno_layout *layout);

/** The highest pin of this device's node at the folder or above it, or -1 when none covers it. */
long long humno_layout_pin(const humno_layout *layout, const char *relative_path);

/** `[folders."<relative>"]` with its priority and ignore lines, as appended to the layout. */
char *humno_layout_folder_text(const char *relative_path, long long priority, const string_list *ignore);

/** Appends the table to the file, after a blank line, leaving everything above it as it was. */
bool humno_layout_append(const char *path, const char *table_text, error_list *errors);

#endif
