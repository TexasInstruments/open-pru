/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/
 *
 * epd_shared.h - C mirror of firmware/epd_shared.inc (see there).
 */
#ifndef EPD_SHARED_H_
#define EPD_SHARED_H_

#define EPD_MAGIC_VALUE     0x31445045

#define EPD_MAGIC           0x00
#define EPD_CMD             0x04
#define EPD_FRAME_ADDR      0x08
#define EPD_FRAME_LEN       0x0C
#define EPD_PHASE           0x10
#define EPD_ERROR           0x14
#define EPD_DONE_COUNT      0x18
#define EPD_MS_RESET        0x1C
#define EPD_MS_PWR_ON       0x20
#define EPD_MS_REFRESH      0x24
#define EPD_MS_PWR_OFF      0x28

#define EPD_CMD_NONE        0
#define EPD_CMD_SHOW        1

#define EPD_PH_OFF          0
#define EPD_PH_RESET        1
#define EPD_PH_INIT         2
#define EPD_PH_DATA         3
#define EPD_PH_POWER_ON     4
#define EPD_PH_REFRESH      5
#define EPD_PH_POWER_OFF    6
#define EPD_PH_SLEEP        7

#define EPD_ERR_NONE        0
#define EPD_ERR_ARG         1
#define EPD_ERR_BUSY        2
#define EPD_ERR_SHORT       3

#endif /* EPD_SHARED_H_ */
