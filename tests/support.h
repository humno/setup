#ifndef HUMNO_SETUP_TEST_SUPPORT_H
#define HUMNO_SETUP_TEST_SUPPORT_H

#include "catalog.h"
#include "config.h"
#include "error.h"
#include "overlay.h"

#include <stdio.h>

#define FIXTURE_CATALOG HUMNO_TEST_FIXTURES "/catalog"
#define FIXTURE_DATA HUMNO_TEST_FIXTURES "/data"
#define FIXTURE_DEVICES HUMNO_TEST_FIXTURES "/data/devices"

/** An empty scratch folder of that name under HUMNO_TEST_WORK; the caller frees the path. */
char *support_work_directory(const char *name);

/** Unsets every HUMNO_* variable the configuration reads. */
void support_clear_environment(void);

/** A configuration on the fixtures for that device and OS, as if loaded. */
void support_fixture_config(humno_config *config, const char *device, humno_os os);

/** Everything written to the stream so far; the caller frees it. */
char *support_stream_text(FILE *stream);

#endif
