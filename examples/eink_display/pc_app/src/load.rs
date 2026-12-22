// SPDX-License-Identifier: BSD-3-Clause
// Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/

//! Loads the board's program into RAM over the USB cable, with the scripting
//! tool of CCS and `tools/load.js`. Needed after each power-off.

use std::net::SocketAddr;
use std::path::{Path, PathBuf};
use std::process::Command;
use std::thread::sleep;
use std::time::{Duration, Instant};

use crate::net::Board;
use crate::proto::{Panel, Reply};

/// The Ethernet link needs about 4 s after the program has started, and the
/// PC may have to set its address again.
const START: Duration = Duration::from_secs(20);

/// The example's folder. The program is built and used in the repository.
const PROJECT: &str = concat!(env!("CARGO_MANIFEST_DIR"), "/..");
const PROGRAM: &str = "mcuplus/am243x-lp/r5fss0-0_freertos/ti-arm-clang/eink_display.release.out";

fn ccs() -> PathBuf {
    match std::env::var_os("CCS_PATH") {
        Some(p) => p.into(),
        None => std::env::home_dir().unwrap_or_default().join("ti/ccs2101/ccs"),
    }
}

/// Is an XDS110 debugger, the USB port of the LaunchPad, connected?
fn launchpad_on_usb() -> bool {
    let read = |p: &Path, f| std::fs::read_to_string(p.join(f)).unwrap_or_default();
    std::fs::read_dir("/sys/bus/usb/devices").is_ok_and(|d| {
        d.flatten().any(|e| {
            read(&e.path(), "idVendor").trim() == "0451" && read(&e.path(), "idProduct").trim() == "bef3"
        })
    })
}

/// Load the program and wait until the board answers. A running program is
/// only replaced if `again` is set, and never while the panel refreshes.
pub fn load(program: Option<PathBuf>, again: bool, to: Option<SocketAddr>, iface: Option<&str>) -> Result<Reply, String> {
    if let Ok(r) = Board::find(to, iface).and_then(|mut b| b.status()) {
        if r.panel == Panel::Showing {
            return Err("the display is refreshing; try again in half a minute".into());
        }
        if !again {
            return Err("the program is running already; --again loads it anyway, a waiting image is lost".into());
        }
    }
    let project = Path::new(PROJECT);
    let program = program.unwrap_or_else(|| project.join(PROGRAM));
    let program = program
        .canonicalize()
        .map_err(|e| format!("{}: {e}; build it with make in examples/eink_display", program.display()))?;
    let run = ccs().join("scripting/run.sh");
    let out = Command::new(&run)
        .arg(project.join("tools/load.js"))
        .arg(project.join("tools/AM2434_ALX.ccxml"))
        .arg(&program)
        .output()
        .map_err(|e| format!("{}: {e}; CCS is needed, set CCS_PATH to its ccs folder", run.display()))?;
    if !out.status.success() {
        if !launchpad_on_usb() {
            return Err("no LaunchPad found on USB".into());
        }
        let text = String::from_utf8_lossy(&out.stderr);
        let why = text.lines().find(|l| l.contains("rror")).unwrap_or("no reason given").trim();
        return Err(format!("loading failed: {why}"));
    }
    let end = Instant::now() + START;
    loop {
        match Board::find(to, iface).and_then(|mut b| b.status()) {
            Ok(r) => return Ok(r),
            Err(e) if Instant::now() > end => return Err(format!("the program is loaded, but {e}")),
            Err(_) => sleep(Duration::from_millis(200)),
        }
    }
}
