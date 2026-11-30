#include "report.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

static const char *const STATE_WORDS[] = { "extra",  "missing", "changed",    "unowned",  "enabled",
                                           "modified", "absent", "new",  "undeclared", "unlinked", "unshared" };

const char *humno_state_word(humno_state state) {
    return STATE_WORDS[state];
}

void humno_report_init(humno_report *report) {
    memset(report, 0, sizeof *report);
    string_list_init(&report->notes);
}

void humno_report_free(humno_report *report) {
    for (size_t index = 0; index < report->count; index++) {
        free(report->items[index].thing);
        free(report->items[index].detail);
    }
    free(report->items);
    string_list_free(&report->notes);
    memset(report, 0, sizeof *report);
}

void humno_report_add(humno_report *report, humno_state state, const char *thing, const char *detail) {
    if (report->count == report->capacity) {
        report->capacity = report->capacity == 0 ? 16 : report->capacity * 2;
        report->items = memory_reallocate(report->items, report->capacity * sizeof *report->items);
    }
    report->items[report->count].state = state;
    report->items[report->count].thing = text_duplicate(thing);
    report->items[report->count].detail = detail == NULL ? NULL : text_duplicate(detail);
    report->count++;
}

void humno_report_note(humno_report *report, const char *format, ...) {
    va_list arguments;
    va_start(arguments, format);
    char *note = text_format_arguments(format, arguments);
    va_end(arguments);
    string_list_add(&report->notes, note);
    free(note);
}

const humno_item *humno_report_find(const humno_report *report, const char *thing) {
    for (size_t index = 0; index < report->count; index++) {
        if (strcmp(report->items[index].thing, thing) == 0) {
            return &report->items[index];
        }
    }
    return NULL;
}

static int compare_items(const void *left, const void *right) {
    const humno_item *const *first = left;
    const humno_item *const *second = right;
    return strcmp((*first)->thing, (*second)->thing);
}

static void print_counts(const humno_report *report, FILE *output) {
    size_t counts[COUNT_OF(STATE_WORDS)] = { 0 };
    for (size_t index = 0; index < report->count; index++) {
        counts[report->items[index].state]++;
    }
    fprintf(output, "%zu difference%s", report->count, report->count == 1 ? "" : "s");
    const char *separator = ": ";
    for (size_t state = 0; state < COUNT_OF(STATE_WORDS); state++) {
        if (counts[state] > 0) {
            fprintf(output, "%s%zu %s", separator, counts[state], STATE_WORDS[state]);
            separator = ", ";
        }
    }
    fputc('\n', output);
}

void humno_report_print(const humno_report *report, FILE *output) {
    const humno_item **sorted = memory_allocate((report->count + 1) * sizeof *sorted);
    for (size_t index = 0; index < report->count; index++) {
        sorted[index] = &report->items[index];
    }
    qsort(sorted, report->count, sizeof *sorted, compare_items);
    for (size_t index = 0; index < report->count; index++) {
        const humno_item *item = sorted[index];
        fprintf(output, "%-9s %s", humno_state_word(item->state), item->thing);
        if (item->detail != NULL) {
            fprintf(output, "  (%s)", item->detail);
        }
        fputc('\n', output);
    }
    free(sorted);
    for (size_t index = 0; index < report->notes.count; index++) {
        fprintf(output, "not checked: %s\n", report->notes.items[index]);
    }
    print_counts(report, output);
}
