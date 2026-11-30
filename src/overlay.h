#ifndef HUMNO_SETUP_OVERLAY_H
#define HUMNO_SETUP_OVERLAY_H

#include "error.h"
#include "string_list.h"

#include <stdbool.h>

/** A device's `devices/<device>.toml`: what it adds to or removes from the setup it follows. */
typedef struct humno_overlay {
    char *setup;
    char *age_recipient;
    string_list apps_add;
    string_list apps_remove;
    string_list pacman;
    string_list flatpak;
    string_list winget;
    string_list services_system;
    string_list services_user;
    string_list files_keep;
    string_list settings_add;
    string_list settings_remove;
} humno_overlay;

void humno_overlay_init(humno_overlay *overlay);
void humno_overlay_free(humno_overlay *overlay);

/** A missing file is an empty overlay. Unknown keys are refused, so a misspelt section is not silently ignored. */
bool humno_overlay_load(const char *path, humno_overlay *overlay, error_list *errors);

/** The one form keep writes: top-level keys, then each non-empty section, every list sorted. */
char *humno_overlay_to_toml(const humno_overlay *overlay);
bool humno_overlay_save(const char *path, const humno_overlay *overlay, error_list *errors);

/** Every age_recipient of every overlay in the folder, sorted: the devices a secret is encrypted to. */
bool humno_overlay_recipients(const char *overlays_directory, string_list *recipients, error_list *errors);

#endif
