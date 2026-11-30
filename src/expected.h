#ifndef HUMNO_SETUP_EXPECTED_H
#define HUMNO_SETUP_EXPECTED_H

#include "catalog.h"
#include "config.h"
#include "overlay.h"

/** What the overlay says this device should have, with the setup it follows resolved by the installer's core. */
typedef struct humno_expected {
    /** NULL on Windows and macOS. */
    char *distro;
    char *aur_helper;
    /** The catalog apps this device takes: the setup's apps with the overlay's added and removed. */
    string_list apps;
    /** pacman names, repository and AUR, as the resolution gives them (a name may be a package group). */
    string_list packages;
    string_list aur;
    string_list flatpak;
    string_list winget;
    string_list services_system;
    string_list services_user;
} humno_expected;

void humno_expected_init(humno_expected *expected);
void humno_expected_free(humno_expected *expected);

/**
 * @implNote The overlay's app changes are applied to the setup's `apps` before resolution, so an added app brings
 * its packages, services and repository setup exactly as the installer would install them.
 */
bool humno_expected_build(const humno_config *config, const catalog *available, const humno_overlay *overlay,
                          humno_expected *expected, error_list *errors);

/** The catalog app whose recipe for this OS installs the package of that manager, or NULL. */
const catalog_entry *humno_expected_app_of_package(const catalog *available, const humno_expected *expected,
                                                   const char *manager, const char *name);

#endif
