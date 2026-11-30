#ifndef HUMNO_SETUP_RENDER_H
#define HUMNO_SETUP_RENDER_H

#include "context.h"
#include "document.h"
#include "string_list.h"

#include <stdbool.h>
#include <stddef.h>

/** One stored file this device takes: where it is in the store and where it belongs on the machine. */
typedef struct humno_setting_file {
    char *app;
    /** The path inside the app's location without `.age` or `.tmpl`: the `<path>` of `setting:<app>/<path>`. */
    char *path;
    char *store_path;
    /** Relative to the home folder with forward slashes: what chezmoi calls the target. */
    char *target;
    char *live_path;
    bool encrypted;
    /** Stored as `<path>.tmpl`: a chezmoi template, so one file can differ per OS. */
    bool template_file;
} humno_setting_file;

/** An app this device takes that has a location on this OS. */
typedef struct humno_settings_app {
    char *id;
    /** Absolute, with forward slashes. */
    char *location;
    /** The location relative to the home folder; empty when it is the home folder itself. */
    char *relative_location;
    /** The app's files table with the overlay's settings.add patterns added to its settings, owned. */
    document_node *files;
} humno_settings_app;

typedef struct humno_settings_plan {
    humno_settings_app *apps;
    size_t app_count;
    humno_setting_file *files;
    size_t file_count;
    string_list notes;
} humno_settings_plan;

/** A chezmoi source directory rendered from the plan into a fresh temporary folder. */
typedef struct humno_render {
    char *directory;
    char *source;
    char *config_path;
    char *cache;
    /** A throwaway persistent state, for every command that must not touch the device's own. */
    char *state_path;
    /** Borrowed from the plan: the files rendered. */
    const humno_setting_file **files;
    size_t file_count;
    size_t encrypted_left_out;
    bool has_identity;
} humno_render;

/**
 * The chezmoi source path of a target path relative to the home folder. Each component that starts with `.` becomes
 * `dot_` and the rest, any other `literal_` and the name; a file gets `.literal`, a template `.literal.tmpl`, and an
 * encrypted one is `encrypted_<name>.literal.age`, `encrypted_private_<name>.literal.age` when it is to be written
 * owner-only.
 */
char *humno_render_source_name(const char *target, bool encrypted, bool owner_only, bool template_file);

/**
 * The app's location on this OS, absolute with forward slashes, or NULL. NULL with *problem set (owned) when the
 * location cannot be used: a variable it names is unset, or it is not inside the home folder.
 *
 * @implNote On Linux an app whose recipe for the distro installs only flatpaks keeps its files in `flatpak`.
 */
char *humno_render_location(const humno_config *config, const humno_expected *expected, const catalog_entry *app,
                            char **problem);

/** The app's files table with the overlay's settings.add patterns of the app added to its settings, owned. */
document_node *humno_render_app_files(const catalog_entry *app, const humno_overlay *overlay);

/** Whether settings.remove names `<app>/<path>` exactly or a folder above it (an entry ending in `/`). */
bool humno_render_is_removed(const humno_overlay *overlay, const char *app, const char *path);

/**
 * Every app this device takes (the expected apps and those settings.add names) with a location on this OS, and every
 * stored file of theirs the overlay does not remove. A plain file stored for an encrypted path, ciphertext for a
 * plain one, or a template for an encrypted one, is an error naming it.
 */
bool humno_render_plan(const humno_context *context, humno_settings_plan *plan, error_list *errors);
void humno_render_plan_free(humno_settings_plan *plan);
bool humno_render_plan_stores(const humno_settings_plan *plan, const char *app, const char *path);

/** chezmoi's configuration: age through its built-in implementation, to every recipient. */
char *humno_render_chezmoi_config(const char *identity_path, const string_list *recipients);

/**
 * Renders the plan (NULL renders nothing) with the configuration beside it. Without this device's age key the
 * encrypted files are left out and counted.
 */
bool humno_render_create(const humno_config *config, const humno_settings_plan *plan, humno_render *render,
                         error_list *errors);
void humno_render_destroy(humno_render *render);
const humno_setting_file *humno_render_find(const humno_render *render, const char *target);

/**
 * Runs `<chezmoi> <command...>` on the render, with the persistent state at `state_path` (NULL is the render's
 * throwaway one). True when it exits 0; *output (when output is not NULL) is what it printed.
 *
 * @implNote The command comes before the global flags so its line starts the same on every run.
 */
bool humno_render_chezmoi(command_runner *runner, const humno_config *config, const humno_render *render,
                          const char *state_path, const char *const *command, char **output, error_list *errors);

/** The targets of `chezmoi status` whose second column is M (modified) and A (absent on the machine). */
void humno_render_parse_status(const char *output, string_list *modified, string_list *absent);

/** Every file below the folder, relative with forward slashes, sorted; a linked folder is not followed. */
bool humno_render_walk(const char *directory, string_list *paths, error_list *errors);
void humno_render_remove_tree(const char *path);
char *humno_render_temporary_directory(error_list *errors);
bool humno_render_make_parent(const char *path, error_list *errors);

#endif
