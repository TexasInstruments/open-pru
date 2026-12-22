// SPDX-License-Identifier: BSD-3-Clause
// Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/

//! Finds the board and talks to it over UDP.

use std::io::{self, ErrorKind};
use std::net::{IpAddr, Ipv4Addr, SocketAddr, SocketAddrV4, UdpSocket};
use std::path::Path;
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};

use crate::proto::{self, Reply};

const REPLY_WAIT: Duration = Duration::from_millis(100);
const TRIES: u32 = 10;
/// Rounds of sending missing or damaged chunks again.
const ROUNDS: u32 = 20;

pub struct Board {
    socket: UdpSocket,
    to: SocketAddr,
    token: u32,
    pub via: String,
}

fn random() -> u32 {
    let t = SystemTime::now().duration_since(UNIX_EPOCH).unwrap_or_default().as_nanos() as u64;
    let x = (t ^ (std::process::id() as u64) << 40).wrapping_mul(0x9E37_79B9_7F4A_7C15);
    ((x >> 32) as u32).max(1)
}

/// Wired ports with an IPv4 address: (name, address, broadcast address).
fn wired_ports(only: Option<&str>) -> io::Result<Vec<(String, Ipv4Addr, Ipv4Addr)>> {
    let mut ports = Vec::new();
    for i in if_addrs::get_if_addrs()? {
        let if_addrs::IfAddr::V4(v4) = &i.addr else { continue };
        let Some(broadcast) = v4.broadcast else { continue };
        let sys = Path::new("/sys/class/net").join(&i.name);
        let wired = sys.join("device").exists() && !sys.join("wireless").exists();
        if only.map_or(wired, |o| o == i.name) {
            ports.push((i.name.clone(), v4.ip, broadcast));
        }
    }
    Ok(ports)
}

impl Board {
    fn open(local: Ipv4Addr, to: SocketAddr, via: String) -> io::Result<Self> {
        let socket = UdpSocket::bind(SocketAddrV4::new(local, 0))?;
        socket.set_broadcast(true)?;
        Ok(Board { socket, to, token: random(), via })
    }

    /// `to`: talk to this address (tests). Otherwise ask on every wired
    /// port, or only on `iface`, and take the first board that answers.
    pub fn find(to: Option<SocketAddr>, iface: Option<&str>) -> io::Result<Self> {
        if let Some(to) = to {
            let mut board = Board::open(Ipv4Addr::UNSPECIFIED, to, to.to_string())?;
            board.status()?;
            return Ok(board);
        }
        let ports = wired_ports(iface)?;
        if ports.is_empty() {
            return Err(io::Error::new(
                ErrorKind::NotFound,
                "no wired network port with an IPv4 address; plug in the cable to J18 and give the port an address",
            ));
        }
        let names: Vec<_> = ports.iter().map(|p| p.0.clone()).collect();
        for (name, ip, broadcast) in ports {
            let to = SocketAddr::new(IpAddr::V4(broadcast), proto::PORT);
            let Ok(mut board) = Board::open(ip, to, name) else { continue };
            if board.ask_n(proto::CMD_STATUS, 0, 0, 0, 3).is_ok() {
                return Ok(board);
            }
        }
        Err(io::Error::new(
            ErrorKind::TimedOut,
            format!("the board does not answer on {}; check that the cable is in J18, the program is loaded (after a power-off: eink load) and no firewall blocks UDP port 5005", names.join(", ")),
        ))
    }

    fn ask_n(&mut self, cmd: u16, id: u32, crc: u32, flags: u16, tries: u32) -> io::Result<Reply> {
        self.token = self.token.wrapping_add(1);
        let request = proto::request(cmd, id, self.token, crc, flags);
        let mut buf = [0; 2048];
        for _ in 0..tries {
            self.socket.send_to(&request, self.to)?;
            let end = Instant::now() + REPLY_WAIT;
            loop {
                let left = end.saturating_duration_since(Instant::now());
                if left.is_zero() {
                    break;
                }
                self.socket.set_read_timeout(Some(left))?;
                match self.socket.recv(&mut buf) {
                    Ok(n) => match proto::parse_reply(&buf[..n]) {
                        Some(r) if r.token == self.token => return Ok(r),
                        _ => {} // a late answer to an earlier request
                    },
                    Err(e) if matches!(e.kind(), ErrorKind::WouldBlock | ErrorKind::TimedOut) => break,
                    Err(e) if e.kind() == ErrorKind::Interrupted => {}
                    Err(e) => return Err(e),
                }
            }
        }
        Err(io::Error::new(ErrorKind::TimedOut, "the board does not answer"))
    }

    pub fn status(&mut self) -> io::Result<Reply> {
        self.ask_n(proto::CMD_STATUS, 0, 0, 0, TRIES)
    }

    /// Skip the waiting time of the image that waits.
    pub fn show_now(&mut self) -> io::Result<Reply> {
        self.ask_n(proto::CMD_NOW, 0, 0, 0, TRIES)
    }

    /// Upload a frame of `proto::FRAME_BYTES`; returns its upload id once
    /// the board has checked it.
    pub fn upload(&mut self, frame: &[u8], now: bool) -> io::Result<u32> {
        assert_eq!(frame.len(), proto::FRAME_BYTES);
        let id = random();
        let crc = proto::crc32(frame);
        let flags = if now { proto::FLAG_NOW } else { 0 };
        self.ask_n(proto::CMD_BEGIN, id, 0, 0, TRIES)?;
        let mut send: Vec<usize> = (0..proto::CHUNKS).collect();
        for _ in 0..ROUNDS {
            for &i in &send {
                self.socket.send_to(&proto::chunk(i, id, frame), self.to)?;
            }
            let reply = self.ask_n(proto::CMD_COMMIT, id, crc, flags, TRIES)?;
            match reply.result {
                proto::R_OK => return Ok(id),
                proto::R_MISSING => send = reply.missing,
                proto::R_CRC => send = (0..proto::CHUNKS).collect(),
                _ => return Err(io::Error::other("another upload replaced this one, or the board restarted")),
            }
        }
        Err(io::Error::other("too many lost or damaged packets; check the network cable"))
    }
}
