#ifndef HUMNO_SETUP_CHECKS_H
#define HUMNO_SETUP_CHECKS_H

#include "context.h"
#include "report.h"

/**
 * Each part of the machine has a check that adds its differences to the report, and keep and drop for the items
 * it added. A check that cannot run (no pacman, no permission) adds a note and returns true; false is reserved for
 * an error that makes the whole report wrong. keep changes context->overlay (and sets overlay_changed) or the
 * settings store; drop changes the machine.
 */

/** package:, flatpak:, winget: and app: (pacman and flatpak on Linux, winget on Windows). */
bool humno_packages_check(humno_context *context, humno_report *report, error_list *errors);
bool humno_packages_keep(humno_context *context, const humno_item *item, error_list *errors);
bool humno_packages_drop(humno_context *context, const humno_item *item, error_list *errors);

/** service: and user-service: (systemd; nothing on Windows). */
bool humno_services_check(humno_context *context, humno_report *report, error_list *errors);
bool humno_services_keep(humno_context *context, const humno_item *item, error_list *errors);
bool humno_services_drop(humno_context *context, const humno_item *item, error_list *errors);

/** file: (pacman -Qkk and the /etc files no package owns; nothing on Windows). */
bool humno_system_files_check(humno_context *context, humno_report *report, error_list *errors);
bool humno_system_files_keep(humno_context *context, const humno_item *item, error_list *errors);
bool humno_system_files_drop(humno_context *context, const humno_item *item, error_list *errors);

/** setting: (the settings class through chezmoi). */
bool humno_settings_check(humno_context *context, humno_report *report, error_list *errors);
bool humno_settings_keep(humno_context *context, const humno_item *item, error_list *errors);
bool humno_settings_drop(humno_context *context, const humno_item *item, error_list *errors);

/** Writes every stored setting this device takes onto the machine. */
bool humno_settings_apply(humno_context *context, error_list *errors);

#endif
