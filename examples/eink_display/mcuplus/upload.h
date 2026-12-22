/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/
 *
 * upload.h - image upload logic of the board: answers the PC's requests,
 * checks the image and decides when the panel may show it. Plain C without
 * SDK calls; the PC tests run the same source (tests/fake_board.py).
 */
#ifndef UPLOAD_H_
#define UPLOAD_H_

#include <stdint.h>

/* 800 x 480, two pixels per byte */
#define UP_FRAME_BYTES  (192000U)
/* Waveshare: at least 180 s between two refreshes */
#define UP_MIN_GAP_MS   (180000U)

typedef struct
{
    /* Set by the caller */
    uint8_t *buf[2];                    /* UP_FRAME_BYTES each */
    const volatile uint8_t *got;        /* one byte per chunk, 1 = stored */
    /* Open an upload: clear got[], store its chunks in buf. id 0: accept no
     * more chunks. On return no chunk of an earlier upload is written. */
    void (*open)(uint8_t *buf, uint32_t id);
    /* Make what the PRU wrote visible to this core */
    void (*sync)(uint8_t *buf, uint32_t bytes);
    uint8_t phase;                      /* progress of the panel, EPD_PH_* */

    /* Private */
    uint32_t rx;                        /* index of the receive buffer */
    uint32_t rx_id;                     /* open upload, 0 = none */
    uint32_t last_id;                   /* last complete upload */
    uint32_t shown_id;
    uint32_t shown;
    uint32_t refresh_ms;
    uint32_t error;
    uint64_t gap_start;                 /* end of the last refresh */
    uint8_t waiting;
    uint8_t showing;
    uint8_t force;
} Upload;

/* now: milliseconds since start. The 180 s count from here, because the
 * panel may have been refreshed just before the board started. */
void upload_init(Upload *u, uint64_t now);

/* Answer the request in frame bytes req[0..63]; fills the whole reply frame
 * (NET_REPLY_BYTES) except the counters from NET_F_FRAMES on. Returns 0 if
 * the request is damaged: send no reply, the PC asks again. */
int upload_request(Upload *u, const uint8_t *req, uint8_t *reply,
                   uint64_t now);

/* The image to show now, or NULL. After that call upload_shown(). */
const uint8_t *upload_poll(Upload *u, uint64_t now);
void upload_shown(Upload *u, uint64_t now, uint32_t error,
                  uint32_t refresh_ms);

#endif /* UPLOAD_H_ */
