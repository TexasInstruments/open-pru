/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/
 *
 * test_pattern.c - picture that shows whether the panel is driven correctly:
 *   border and corner squares   nothing cut off, shifted or mirrored
 *   named colour bars           each colour code gives the right colour
 *   dithered ramps              mixed colours
 *   one-pixel patterns          the two pixels of a byte are in order
 * Plain C, also compiled on the PC by tools/preview.py and the tests.
 */
#include "test_pattern.h"

/* 5 x 7 font, one byte per row, bit 4 = left column */
static const uint8_t FONT_DIGITS[10][7] = {
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},
    {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}, {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E},
    {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, {0x1F,0x01,0x02,0x04,0x08,0x08,0x08},
    {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C},
};
static const uint8_t FONT_LETTERS[26][7] = {
    {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E},
    {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C},
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10},
    {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}, {0x11,0x11,0x11,0x1F,0x11,0x11,0x11},
    {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}, {0x07,0x02,0x02,0x02,0x02,0x12,0x0C},
    {0x11,0x12,0x14,0x18,0x14,0x12,0x11}, {0x10,0x10,0x10,0x10,0x10,0x10,0x1F},
    {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, {0x11,0x11,0x19,0x15,0x13,0x11,0x11},
    {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10},
    {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}, {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11},
    {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, {0x1F,0x04,0x04,0x04,0x04,0x04,0x04},
    {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}, {0x11,0x11,0x11,0x11,0x11,0x0A,0x04},
    {0x11,0x11,0x11,0x15,0x15,0x15,0x0A}, {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11},
    {0x11,0x11,0x11,0x0A,0x04,0x04,0x04}, {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F},
};

/* 8 x 8 ordered dither, 0..63 */
static const uint8_t BAYER[8][8] = {
    { 0,32, 8,40, 2,34,10,42}, {48,16,56,24,50,18,58,26},
    {12,44, 4,36,14,46, 6,38}, {60,28,52,20,62,30,54,22},
    { 3,35,11,43, 1,33, 9,41}, {51,19,59,27,49,17,57,25},
    {15,47, 7,39,13,45, 5,37}, {63,31,55,23,61,29,53,21},
};

static void put(uint8_t *f, int x, int y, uint8_t c)
{
    uint8_t *p = &f[(y * EPD_WIDTH + x) / 2];

    if ((x & 1) != 0)
    {
        *p = (uint8_t)((*p & 0xF0U) | c);
    }
    else
    {
        *p = (uint8_t)((*p & 0x0FU) | (c << 4));
    }
}

static void fill(uint8_t *f, int x, int y, int w, int h, uint8_t c)
{
    int i, j;

    for (j = y; j < y + h; j++)
    {
        for (i = x; i < x + w; i++)
        {
            put(f, i, j, c);
        }
    }
}

/* each character is 6 * scale pixels wide, the last column is blank */
static int text_width(const char *s, int scale)
{
    int n = 0;

    while (s[n] != '\0')
    {
        n++;
    }
    return (n * 6 - 1) * scale;
}

static void text(uint8_t *f, int x, int y, int scale, uint8_t c, const char *s)
{
    int row, col;

    for (; *s != '\0'; s++, x += 6 * scale)
    {
        const uint8_t *g;

        if ((*s >= 'A') && (*s <= 'Z'))
        {
            g = FONT_LETTERS[*s - 'A'];
        }
        else if ((*s >= '0') && (*s <= '9'))
        {
            g = FONT_DIGITS[*s - '0'];
        }
        else
        {
            continue;                   /* anything else is a space */
        }
        for (row = 0; row < 7; row++)
        {
            for (col = 0; col < 5; col++)
            {
                if ((g[row] & (0x10U >> col)) != 0U)
                {
                    fill(f, x + col * scale, y + row * scale, scale, scale, c);
                }
            }
        }
    }
}

static void ramp(uint8_t *f, int x, int y, int w, int h, uint8_t a, uint8_t b)
{
    int i, j;

    for (j = 0; j < h; j++)
    {
        for (i = 0; i < w; i++)
        {
            int level = (i * 65) / w;   /* 0..64 */

            put(f, x + i, y + j, (level > BAYER[j & 7][i & 7]) ? b : a);
        }
    }
}

void test_pattern_draw(uint8_t *f)
{
    static const struct { uint8_t code; const char *name; } BARS[6] = {
        {EPD_BLACK, "BLACK"}, {EPD_WHITE, "WHITE"}, {EPD_YELLOW, "YELLOW"},
        {EPD_RED, "RED"}, {EPD_BLUE, "BLUE"}, {EPD_GREEN, "GREEN"},
    };
    const char *title = "AM243X ICSSG0 PRU0 SPI";
    const char *foot = "800 X 480   RED IS TOP LEFT";
    int i, j;

    /* border, 2 pixels */
    fill(f, 0, 0, EPD_WIDTH, EPD_HEIGHT, EPD_BLACK);
    fill(f, 2, 2, EPD_WIDTH - 4, EPD_HEIGHT - 4, EPD_WHITE);

    /* corner squares */
    fill(f, 8, 8, 32, 32, EPD_RED);
    fill(f, EPD_WIDTH - 40, 8, 32, 32, EPD_GREEN);
    fill(f, 8, EPD_HEIGHT - 40, 32, 32, EPD_BLUE);
    fill(f, EPD_WIDTH - 40, EPD_HEIGHT - 40, 32, 32, EPD_YELLOW);

    text(f, (EPD_WIDTH - text_width(title, 4)) / 2, 12, 4, EPD_BLACK, title);

    /* colour bars, framed so that white is visible */
    fill(f, 2, 54, 796, 196, EPD_BLACK);
    for (i = 0; i < 6; i++)
    {
        int x = 4 + i * 132;

        fill(f, x, 56, 132, 192, BARS[i].code);
        text(f, x + (132 - text_width(BARS[i].name, 3)) / 2, 258, 3,
             EPD_BLACK, BARS[i].name);
    }

    /* mixed colours */
    ramp(f, 4, 292, 392, 44, EPD_BLACK, EPD_WHITE);
    ramp(f, 404, 292, 392, 44, EPD_YELLOW, EPD_RED);
    ramp(f, 4, 342, 392, 44, EPD_WHITE, EPD_BLUE);
    ramp(f, 404, 342, 392, 44, EPD_GREEN, EPD_YELLOW);

    /* fine patterns: 1 px columns, 1 px rows, 1 px and 2 px checkerboard */
    for (j = 0; j < 40; j++)
    {
        for (i = 0; i < 192; i++)
        {
            put(f, 4 + i, 392 + j, (i & 1) ? EPD_WHITE : EPD_BLACK);
            put(f, 204 + i, 392 + j, (j & 1) ? EPD_WHITE : EPD_BLACK);
            put(f, 404 + i, 392 + j, ((i ^ j) & 1) ? EPD_WHITE : EPD_BLACK);
            put(f, 604 + i, 392 + j, ((i ^ j) & 2) ? EPD_WHITE : EPD_BLACK);
        }
    }

    text(f, (EPD_WIDTH - text_width(foot, 3)) / 2, 445, 3, EPD_BLACK, foot);
}
