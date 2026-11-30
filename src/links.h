#ifndef HUMNO_SETUP_LINKS_H
#define HUMNO_SETUP_LINKS_H

#include "error.h"

#include <stdbool.h>

/** Whether the path itself is a link: a symlink, or on Windows any reparse point (a junction among them). */
bool humno_links_is_link(const char *path);

/** Whether `link` is a link that leads to the folder `target`, both resolved to their final paths. */
bool humno_links_leads_to(const char *link, const char *target);

/**
 * Makes `link`, which must not exist, a link to the folder `target`, which must: a symlink, and on Windows a
 * junction.
 *
 * @implNote A junction needs no privilege, where a Windows symlink needs developer mode or an administrator; it
 * links folders only, which is all a carried path is.
 */
bool humno_links_make(const char *link, const char *target, error_list *errors);

/** Removes the link itself, never what it leads to. */
bool humno_links_remove(const char *link, error_list *errors);

/**
 * Moves every entry of the folder `from` into the folder `to`, merging folders that are in both. Nothing moves when
 * a file, or a file and a folder, have the same name in both: each clash is an error. `from` is left empty.
 *
 * @implNote Across file systems an entry is copied, every copied file's size compared, and only then the source
 * removed.
 */
bool humno_links_move_contents(const char *from, const char *to, error_list *errors);

/** Renames the path to `<path>.humno-<YYYYMMDD-HHMMSS>` beside it and returns the new path, or NULL. */
char *humno_links_move_aside(const char *path, error_list *errors);

/** Whether the folder has no entries (true too when it does not exist). */
bool humno_links_is_empty(const char *directory);

#endif
