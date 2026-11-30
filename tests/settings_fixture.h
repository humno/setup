#ifndef HUMNO_SETUP_TEST_SETTINGS_FIXTURE_H
#define HUMNO_SETUP_TEST_SETTINGS_FIXTURE_H

#include "context.h"

#define SETTINGS_CATALOG HUMNO_TEST_FIXTURES "/settings/catalog"
#define SETTINGS_DATA HUMNO_TEST_FIXTURES "/settings/data"

/** A fresh work folder holding a copy of the settings data repo (`data`), a home (`home`) and a state folder. */
typedef struct settings_fixture {
    char *root;
    char *data;
    char *home;
    char *state;
} settings_fixture;

void settings_fixture_create(settings_fixture *fixture, const char *name);
void settings_fixture_free(settings_fixture *fixture);

/** A configuration on the fixture for that device and OS, as if loaded. */
humno_config settings_fixture_config(const settings_fixture *fixture, const char *device, humno_os os);

/** Writes the text into the file below the folder, creating its parents. */
void settings_fixture_write(const char *directory, const char *relative, const char *text);
char *settings_fixture_read(const char *directory, const char *relative);
bool settings_fixture_exists(const char *directory, const char *relative);

/** Points APPDATA, LOCALAPPDATA and USERPROFILE into the home folder, as Windows would. */
void settings_fixture_windows_environment(const settings_fixture *fixture);
void settings_fixture_restore_environment(void);

#endif
