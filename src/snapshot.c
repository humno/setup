#include "snapshot.h"

humno_snapshot humno_snapshot_begin(humno_context *context, const char *description, error_list *errors) {
    (void)context;
    (void)description;
    (void)errors;
    humno_snapshot none = { 0 };
    return none;
}

void humno_snapshot_end(humno_context *context, humno_snapshot snapshot, const char *description,
                        error_list *errors) {
    (void)context;
    (void)snapshot;
    (void)description;
    (void)errors;
}
