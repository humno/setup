#include "checks.h"

bool humno_system_files_check(humno_context *context, humno_report *report, error_list *errors) {
    (void)context;
    (void)report;
    (void)errors;
    return true;
}

bool humno_system_files_keep(humno_context *context, const humno_item *item, error_list *errors) {
    (void)context;
    error_push(errors, NULL, 0, "keep %s: not built yet", item->thing);
    return false;
}

bool humno_system_files_drop(humno_context *context, const humno_item *item, error_list *errors) {
    (void)context;
    error_push(errors, NULL, 0, "drop %s: not built yet", item->thing);
    return false;
}
