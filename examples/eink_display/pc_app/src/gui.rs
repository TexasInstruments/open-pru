// SPDX-License-Identifier: BSD-3-Clause
// Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/

//! The window: choose an image, see it in the panel's colours, send it.
//! Files, conversion and network run in threads; the window never waits.

use std::net::SocketAddr;
use std::path::PathBuf;
use std::sync::mpsc::{Receiver, RecvTimeoutError, Sender, channel};
use std::thread;
use std::time::Duration;

use eframe::egui::{self, Color32, RichText};
use image::RgbImage;

use crate::net::Board;
use crate::picture::{self, HEIGHT, Scale, Settings, WIDTH};
use crate::proto::{Panel, Reply};

enum ToPicture {
    Load(PathBuf),
    Set(Settings),
}

enum ToBoard {
    Send(Vec<u8>, bool),
    Now,
    Load,
}

enum Event {
    /// file name, frame, preview
    Picture(String, Vec<u8>, RgbImage),
    PictureError(String),
    Board(Reply),
    BoardError(String),
    Sent,
    SendError(String),
    /// the program was loaded, or why not
    Loaded(Result<(), String>),
}

/// Sends events and wakes the window.
#[derive(Clone)]
struct Post(Sender<Event>, egui::Context);

impl Post {
    fn send(&self, e: Event) {
        let _ = self.0.send(e);
        self.1.request_repaint();
    }
}

/// A broken file may crash a decoder; that must not end the thread.
fn guarded<T>(work: impl FnOnce() -> T) -> Result<T, String> {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(work)).map_err(|_| "cannot use this image".into())
}

fn picture_thread(rx: Receiver<ToPicture>, post: Post) {
    let mut image: Option<(String, RgbImage)> = None;
    let mut settings = Settings { scale: Scale::Fit, turns: 0 };
    while let Ok(first) = rx.recv() {
        // only the newest wish counts
        for wish in std::iter::once(first).chain(rx.try_iter()) {
            match wish {
                ToPicture::Set(s) => settings = s,
                ToPicture::Load(path) => match guarded(|| picture::load(&path)).flatten() {
                    Ok(i) => {
                        let name = path.file_name().unwrap_or_default().to_string_lossy().into_owned();
                        image = Some((name, i));
                    }
                    Err(e) => post.send(Event::PictureError(e)),
                },
            }
        }
        if let Some((name, i)) = &image {
            match guarded(|| picture::convert(i, settings)) {
                Ok(frame) => {
                    let preview = picture::preview(&frame);
                    post.send(Event::Picture(name.clone(), frame, preview));
                }
                Err(e) => post.send(Event::PictureError(e)),
            }
        }
    }
}

fn board_thread(rx: Receiver<ToBoard>, post: Post, to: Option<SocketAddr>, iface: Option<String>) {
    let mut board: Option<Board> = None;
    loop {
        let wish = match rx.recv_timeout(Duration::from_millis(500)) {
            Ok(w) => Some(w),
            Err(RecvTimeoutError::Timeout) => None,
            Err(RecvTimeoutError::Disconnected) => return,
        };
        if let Some(ToBoard::Load) = wish {
            let done = crate::load::load(None, false, to, iface.as_deref());
            post.send(Event::Loaded(done.map(|_| ())));
            continue;
        }
        if board.is_none() {
            match Board::find(to, iface.as_deref()) {
                Ok(b) => board = Some(b),
                Err(e) => {
                    if let Some(ToBoard::Send(..)) = wish {
                        post.send(Event::SendError(e.to_string()));
                    }
                    post.send(Event::BoardError(e.to_string()));
                    continue;
                }
            }
        }
        let b = board.as_mut().unwrap();
        match wish {
            Some(ToBoard::Send(frame, now)) => match b.upload(&frame, now) {
                Ok(_) => post.send(Event::Sent),
                Err(e) => post.send(Event::SendError(e.to_string())),
            },
            Some(ToBoard::Now) => {
                let _ = b.show_now(); // a failure shows in the status below
            }
            Some(ToBoard::Load) | None => {}
        }
        match b.status() {
            Ok(r) => post.send(Event::Board(r)),
            Err(e) => {
                post.send(Event::BoardError(e.to_string()));
                board = None;
            }
        }
    }
}

