#ifndef MODRELAY_PLAYOUT_H
#define MODRELAY_PLAYOUT_H

/* Playout clock for received poses, counted in the mod's heartbeat ticks.
 * Poses play a little in the past: the delay follows the arrival rhythm and
 * its jitter, then shrinks gradually once packets flow again. The clock only
 * handles times and queue slots; the mod stores its samples in a matching
 * array and blends them as it needs.
 *
 *   if (!clock.initialized || !continuous(samples[mr_playout_latest(&clock)], pose)) {
 *       mr_playout_reset(&clock, tick); store(samples[0], pose); return pose;
 *   }
 *   if (pose is newer by `advance` source frames)
 *       store(samples[mr_playout_push(&clock, tick, advance)], pose);
 *   float t = mr_playout_render(&clock, tick, &from, &to);
 *   draw samples[from], blended towards samples[to] by t when to != from. */
#include <stdint.h>

#define MR_PLAYOUT_QUEUE 5u
/* Playback time has 8 fractional bits per heartbeat tick. */
#define MR_PLAYOUT_TICK 256u

typedef struct mr_playout {
    uint32_t times[MR_PLAYOUT_QUEUE];
    uint32_t initialized, first, count, playback, last_tick, last_arrival;
    uint32_t interval, jitter;
} mr_playout;

static inline uint32_t mr_playout_min(uint32_t a, uint32_t b) { return a < b ? a : b; }
static inline int mr_playout_reached(uint32_t a, uint32_t b) { return (int32_t)(a - b) >= 0; }

/* Slot of the newest sample. */
static inline unsigned mr_playout_latest(const mr_playout *s) {
    return (s->first + s->count + MR_PLAYOUT_QUEUE - 1) % MR_PLAYOUT_QUEUE;
}

/* Starts over from one sample, which the caller stores in slot 0. */
static inline void mr_playout_reset(mr_playout *s, uint32_t tick) {
    const uint32_t now = tick * MR_PLAYOUT_TICK;
    s->initialized = 1; s->first = 0; s->count = 1;
    s->times[0] = s->playback = s->last_arrival = now;
    s->last_tick = tick; s->interval = 2 * MR_PLAYOUT_TICK; s->jitter = 0;
}

/* A sample arrived `advance` source frames after the newest one. Returns the
 * slot to store it in: the next one, or the newest when the queue is full. */
static inline unsigned mr_playout_push(mr_playout *s, uint32_t tick, uint32_t advance) {
    const uint32_t now = tick * MR_PLAYOUT_TICK;
    const unsigned latest = mr_playout_latest(s);
    const uint32_t gap = mr_playout_min(now - s->last_arrival, 8 * MR_PLAYOUT_TICK);
    const uint32_t error = gap > s->interval ? gap - s->interval : 0;
    // Leave room for small gaps, then reduce the delay gradually on recovery.
    s->jitter = (7 * s->jitter + error) / 8;
    const uint32_t spacing = gap < 2 * MR_PLAYOUT_TICK ? 2 * MR_PLAYOUT_TICK : gap;
    s->interval = (7 * s->interval + mr_playout_min(spacing, 5 * MR_PLAYOUT_TICK)) / 8;
    s->last_arrival = now;

    const int underrun = mr_playout_reached(s->playback, s->times[latest]);
    if (underrun) {
        s->times[latest] = s->playback;
        s->last_tick = tick;
    }
    const uint32_t frames = advance > 2u ? 2u : 1u;
    const uint32_t duration = underrun ? 4 * MR_PLAYOUT_TICK :
        mr_playout_min(s->interval * frames, 5 * MR_PLAYOUT_TICK);
    const unsigned next = s->count < MR_PLAYOUT_QUEUE ? (latest + 1) % MR_PLAYOUT_QUEUE : latest;
    // Keep the active segment intact if a burst fills the queue.
    const unsigned prior = next == latest ? (latest + MR_PLAYOUT_QUEUE - 1) % MR_PLAYOUT_QUEUE : latest;
    s->times[next] = s->times[prior] + duration;
    if (next != latest) ++s->count;
    return next;
}

/* Advances playback to `tick`, dropping the samples it passed. Returns the
 * blend factor from slot *from towards slot *to; *to == *from, with 0, when
 * playback sits on a sample. */
static inline float mr_playout_render(mr_playout *s, uint32_t tick, unsigned *from, unsigned *to) {
    const uint32_t now = tick * MR_PLAYOUT_TICK;
    const unsigned latest = mr_playout_latest(s);
    const uint32_t elapsed = mr_playout_min(tick - s->last_tick, 3u) * MR_PLAYOUT_TICK;
    s->last_tick = tick;
    const uint32_t delay = mr_playout_min(s->interval + MR_PLAYOUT_TICK + 2 * s->jitter, 7 * MR_PLAYOUT_TICK);
    const uint32_t wanted = now - delay;
    if (elapsed && !mr_playout_reached(s->playback, wanted)) {
        const uint32_t debt = wanted - s->playback;
        const uint32_t speed = elapsed + mr_playout_min(debt / 8, MR_PLAYOUT_TICK / 2);
        s->playback += mr_playout_min(mr_playout_min(debt, speed), s->times[latest] - s->playback);
    }
    while (s->count > 1 && mr_playout_reached(s->playback, s->times[(s->first + 1) % MR_PLAYOUT_QUEUE])) {
        s->first = (s->first + 1) % MR_PLAYOUT_QUEUE;
        --s->count;
    }
    *from = *to = s->first;
    if (s->count < 2 || s->playback == s->times[s->first]) return 0.0f;
    *to = (s->first + 1) % MR_PLAYOUT_QUEUE;
    return (float)(s->playback - s->times[s->first]) / (float)(s->times[*to] - s->times[s->first]);
}

#endif
