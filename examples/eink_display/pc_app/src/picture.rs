// SPDX-License-Identifier: BSD-3-Clause
// Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/

//! Turns an image file into the panel's six colours.

use std::path::Path;

use image::metadata::Orientation;
use image::{DynamicImage, ImageDecoder, ImageReader, Rgb, RgbImage, imageops};

use crate::proto::FRAME_BYTES;

pub const WIDTH: u32 = 800;
pub const HEIGHT: u32 = 480;

/// (panel code, colour in image files, approximate look on the panel). The
/// looks are typical values for this panel type, not measured on ours.
pub const COLOURS: [(u8, [u8; 3], [u8; 3]); 6] = [
    (0, [0, 0, 0], [25, 30, 33]),
    (1, [255, 255, 255], [232, 232, 232]),
    (2, [255, 255, 0], [239, 222, 68]),
    (3, [255, 0, 0], [178, 19, 24]),
    (5, [0, 0, 255], [33, 87, 186]),
    (6, [0, 255, 0], [18, 95, 32]),
];

#[derive(Clone, Copy, Debug, PartialEq, Eq, clap::ValueEnum)]
pub enum Scale {
    /// whole image, white borders
    Fit,
    /// whole panel, edges cut off
    Fill,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Settings {
    pub scale: Scale,
    /// quarter turns clockwise
    pub turns: u8,
}

/// Largest image in pixels; more than any phone camera takes.
const MAX_PIXELS: u64 = 250_000_000;

/// Load an image; photos are turned upright as the camera noted.
pub fn load(path: &Path) -> Result<RgbImage, String> {
    let read = || -> Result<DynamicImage, Box<dyn std::error::Error>> {
        let mut decoder = ImageReader::open(path)?.with_guessed_format()?.into_decoder()?;
        let (w, h) = decoder.dimensions();
        if !(1..=MAX_PIXELS).contains(&(w as u64 * h as u64)) {
            return Err(format!("cannot use an image of {w} x {h} pixels").into());
        }
        let orientation = decoder.orientation().unwrap_or(Orientation::NoTransforms);
        let mut image = DynamicImage::from_decoder(decoder)?;
        image.apply_orientation(orientation);
        Ok(image)
    };
    let image = read().map_err(|e| format!("{}: {e}", path.display()))?;
    // transparent parts become white
    let rgba = image.to_rgba8();
    Ok(RgbImage::from_fn(rgba.width(), rgba.height(), |x, y| {
        let p = rgba.get_pixel(x, y).0;
        let mix = |c: u8| ((c as u32 * p[3] as u32 + 255 * (255 - p[3] as u32) + 127) / 255) as u8;
        Rgb([mix(p[0]), mix(p[1]), mix(p[2])])
    }))
}

/// Turn and scale to the size of the panel.
fn place(image: &RgbImage, s: Settings) -> RgbImage {
    let mut image = match s.turns % 4 {
        1 => imageops::rotate90(image),
        2 => imageops::rotate180(image),
        3 => imageops::rotate270(image),
        _ => image.clone(),
    };
    let factors = |i: &RgbImage| (WIDTH as f64 / i.width() as f64, HEIGHT as f64 / i.height() as f64);
    if s.scale == Scale::Fill {
        // cut to the shape of the panel first: a scaled panorama is huge
        let (fx, fy) = factors(&image);
        let part = |panel: u32, f: f64, all: u32| ((panel as f64 / f).round() as u32).clamp(1, all);
        let w = part(WIDTH, fx.max(fy), image.width());
        let h = part(HEIGHT, fx.max(fy), image.height());
        let (x, y) = ((image.width() - w) / 2, (image.height() - h) / 2);
        image = imageops::crop_imm(&image, x, y, w, h).to_image();
    }
    let (fx, fy) = factors(&image);
    let f = fx.min(fy);
    let size = |v: u32, max: u32| ((v as f64 * f).round() as u32).clamp(1, max);
    let (w, h) = match s.scale {
        Scale::Fit => (size(image.width(), WIDTH), size(image.height(), HEIGHT)),
        Scale::Fill => (WIDTH, HEIGHT),
    };
    if (w, h) != image.dimensions() {
        image = imageops::resize(&image, w, h, imageops::FilterType::Lanczos3);
    }
    let mut out = RgbImage::from_pixel(WIDTH, HEIGHT, Rgb([255; 3]));
    imageops::replace(&mut out, &image, ((WIDTH - w) / 2) as i64, ((HEIGHT - h) / 2) as i64);
    out
}

/// Colour codes of the panel, one per pixel. Pure black, white, red, green,
/// blue and yellow stay solid; everything else is mixed from dots
/// (Floyd-Steinberg, alternating direction).
fn dither(image: &RgbImage) -> Vec<u8> {
    let (w, h) = (WIDTH as usize, HEIGHT as usize);
    let (black, white) = (COLOURS[0].2, COLOURS[1].2);
    let mut codes = vec![0; w * h];
    // error of this and the next row, one spare pixel on each side
    let mut rows = [vec![[0f32; 3]; w + 2], vec![[0f32; 3]; w + 2]];
    for y in 0..h {
        for n in 0..w {
            let x = if y % 2 == 0 { n } else { w - 1 - n };
            let p = image.get_pixel(x as u32, y as u32).0;
            if let Some(c) = COLOURS.iter().find(|c| c.1 == p) {
                codes[y * w + x] = c.0;
                continue;
            }
            // squeeze into the range between the panel's black and white
            let want: [f32; 3] = std::array::from_fn(|i| {
                let (b, w) = (black[i] as f32, white[i] as f32);
                (b + p[i] as f32 / 255.0 * (w - b) + rows[0][x + 1][i]).clamp(0.0, 255.0)
            });
            let distance = |c: &[u8; 3]| -> f32 { (0..3).map(|i| (want[i] - c[i] as f32).powi(2)).sum() };
            let best = COLOURS.iter().min_by(|a, b| distance(&a.2).total_cmp(&distance(&b.2))).unwrap();
            codes[y * w + x] = best.0;
            let (ahead, behind) = if y % 2 == 0 { (x + 2, x) } else { (x, x + 2) };
            for i in 0..3 {
                let e = want[i] - best.2[i] as f32;
                rows[0][ahead][i] += e * 7.0 / 16.0;
                rows[1][behind][i] += e * 3.0 / 16.0;
                rows[1][x + 1][i] += e * 5.0 / 16.0;
                rows[1][ahead][i] += e * 1.0 / 16.0;
            }
        }
        rows.swap(0, 1);
        rows[1].fill([0.0; 3]);
    }
    codes
}

/// The bytes for the panel: two pixels each, the left one in the high half.
pub fn convert(image: &RgbImage, s: Settings) -> Vec<u8> {
    dither(&place(image, s)).chunks(2).map(|p| p[0] << 4 | p[1]).collect()
}

/// How a frame will look on the panel.
pub fn preview(frame: &[u8]) -> RgbImage {
    let look = |code: u8| COLOURS.iter().find(|c| c.0 == code).map_or([255, 0, 255], |c| c.2);
    RgbImage::from_fn(WIDTH, HEIGHT, |x, y| {
        let byte = frame[((y * WIDTH + x) / 2) as usize];
        Rgb(look(if x % 2 == 0 { byte >> 4 } else { byte & 15 }))
    })
}

/// A file for the panel: an image, or a finished frame (`.bin`).
pub fn frame_from_file(path: &Path, s: Settings) -> Result<Vec<u8>, String> {
    if path.extension().is_some_and(|e| e == "bin") {
        let data = std::fs::read(path).map_err(|e| format!("{}: {e}", path.display()))?;
        let known = |code: u8| COLOURS.iter().any(|c| c.0 == code);
        if data.len() != FRAME_BYTES || !data.iter().all(|b| known(b >> 4) && known(b & 15)) {
            return Err(format!("{}: not a frame for this panel", path.display()));
        }
        return Ok(data);
    }
    Ok(convert(&load(path)?, s))
}

#[cfg(test)]
mod tests {
    use super::*;

