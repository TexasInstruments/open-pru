// SPDX-License-Identifier: BSD-3-Clause
// Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/

//! eink - shows images on the e-paper display of the LP-AM243 board.
//! Without a command it opens a window.

mod gui;
mod load;
mod net;
mod picture;
mod proto;

use std::net::SocketAddr;
use std::path::PathBuf;
use std::process::ExitCode;
use std::thread::sleep;
use std::time::{Duration, Instant};

use clap::{Args, Parser, Subcommand};

use net::Board;
use picture::{Scale, Settings};
use proto::{Panel, Reply};

#[derive(Parser)]
#[command(version, about = "Shows images on the six-colour e-paper display")]
struct Cli {
    /// Network port, for example enp3s0 [default: every wired port]
    #[arg(long, global = true)]
    iface: Option<String>,
    /// Board address with port, instead of searching
    #[arg(long, global = true, hide = true)]
    to: Option<SocketAddr>,
    #[command(subcommand)]
    cmd: Option<Cmd>,
}

#[derive(Args)]
struct Look {
    #[arg(long, value_enum, default_value = "fit")]
    scale: Scale,
    /// Turn clockwise by 0, 90, 180 or 270 degrees
    #[arg(long, default_value = "0", value_parser = turns)]
    rotate: u8,
}

#[derive(Subcommand)]
enum Cmd {
    /// Open the window
    Gui { file: Option<PathBuf> },
    /// Send an image; it appears once 3 minutes have passed since the last one
    Send {
        file: PathBuf,
        #[command(flatten)]
        look: Look,
        /// Do not wait for the 3 minutes
        #[arg(long)]
        now: bool,
        /// Return only when the panel shows the image
        #[arg(long)]
        wait: bool,
    },
    /// Show the waiting image without further delay
    Now,
    /// What the display is doing
    Status,
    /// Load the board's program over USB; needed after each power-off
    Load {
        /// Program for the R5F [default: the one built in this repository]
        #[arg(long)]
        program: Option<PathBuf>,
        /// Also when the program is running already; a waiting image is lost
        #[arg(long)]
        again: bool,
    },
    /// Save how an image will look, as PNG
    Preview {
        file: PathBuf,
        out: PathBuf,
        #[command(flatten)]
        look: Look,
    },
}

fn turns(s: &str) -> Result<u8, String> {
    match s {
        "0" => Ok(0),
        "90" => Ok(1),
        "180" => Ok(2),
        "270" => Ok(3),
        _ => Err("use 0, 90, 180 or 270".into()),
    }
}

impl From<Look> for Settings {
    fn from(l: Look) -> Self {
        Settings { scale: l.scale, turns: l.rotate }
    }
}

/// One line about the display.
pub fn describe(r: &Reply) -> String {
    let s = r.wait_ms.div_ceil(1000);
    match r.panel {
        Panel::Showing => "The display is refreshing (about 26 s)".into(),
        Panel::Waiting => format!("An image waits, it appears in {}:{:02}", s / 60, s % 60),
        Panel::Idle if r.error != 0 => format!("The last refresh failed: {}", proto::error_text(r.error)),
        Panel::Idle if s > 0 => format!("Ready; the next image appears in {}:{:02} at the earliest", s / 60, s % 60),
        Panel::Idle => "Ready".into(),
    }
}

/// How long the board may be silent while we wait for the panel.
const SILENCE: Duration = Duration::from_secs(10);

/// Wait until upload `id` is on the panel.
fn wait_shown(board: &mut Board, id: u32) -> Result<(), String> {
    let mut last = None;
    let mut seen = false; // the panel has begun to show it
    let mut answered = Instant::now();
    loop {
        let r = match board.status() {
            Ok(r) => r,
            // the link may drop for a moment
            Err(_) if answered.elapsed() < SILENCE => continue,
            Err(e) => return Err(format!("sent, but {e} any more")),
        };
        answered = Instant::now();
        // another image may follow at once; until that one is finished,
        // `error` and `refresh_ms` are still about ours
        let finished = r.panel != Panel::Showing || r.shown_id != id;
        seen |= r.shown_id == id;
        if seen && finished {
            return match r.error {
                0 => {
                    println!("Shown, refresh took {:.1} s", r.refresh_ms as f32 / 1000.0);
                    Ok(())
                }
                e => Err(proto::error_text(e).into()),
            };
        }
        if r.panel == Panel::Idle {
            return Err("the image was replaced or the board restarted".into());
        }
        if last != Some(r.panel) {
            println!("{}", describe(&r));
            last = Some(r.panel);
        }
        sleep(Duration::from_millis(500));
    }
}

fn run(cli: Cli) -> Result<(), String> {
    let find = || Board::find(cli.to, cli.iface.as_deref()).map_err(|e| e.to_string());
    match cli.cmd.unwrap_or(Cmd::Gui { file: None }) {
        Cmd::Gui { file } => return gui::run(file, cli.to, cli.iface),
        Cmd::Send { file, look, now, wait } => {
            let frame = picture::frame_from_file(&file, look.into())?;
            let mut board = find()?;
            let id = board.upload(&frame, now).map_err(|e| e.to_string())?;
            println!("Sent over {}", board.via);
            if wait {
                return wait_shown(&mut board, id);
            }
            // the board has the image, whatever happens to this question
            match board.status() {
                Ok(r) => println!("{}", describe(&r)),
                Err(e) => println!("Its state is unknown: {e}"),
            }
        }
        Cmd::Now => {
            let r = find()?.show_now().map_err(|e| e.to_string())?;
            if r.panel == Panel::Idle {
                return Err("no image is waiting".into());
            }
            println!("{}", describe(&r));
        }
        Cmd::Status => println!("{}", describe(&find()?.status().map_err(|e| e.to_string())?)),
        Cmd::Load { program, again } => {
            println!("Loading the program over USB, about 10 s");
            let r = load::load(program, again, cli.to, cli.iface.as_deref())?;
            println!("The program runs. {}", describe(&r));
        }
        Cmd::Preview { file, out, look } => {
            let frame = picture::frame_from_file(&file, look.into())?;
            picture::preview(&frame).save(&out).map_err(|e| format!("{}: {e}", out.display()))?;
        }
    }
    Ok(())
}

fn main() -> ExitCode {
    match run(Cli::parse()) {
        Ok(()) => ExitCode::SUCCESS,
        Err(e) => {
            eprintln!("eink: {e}");
            ExitCode::FAILURE
        }
    }
}
