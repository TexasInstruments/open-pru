/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/
 *
 * File: main.c
 *
 * Spinlock Example - C Version (PRU_ICSSG local hardware spinlock)
 *
 * Demonstrates mutual exclusion between PRU0 and PRU1 using the PRU-local
 * hardware spinlock, accessed over the broadside interface (XIN/XOUT). The
 * low-level acquire/release are implemented in spinlock.asm; this file shows
 * the usage pattern.
 *
 * Each PRU repeatedly takes the same spinlock, drives a debug GPO high while it
 * holds the lock, waits a (per-core different) number of cycles, then releases
 * and drives the debug GPO low. Probing the two debug pins shows that the two
 * cores never hold the lock at the same time.
 */

#include <stdint.h>

/*
 * Acquire/release are defined in spinlock.asm (separately linked). They use
 * broadside XID 0x90, which is the spinlock in the *local* PRU subsystem; a
 * separate function would be needed for a spinlock in a different subsystem.
 *
 * spinlock_acquire() is a single non-blocking attempt: it returns 1 if the
 * lock was acquired, 0 otherwise. The spin loop lives here in C.
 *
 * For how mixed C and assembly projects work, see the PRU Getting Started Labs
 * > c_and_assembly (academy/getting_started_labs/c_and_assembly).
 */
uint8_t spinlock_acquire(uint8_t flag_id);
void spinlock_release(uint8_t flag_id);

/* Spinlock flag id (valid range 0-63). Both PRUs must use the same id. */
#define SPINLOCK_FLAG 11

/*
 * R30 drives the PRU GPO signals; a debug pin shows lock ownership on a scope.
 * Each core drives its own GPO4 by default. The AM243x LaunchPad routes PRU1
 * GPO4 to no header, so its PRU1 makefile passes -DDEBUG_PIN_SHIFT=0 (PRU1
 * GPO0). The pinmux is in the R5F project's example.syscfg; see readme.md for
 * the header pins.
 */
volatile register uint32_t __R30;
#ifndef DEBUG_PIN_SHIFT
#define DEBUG_PIN_SHIFT     4
#endif

/*
 * Cycles spent outside the lock before the next attempt. The lock is not fair:
 * without this gap, the core that just released re-acquires before the other
 * core's retry loop comes round, and the other core never gets the lock. With
 * the gap, both cores take turns.
 */
#define OUTSIDE_TIME        200

/* Hold the lock for a different time per core so contention is observable. */
#if PRU0
#define HOLD_SPINLOCK_TIME  1000    /* PRU0 holds for 1000 cycles */
#else
#define HOLD_SPINLOCK_TIME  2000    /* PRU1 holds for 2000 cycles */
#endif

/*
 * main: take turns holding the lock with the other PRU core. Never returns.
 *
 * Pseudocode:
 *   drive all GPO signals low
 *   forever:
 *     repeat spinlock_acquire() until it returns 1
 *     debug pin high, hold the lock for HOLD_SPINLOCK_TIME cycles, debug pin low
 *     spinlock_release()
 *     wait OUTSIDE_TIME cycles, so the other core gets a turn
 */
void main(void)
{
    uint8_t result = 0;

    /* Start with all GPO signals low. */
    __R30 = 0x00000000;

    while (1) {
        /* Spin until we own the lock (acquire returns 1 on success). */
        result = 0;
        do {
            result = spinlock_acquire(SPINLOCK_FLAG);
        } while (result != 1);

        /* Critical section: we hold the lock. Drive the debug pin high. */
        __R30 |= (1 << DEBUG_PIN_SHIFT);

        __delay_cycles(HOLD_SPINLOCK_TIME);

        /* Drop the debug pin, then release, so the two pins never overlap. */
        __R30 &= ~(1 << DEBUG_PIN_SHIFT);
        spinlock_release(SPINLOCK_FLAG);

        /* Work outside the lock, so the other core gets a turn. */
        __delay_cycles(OUTSIDE_TIME);
    }
}
