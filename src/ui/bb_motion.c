/* Restrained UI transitions (owner: B-UI; UI-POLISH-02). Portable, no CUI dependency: the shell steps each motion
 * once per frame with the frame's elapsed time and asks for another frame only while one is still moving, so a
 * settled UI draws nothing (event-driven rendering, owner report 2026-12-08).
 *
 * A motion eases a value in [0, 1] towards 0 or 1 with an ease-out cubic over its duration (140..220 ms). Retargeting
 * mid-way (interruption, reversal) continues from the value on screen: the remaining distance is covered in the
 * proportional part of the duration, so a reversed transition never jumps and never takes longer than one full
 * transition. Reduce Motion (or a minimized window) snaps to the target in the same frame. */
#include "bb_ui_core.h"

#define BB_MOTION_STEP_MAX (1.0f / 30.0f)   /* the first frame after an idle wait must not skip the transition */

static float clamp01(float x) { return x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x; }

static float ease_out(float t) {
    float u = 1.0f - t;
    return 1.0f - u * u * u;
}

void bb_motion_init(bb_motion *m, float value) {
    m->value = m->from = m->to = clamp01(value);
    m->t = m->dur = 0.0f;
    m->active = 0;
}

void bb_motion_set(bb_motion *m, float target, float duration, int snap) {
    float dist;
    target = clamp01(target);
    if (snap || duration <= 0.0f) {
        m->value = m->from = m->to = target;
        m->t = m->dur = 0.0f;
        m->active = 0;
        return;
    }
    if (m->active && m->to == target) return;          /* already heading there */
    if (!m->active && m->value == target) return;      /* already there */
    dist = target > m->value ? target - m->value : m->value - target;
    m->from = m->value;
    m->to = target;
    m->t = 0.0f;
    m->dur = duration * (dist > 0.05f ? dist : 0.05f); /* the remaining part of the way, never a full restart */
    m->active = 1;
}

int bb_motion_step(bb_motion *m, float dt) {
    if (!m->active) return 0;
    if (!(dt > 0.0f)) dt = 0.0f;
    if (dt > BB_MOTION_STEP_MAX) dt = BB_MOTION_STEP_MAX;
    m->t += dt;
    if (m->t >= m->dur) {
        m->value = m->from = m->to;
        m->t = m->dur = 0.0f;
        m->active = 0;
        return 0;
    }
    m->value = m->from + (m->to - m->from) * ease_out(m->t / m->dur);
    return 1;
}

/* ------------------------------------------------------------------ pending operations (UI-POLISH-03) */
void bb_pending_begin(bb_pending *p, double now, double timeout_s, uint64_t job_id) {
    p->state = BB_PEND_PENDING;
    p->started = now;
    p->deadline = now + (timeout_s > 0 ? timeout_s : 30.0);   /* a pending state always has a deadline */
    p->result = BBF_E_STATE;
    p->job_id = job_id;
}

void bb_pending_finish(bb_pending *p, int status) {
    if (p->state != BB_PEND_PENDING) return;   /* a late answer after a timeout or cancel changes nothing */
    p->result = status;
    p->state = status == BBF_OK ? BB_PEND_DONE : status == BBF_CANCELLED ? BB_PEND_CANCELLED : BB_PEND_FAILED;
}

int bb_pending_tick(bb_pending *p, double now) {
    if (p->state == BB_PEND_PENDING && now >= p->deadline) { p->state = BB_PEND_TIMED_OUT; p->result = BBF_E_TIMEOUT; }
    return p->state;
}

double bb_pending_left(const bb_pending *p, double now) {
    return p->state == BB_PEND_PENDING && p->deadline > now ? p->deadline - now : 0.0;
}