struct App {
    settings: Settings,
    name: String,
    frame: Option<Vec<u8>>,
    texture: Option<egui::TextureHandle>,
    board: Result<Reply, String>,
    sending: bool,
    loading: bool,
    /// result of the last action, and whether it is an error
    note: Option<(String, bool)>,
    converting: bool,
    choosing: bool,
    to_picture: Sender<ToPicture>,
    to_board: Sender<ToBoard>,
    events: Receiver<Event>,
    chosen: (Sender<Option<PathBuf>>, Receiver<Option<PathBuf>>),
}

impl App {
    fn new(ctx: &egui::Context, file: Option<PathBuf>, to: Option<SocketAddr>, iface: Option<String>) -> Self {
        let (tx, events) = channel();
        let post = Post(tx, ctx.clone());
        let (to_picture, picture_rx) = channel();
        let (to_board, board_rx) = channel();
        let p = post.clone();
        thread::spawn(move || picture_thread(picture_rx, p));
        thread::spawn(move || board_thread(board_rx, post, to, iface));
        let mut app = App {
            settings: Settings { scale: Scale::Fit, turns: 0 },
            name: String::new(),
            frame: None,
            texture: None,
            board: Err("Looking for the board".into()),
            sending: false,
            loading: false,
            note: None,
            converting: false,
            choosing: false,
            to_picture,
            to_board,
            events,
            chosen: channel(),
        };
        if let Some(f) = file {
            app.load(f);
        }
        app
    }

    fn load(&mut self, path: PathBuf) {
        self.note = None;
        self.converting = true;
        let _ = self.to_picture.send(ToPicture::Load(path));
    }

    fn choose(&mut self, ctx: &egui::Context) {
        self.choosing = true;
        let (tx, ctx) = (self.chosen.0.clone(), ctx.clone());
        thread::spawn(move || {
            let file = rfd::FileDialog::new()
                .add_filter("Images", &["png", "jpg", "jpeg", "gif", "bmp", "webp", "tif", "tiff"])
                .pick_file();
            let _ = tx.send(file);
            ctx.request_repaint();
        });
    }

    fn take_events(&mut self, ctx: &egui::Context) {
        if let Ok(file) = self.chosen.1.try_recv() {
            self.choosing = false;
            if let Some(f) = file {
                self.load(f);
            }
        }
        while let Ok(e) = self.events.try_recv() {
            match e {
                Event::Picture(name, frame, preview) => {
                    self.converting = false;
                    self.name = name;
                    self.frame = Some(frame);
                    let size = [WIDTH as usize, HEIGHT as usize];
                    let image = egui::ColorImage::from_rgb(size, preview.as_raw());
                    self.texture = Some(ctx.load_texture("preview", image, egui::TextureOptions::LINEAR));
                }
                Event::PictureError(e) => {
                    self.converting = false;
                    self.note = Some((e, true));
                }
                Event::Board(r) => self.board = Ok(r),
                Event::BoardError(e) => self.board = Err(e),
                Event::Sent => {
                    self.sending = false;
                    self.note = Some(("Sent".into(), false));
                }
                Event::Loaded(r) => {
                    self.loading = false;
                    self.note = Some(match r {
                        Ok(()) => ("The program runs".into(), false),
                        Err(e) => (format!("Not loaded: {e}"), true),
                    });
                }
                Event::SendError(e) => {
                    self.sending = false;
                    self.note = Some((format!("Not sent: {e}"), true));
                }
            }
        }
    }

