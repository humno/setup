#ifndef HUMNO_SETUP_REPORT_H
#define HUMNO_SETUP_REPORT_H

#include "string_list.h"
#include "text.h"

#include <stddef.h>
#include <stdio.h>

typedef enum humno_state {
    HUMNO_STATE_EXTRA,
    HUMNO_STATE_MISSING,
    HUMNO_STATE_CHANGED,
    HUMNO_STATE_UNOWNED,
    HUMNO_STATE_ENABLED,
    HUMNO_STATE_MODIFIED,
    HUMNO_STATE_ABSENT,
    HUMNO_STATE_NEW,
    HUMNO_STATE_UNDECLARED,
    HUMNO_STATE_UNLINKED,
    HUMNO_STATE_UNSHARED
} humno_state;

/** One difference between the machine and its overlay; `thing` is what keep and drop take. */
typedef struct humno_item {
    humno_state state;
    char *thing;
    char *detail;
} humno_item;

typedef struct humno_report {
    humno_item *items;
    size_t count;
    size_t capacity;
    /** What could not be checked and why, printed after the items. */
    string_list notes;
} humno_report;

void humno_report_init(humno_report *report);
void humno_report_free(humno_report *report);
void humno_report_add(humno_report *report, humno_state state, const char *thing, const char *detail);
void humno_report_note(humno_report *report, const char *format, ...) HUMNO_PRINTF(2, 3);
const humno_item *humno_report_find(const humno_report *report, const char *thing);
const char *humno_state_word(humno_state state);

/** One line per item (state word, thing, detail), sorted by thing, then the notes and a count per state. */
void humno_report_print(const humno_report *report, FILE *output);

#endif
