/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/
 */
#ifndef TEST_PATTERN_H_
#define TEST_PATTERN_H_

#include <stdint.h>

#define EPD_WIDTH       800
#define EPD_HEIGHT      480
#define EPD_FRAME_BYTES (EPD_WIDTH * EPD_HEIGHT / 2)

/* Colour codes of the panel. 4 is not used. */
enum
{
    EPD_BLACK = 0, EPD_WHITE = 1, EPD_YELLOW = 2,
    EPD_RED = 3, EPD_BLUE = 5, EPD_GREEN = 6
};

/* Two pixels per byte, the left one in the high nibble, rows top to bottom. */
void test_pattern_draw(uint8_t *frame);

#endif /* TEST_PATTERN_H_ */