    const FIT: Settings = Settings { scale: Scale::Fit, turns: 0 };
    const FILL: Settings = Settings { scale: Scale::Fill, turns: 0 };

    fn code(frame: &[u8], x: usize, y: usize) -> u8 {
        let b = frame[(y * 800 + x) / 2];
        if x % 2 == 0 { b >> 4 } else { b & 15 }
    }

    #[test]
    fn pure_colours_stay_solid() {
        for (c, rgb, _) in COLOURS {
            let frame = convert(&RgbImage::from_pixel(800, 480, Rgb(rgb)), FIT);
            assert!(frame.iter().all(|b| *b == c << 4 | c), "{rgb:?}");
        }
    }

    #[test]
    fn grey_is_mixed_to_the_right_brightness() {
        let frame = convert(&RgbImage::from_pixel(800, 480, Rgb([128; 3])), FIT);
        let look = preview(&frame);
        for i in 0..3 {
            let mean = look.pixels().map(|p| p.0[i] as f64).sum::<f64>() / 384_000.0;
            let want = COLOURS[0].2[i] as f64 + 128.0 / 255.0 * (232 - COLOURS[0].2[i]) as f64;
            assert!((mean - want).abs() < 2.0, "channel {i}: {mean} instead of {want}");
        }
    }

    #[test]
    fn position_and_turns() {
        // red top left pixel block, rest white
        let image = RgbImage::from_fn(800, 480, |x, y| Rgb(if x < 10 && y < 6 { [255, 0, 0] } else { [255; 3] }));
        let frame = convert(&image, FIT);
        assert_eq!((code(&frame, 0, 0), code(&frame, 9, 5), code(&frame, 10, 0)), (3, 3, 1));
        assert_eq!(frame[0], 0x33);
        let half = convert(&image, Settings { turns: 2, ..FIT });
        assert_eq!((code(&half, 799, 479), code(&half, 0, 0)), (3, 1));
        // upright 480 x 800 image turned clockwise: its top left goes top right
        let tall = RgbImage::from_fn(480, 800, |x, y| Rgb(if x < 10 && y < 6 { [255, 0, 0] } else { [255; 3] }));
        let turned = convert(&tall, Settings { turns: 1, ..FIT });
        assert_eq!((code(&turned, 799, 0), code(&turned, 0, 0)), (3, 1));
    }

    #[test]
    fn fit_has_borders_and_fill_has_none() {
        let square = RgbImage::from_pixel(100, 100, Rgb([0, 0, 255]));
        let fit = convert(&square, FIT);
        assert_eq!((code(&fit, 100, 240), code(&fit, 400, 0), code(&fit, 700, 240)), (1, 5, 1));
        assert!(convert(&square, FILL).iter().all(|b| *b == 0x55));
    }

    #[test]
    fn extreme_sizes() {
        for (w, h) in [(1, 1), (3000, 1), (1, 3000)] {
            for s in [FIT, FILL] {
                assert_eq!(convert(&RgbImage::from_pixel(w, h, Rgb([9, 99, 199])), s).len(), FRAME_BYTES);
            }
        }
    }
}
