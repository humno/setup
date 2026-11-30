#ifndef HUMNO_SETUP_CONFIG_H
#define HUMNO_SETUP_CONFIG_H

#include "error.h"

#include <stdbool.h>

typedef enum humno_os {
    HUMNO_OS_LINUX,
    HUMNO_OS_WINDOWS,
    HUMNO_OS_MACOS
} humno_os;

typedef struct humno_config {
    char *device;
    char *data_directory;
    char *catalog_directory;
    char *state_directory;
    char *home_directory;
    char *chezmoi;
    /** The layered sync's layout (`drive-sync.toml`), or NULL: then nothing is carried. */
    char *layout_path;
    /** Where /etc and the package cache are looked for; "/" except in tests. */
    char *system_root;
    humno_os os;
} humno_config;

humno_os humno_config_current_os(void);

/**
 * Fills the state and home folders, reads <state>/setup.toml when it exists and lets HUMNO_DEVICE, HUMNO_DATA,
 * HUMNO_CATALOG, HUMNO_CHEZMOI and HUMNO_LAYOUT override it. False when the device, data or catalog is still unknown.
 */
bool humno_config_load(humno_config *config, error_list *errors);
bool humno_config_save(const humno_config *config, error_list *errors);
void humno_config_free(humno_config *config);

char *humno_config_overlay_path(const humno_config *config);
char *humno_config_overlays_directory(const humno_config *config);
char *humno_config_store_directory(const humno_config *config);
char *humno_config_key_path(const humno_config *config);
char *humno_config_chezmoi_state_path(const humno_config *config);

#endif
