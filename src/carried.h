#ifndef HUMNO_SETUP_CARRIED_H
#define HUMNO_SETUP_CARRIED_H

#include "context.h"
#include "layout.h"
#include "string_list.h"

#include <stdbool.h>
#include <stddef.h>

/** The top folder of the layout under which every app's carried paths are, `App Data/<app id>/...`. */
#define HUMNO_CARRIED_TOP "App Data"

/** One `portable` or `backup` path of an app this device takes. */
typedef struct humno_carried_path {
    /** `portable:<app>/<pattern>` or `backup:<app>/<pattern>`. */
    char *thing;
    char *app;
    char *pattern;
    char *layout_path;
    /** The catalog's: files.priority for portable, 0 for backup. */
    long long priority;
    /** The layout's ignore lines: the app's more specific paths of the other classes, and the sessions' own. */
    string_list ignore;
    /** The path on the machine, inside the app's location. */
    char *live_path;
    /** The synced folder on this device; NULL when the device is not in the layout. */
    char *synced_path;
    /** False when another carried path of the app is above it: it is inside that one's synced folder already. */
    bool outermost;
    /** The layout's priority of the folder, -1 when the layout has no such folder. */
    long long layout_priority;
} humno_carried_path;

typedef struct humno_carried_survey {
    humno_layout layout;
    bool has_layout;
    humno_carried_path *paths;
    size_t count;
    string_list notes;
} humno_carried_survey;

/** Every carried path of the apps this device takes, with the layout read when one is configured. */
bool humno_carried_survey_build(humno_context *context, humno_carried_survey *survey, error_list *errors);
void humno_carried_survey_free(humno_carried_survey *survey);
const humno_carried_path *humno_carried_find(const humno_carried_survey *survey, const char *app, const char *pattern);

/** Whether the path is in the layout and, when it needs a link, its path on the machine leads to its synced folder. */
bool humno_carried_is_linked(const humno_carried_path *path);

#endif
