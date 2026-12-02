/* playback.h — the transport's state machine: the ONE writer of each of its
 * fields. src/input.c routes a gesture to a verb here and writes none of this
 * state itself, so a second input path cannot grow a second definition of
 * "next track" or of "the timeline restarts".
 *
 * Three fields are not here on purpose: `seek` is the wheel's number (input.c
 * writes it, lk_pb_position_from_seek follows it), the scrub window is counted
 * down by the CD face that shows it (src/cd.c), and the flash / parameter
 * clocks belong to the tick.
 */
#ifndef LK_PLAYBACK_H
#define LK_PLAYBACK_H

#include <stdint.h>

#include "leafos_core.h"

/* Toggle the transport. The CALLER owns the flash: the dev path (menu_polar
 * off) toggles without one, and that difference is the caller's, not this. */
void lk_pb_toggle(lk_core *c);

/* NEXT/PREV: the queue cursor first, the release when the cursor cannot move.
 * 0 when the entry moved, -1 when it could not (a refusal is already armed). */
int lk_pb_step(lk_core *c, int dir);

/* FF/REWIND hold: one seek step and a fresh scrub window. */
void lk_pb_scrub(lk_core *c, int dir);

/* Store (duration, position) in whole seconds; 0xFFFF duration = UNKNOWN. */
void lk_pb_media_store(lk_core *c, uint32_t dur_raw, uint32_t pos_raw);

/* The seek drives the stored position when the duration is known: the wheel's
 * write-back, so the time tab moves before the element answers. */
void lk_pb_position_from_seek(lk_core *c);

/* A new track is a new timeline: position 0, duration UNKNOWN. */
void lk_pb_retrack(lk_core *c);

#endif /* LK_PLAYBACK_H */
