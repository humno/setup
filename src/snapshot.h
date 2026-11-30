#ifndef HUMNO_SETUP_SNAPSHOT_H
#define HUMNO_SETUP_SNAPSHOT_H

#include "context.h"

/** A snapper pre snapshot's number, or 0 when the root is not btrfs or snapper is not installed. */
typedef struct humno_snapshot {
    long number;
} humno_snapshot;

/**
 * @implNote Only for a system change that is not a pacman run: snap-pac already takes the pair around those, and
 * undo is snapper's (and grub-btrfs's), never this tool's.
 */
humno_snapshot humno_snapshot_begin(humno_context *context, const char *description, error_list *errors);
void humno_snapshot_end(humno_context *context, humno_snapshot snapshot, const char *description,
                        error_list *errors);

#endif
