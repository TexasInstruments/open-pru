// SPDX-License-Identifier: BSD-3-Clause
// Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/

//! Frame layout, mirror of `mcuplus/net_shared.h` (offsets here count from
//! the UDP payload, there from the start of the Ethernet frame).

pub const PORT: u16 = 5005;
pub const MAGIC: u16 = 0x4B45;
pub const VERSION: u8 = 1;
pub const T_CHUNK: u8 = 1;
pub const T_REQUEST: u8 = 2;
pub const T_REPLY: u8 = 3;
pub const CHUNKS: usize = 150;
pub const CHUNK_BYTES: usize = 1280;
pub const FRAME_BYTES: usize = CHUNKS * CHUNK_BYTES;
pub const HEADER: usize = 22;
pub const REPLY_BYTES: usize = 86;

pub const CMD_STATUS: u16 = 1;
pub const CMD_BEGIN: u16 = 2;
pub const CMD_COMMIT: u16 = 3;
pub const CMD_NOW: u16 = 4;
pub const FLAG_NOW: u16 = 1;

pub const R_OK: u16 = 0;
pub const R_MISSING: u16 = 1;
pub const R_CRC: u16 = 2;

/// What the panel is doing.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Panel {
    Idle,
    Waiting,
    Showing,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Reply {
    pub result: u16,
    pub token: u32,
    pub panel: Panel,
    pub error: u16,
    pub wait_ms: u32,
    /// refreshes since the board started
    pub shown: u32,
    pub shown_id: u32,
    pub refresh_ms: u32,
    pub missing: Vec<usize>,
}

fn header(kind: u8, field: u16, id: u32) -> [u8; HEADER] {
    let mut h = [0; HEADER];
    h[0..2].copy_from_slice(&MAGIC.to_le_bytes());
    h[2] = VERSION;
    h[3] = kind;
    h[4..6].copy_from_slice(&field.to_le_bytes());
    h[6..10].copy_from_slice(&id.to_le_bytes());
    h
}

pub fn request(cmd: u16, id: u32, token: u32, crc: u32, flags: u16) -> [u8; HEADER] {
    let mut h = header(T_REQUEST, cmd, id);
    h[10..14].copy_from_slice(&token.to_le_bytes());
    h[14..18].copy_from_slice(&crc.to_le_bytes());
    h[18..20].copy_from_slice(&flags.to_le_bytes());
    let check = crc32(&h[..20]) as u16;
    h[20..22].copy_from_slice(&check.to_le_bytes());
    h
}

pub fn chunk(index: usize, id: u32, frame: &[u8]) -> Vec<u8> {
    let mut p = header(T_CHUNK, index as u16, id).to_vec();
    p.extend_from_slice(&frame[index * CHUNK_BYTES..][..CHUNK_BYTES]);
    p
}

pub fn parse_reply(p: &[u8]) -> Option<Reply> {
    let u16_at = |i: usize| u16::from_le_bytes([p[i], p[i + 1]]);
    let u32_at = |i: usize| u32::from_le_bytes([p[i], p[i + 1], p[i + 2], p[i + 3]]);
    if p.len() != REPLY_BYTES || u16_at(0) != MAGIC || p[2] != VERSION || p[3] != T_REPLY {
        return None;
    }
    Some(Reply {
        result: u16_at(4),
        token: u32_at(10),
        panel: match p[14] {
            0 => Panel::Idle,
            1 => Panel::Waiting,
            _ => Panel::Showing,
        },
        error: u16_at(16),
        wait_ms: u32_at(18),
        shown: u32_at(22),
        shown_id: u32_at(30),
        refresh_ms: u32_at(34),
        missing: (0..CHUNKS).filter(|i| p[38 + i / 8] >> (i % 8) & 1 == 1).collect(),
    })
}

/// Text for a panel error (`EPD_ERR_*` in `mcuplus/epd_shared.h`).
pub fn error_text(error: u16) -> &'static str {
    match error {
        0 => "none",
        1 => "the display driver refused the image",
        2 => "the display stayed busy; check its cable",
        3 => "the display did not refresh; check its cable",
        _ => "the display driver did not answer",
    }
}

/// CRC-32 as in zlib.
pub fn crc32(data: &[u8]) -> u32 {
    !data.iter().fold(!0u32, |crc, b| {
        (0..8).fold(crc ^ *b as u32, |c, _| if c & 1 == 1 { 0xEDB8_8320 ^ (c >> 1) } else { c >> 1 })
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::collections::HashMap;

    #[test]
    fn agrees_with_the_board_header() {
        let text = include_str!("../../mcuplus/net_shared.h");
        let c: HashMap<&str, u32> = text
            .lines()
            .filter_map(|l| {
                let mut w = l.strip_prefix("#define ")?.split_whitespace();
                let (name, v) = (w.next()?, w.next()?);
                let v = match v.strip_prefix("0x") {
                    Some(h) => u32::from_str_radix(h, 16).ok()?,
                    None => v.parse().ok()?,
                };
                Some((name, v))
            })
            .collect();
        let pairs: &[(&str, u32)] = &[
            ("NET_PORT", PORT.into()), ("NET_MAGIC", MAGIC.into()), ("NET_VERSION", VERSION.into()),
            ("NET_T_CHUNK", T_CHUNK.into()), ("NET_T_REQUEST", T_REQUEST.into()), ("NET_T_REPLY", T_REPLY.into()),
            ("NET_CHUNKS", CHUNKS as u32), ("NET_CHUNK_BYTES", CHUNK_BYTES as u32),
            ("NET_UDP_CHUNK", (8 + HEADER + CHUNK_BYTES) as u32), ("NET_UDP_REQUEST", 8 + HEADER as u32),
            ("NET_UDP_REPLY", 8 + REPLY_BYTES as u32),
            ("NET_CMD_STATUS", CMD_STATUS.into()), ("NET_CMD_BEGIN", CMD_BEGIN.into()),
            ("NET_CMD_COMMIT", CMD_COMMIT.into()), ("NET_CMD_NOW", CMD_NOW.into()), ("NET_FLAG_NOW", FLAG_NOW.into()),
            ("NET_R_OK", R_OK.into()), ("NET_R_MISSING", R_MISSING.into()), ("NET_R_CRC", R_CRC.into()),
            // offsets used in parse_reply and request
            ("NET_F_CMD", 42 + 4), ("NET_F_ID", 42 + 6), ("NET_F_TOKEN", 42 + 10), ("NET_F_CRC", 42 + 14),
            ("NET_F_FLAGS", 42 + 18), ("NET_F_CHECK", 42 + 20), ("NET_F_STATE", 42 + 14), ("NET_F_ERROR", 42 + 16),
            ("NET_F_WAIT_MS", 42 + 18), ("NET_F_SHOWN", 42 + 22), ("NET_F_SHOWN_ID", 42 + 30),
            ("NET_F_REFRESH_MS", 42 + 34), ("NET_F_BITMAP", 42 + 38),
        ];
        for (name, v) in pairs {
            assert_eq!(c.get(name), Some(v), "{name}");
        }
    }

    #[test]
    fn crc_check_value() {
        assert_eq!(crc32(b"123456789"), 0xCBF4_3926);
    }
}