    fn controls(&mut self, ui: &mut egui::Ui) {
        ui.add_space(8.0);
        ui.horizontal_wrapped(|ui| {
            if ui.add_enabled(!self.choosing, egui::Button::new("Open image…")).clicked() {
                let ctx = ui.ctx().clone();
                self.choose(&ctx);
            }
            ui.separator();
            let old = self.settings;
            ui.selectable_value(&mut self.settings.scale, Scale::Fit, "Fit")
                .on_hover_text("Show the whole image, with white borders");
            ui.selectable_value(&mut self.settings.scale, Scale::Fill, "Fill")
                .on_hover_text("Fill the whole panel and cut off the edges");
            if ui.button("Rotate").on_hover_text("A quarter turn clockwise").clicked() {
                self.settings.turns = (self.settings.turns + 1) % 4;
            }
            if old != self.settings {
                self.converting = self.frame.is_some();
                let _ = self.to_picture.send(ToPicture::Set(self.settings));
            }
            ui.separator();
            let ready = self.frame.is_some() && !self.converting && !self.sending && self.board.is_ok();
            let send = egui::Button::new(RichText::new("Send").strong());
            if ui.add_enabled(ready, send).on_hover_text("The panel shows it once 3 minutes have passed since the last image").clicked()
                && let Some(frame) = &self.frame
            {
                self.sending = true;
                self.note = None;
                let _ = self.to_board.send(ToBoard::Send(frame.clone(), false));
            }
            let waiting = matches!(&self.board, Ok(r) if r.panel == Panel::Waiting);
            if ui.add_enabled(waiting, egui::Button::new("Show now"))
                .on_hover_text("Skip the 3 minutes. The maker of the panel advises against doing this often")
                .clicked()
            {
                let _ = self.to_board.send(ToBoard::Now);
            }
            if self.board.is_err() || self.loading {
                let load = ui.add_enabled(!self.loading, egui::Button::new("Load program"));
                if load.on_hover_text("After a power-off: load the board's program over the USB cable").clicked() {
                    self.loading = true;
                    self.note = Some(("Loading the program over USB, about 10 s".into(), false));
                    let _ = self.to_board.send(ToBoard::Load);
                }
            }
            if self.converting || self.sending || self.loading {
                ui.spinner();
            } else {
                ui.label(&self.name);
            }
        });
        ui.add_space(8.0);
    }

    fn status(&self, ui: &mut egui::Ui) {
        let red = ui.visuals().error_fg_color;
        ui.add_space(6.0);
        match &self.board {
            Ok(r) if r.error != 0 && r.panel == Panel::Idle => ui.colored_label(red, crate::describe(r)),
            Ok(r) => ui.label(crate::describe(r)),
            Err(e) => ui.colored_label(red, format!("Not connected: {e}")),
        };
        if let Some((text, error)) = &self.note {
            if *error { ui.colored_label(red, text) } else { ui.label(text) };
        }
        ui.add_space(6.0);
    }

    fn picture(&self, ui: &mut egui::Ui) {
        ui.centered_and_justified(|ui| match &self.texture {
            Some(t) => {
                ui.add(egui::Image::new(t).shrink_to_fit().maintain_aspect_ratio(true));
            }
            None => {
                ui.label(RichText::new("Drop an image here or choose Open image…").size(18.0));
            }
        });
        if ui.input(|i| !i.raw.hovered_files.is_empty()) {
            ui.painter().rect_filled(ui.clip_rect(), 0.0, Color32::from_black_alpha(90));
        }
    }
}

impl eframe::App for App {
    fn ui(&mut self, ui: &mut egui::Ui, _frame: &mut eframe::Frame) {
        let ctx = ui.ctx().clone();
        self.take_events(&ctx);
        if let Some(path) = ctx.input(|i| i.raw.dropped_files.first().map(|f| f.path().to_path_buf())) {
            self.load(path);
        }
        egui::Panel::top("controls").show(ui, |ui| self.controls(ui));
        egui::Panel::bottom("status").show(ui, |ui| self.status(ui));
        egui::CentralPanel::default().show(ui, |ui| self.picture(ui));
    }
}

pub fn run(file: Option<PathBuf>, to: Option<SocketAddr>, iface: Option<String>) -> Result<(), String> {
    let options = eframe::NativeOptions {
        viewport: egui::ViewportBuilder::default()
            .with_title("E-ink display")
            .with_inner_size([860.0, 640.0])
            .with_min_inner_size([480.0, 380.0]),
        ..Default::default()
    };
    eframe::run_native("eink", options, Box::new(|cc| Ok(Box::new(App::new(&cc.egui_ctx, file, to, iface)))))
        .map_err(|e| e.to_string())
}
