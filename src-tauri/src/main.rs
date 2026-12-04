// Windows desktop shell (Tauri): opens PDFs passed by "Open with", one window per document.
#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

use std::{
    collections::HashMap,
    fs,
    path::{Path, PathBuf},
    sync::{
        atomic::{AtomicU32, Ordering},
        Mutex,
    },
    time::{SystemTime, UNIX_EPOCH},
};

use percent_encoding::percent_decode_str;
use serde::Serialize;
use tauri::{
    ipc::{InvokeBody, Request, Response},
    AppHandle, Manager, State, Theme, WebviewUrl, WebviewWindow, WebviewWindowBuilder, WindowEvent,
};
use tauri_plugin_dialog::{DialogExt, MessageDialogButtons, MessageDialogKind};

/// A document on its way into a window.
enum Pending {
    Path(PathBuf),
    Dropped { name: String, bytes: Vec<u8> },
}

#[derive(Default)]
struct Entry {
    pending: Option<Pending>,
    bytes: Option<Vec<u8>>,
    has_doc: bool,
    dirty: bool,
    ready: bool,
}

#[derive(Default)]
struct Windows {
    list: Mutex<HashMap<String, Entry>>,
    next: AtomicU32,
}

#[derive(Serialize)]
struct FileInfo {
    name: String,
    path: String,
    error: Option<String>,
}

fn pdf_args(argv: &[String], cwd: &Path) -> Vec<PathBuf> {
    argv.iter()
        .skip(1)
        .filter(|a| !a.starts_with('-') && a.to_lowercase().ends_with(".pdf"))
        .map(|a| cwd.join(a))
        .filter(|p| p.exists())
        .collect()
}

fn create_window(app: &AppHandle, pending: Option<Pending>) -> tauri::Result<()> {
    let state = app.state::<Windows>();
    let id = state.next.fetch_add(1, Ordering::SeqCst) + 1;
    let label = format!("w{id}");
    let stamp = SystemTime::now().duration_since(UNIX_EPOCH).map(|d| d.as_millis()).unwrap_or(0);
    // the first window of a run clears documents left over from the previous run
    let fresh = if id == 1 { "&fresh=1" } else { "" };
    let url = format!("pdf-editor.html?win={stamp:x}-{id}{fresh}#edit");

    let entry = Entry { has_doc: pending.is_some(), pending, ..Entry::default() };
    state.list.lock().unwrap().insert(label.clone(), entry);

    WebviewWindowBuilder::new(app, &label, WebviewUrl::App(url.into()))
        .title("PDF Tools")
        .inner_size(1200.0, 860.0)
        .min_inner_size(480.0, 360.0)
        .initialization_script(include_str!("bridge.js"))
        // leaves drag and drop to the page, which reorders and opens files itself
        .disable_drag_drop_handler()
        .on_navigation(|url| url.scheme() == "tauri" || url.host_str() == Some("tauri.localhost"))
        .build()?;
    Ok(())
}

fn focus(window: &WebviewWindow) {
    let _ = window.unminimize();
    let _ = window.set_focus();
}

/// Puts the document in a window that has none, otherwise in a new window.
fn open_document(app: &AppHandle, pending: Pending) {
    let state = app.state::<Windows>();
    let free = {
        let mut list = state.list.lock().unwrap();
        match list.iter_mut().find(|(_, e)| e.ready && !e.has_doc) {
            Some((label, entry)) => {
                entry.has_doc = true;
                entry.pending = Some(pending);
                Ok(label.clone())
            }
            None => Err(pending),
        }
    };
    match free {
        Ok(label) => {
            if let Some(window) = app.get_webview_window(&label) {
                let _ = window.eval("window.__fileWaiting?.()");
                focus(&window);
            }
        }
        Err(pending) => {
            let _ = create_window(app, Some(pending));
        }
    }
}

fn file_name(path: &Path) -> String {
    path.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default()
}

fn header(request: &Request, key: &str) -> String {
    request
        .headers()
        .get(key)
        .and_then(|v| v.to_str().ok())
        .map(|v| percent_decode_str(v).decode_utf8_lossy().into_owned())
        .unwrap_or_default()
}

fn body(request: &Request) -> Result<Vec<u8>, String> {
    match request.body() {
        InvokeBody::Raw(bytes) => Ok(bytes.clone()),
        InvokeBody::Json(value) => value
            .as_array()
            .and_then(|a| a.iter().map(|n| n.as_u64().map(|n| n as u8)).collect())
            .ok_or_else(|| "no file contents received".into()),
    }
}

#[tauri::command]
async fn take_file(window: WebviewWindow, state: State<'_, Windows>) -> Result<Option<FileInfo>, ()> {
    let pending = state.list.lock().unwrap().get_mut(window.label()).and_then(|e| e.pending.take());
    let Some(pending) = pending else { return Ok(None) };
    let (name, path, bytes) = match pending {
        Pending::Dropped { name, bytes } => (name, String::new(), Ok(bytes)),
        Pending::Path(p) => (file_name(&p), p.to_string_lossy().into_owned(), fs::read(&p)),
    };
    let error = match bytes {
        Ok(bytes) => {
            if let Some(entry) = state.list.lock().unwrap().get_mut(window.label()) {
                entry.bytes = Some(bytes);
            }
            None
        }
        Err(err) => Some(format!("Could not read {name}: {err}")),
    };
    Ok(Some(FileInfo { name, path, error }))
}

#[tauri::command]
async fn take_bytes(window: WebviewWindow, state: State<'_, Windows>) -> Result<Response, ()> {
    let bytes = state.list.lock().unwrap().get_mut(window.label()).and_then(|e| e.bytes.take());
    Ok(Response::new(bytes.unwrap_or_default()))
}

#[tauri::command]
fn status(window: WebviewWindow, state: State<'_, Windows>, has_doc: bool, dirty: bool) {
    if let Some(entry) = state.list.lock().unwrap().get_mut(window.label()) {
        entry.has_doc = has_doc || entry.pending.is_some();
        entry.dirty = dirty;
        entry.ready = true;
    }
}

/// Keeps the title bar and system dialogs in the same mode as the page.
#[tauri::command]
fn theme(window: WebviewWindow, dark: bool) {
    let _ = window.set_theme(Some(if dark { Theme::Dark } else { Theme::Light }));
}

#[tauri::command]
async fn pick_files(app: AppHandle, window: WebviewWindow) {
    let picked = app.dialog().file().set_parent(&window).add_filter("PDF", &["pdf"]).blocking_pick_files();
    for file in picked.unwrap_or_default() {
        if let Ok(path) = file.into_path() {
            open_document(&app, Pending::Path(path));
        }
    }
}

#[tauri::command]
async fn open_dropped(app: AppHandle, request: Request<'_>) -> Result<(), String> {
    let name = header(&request, "name");
    let bytes = body(&request)?;
    open_document(&app, Pending::Dropped { name, bytes });
    Ok(())
}

#[tauri::command]
async fn save_pdf(app: AppHandle, window: WebviewWindow, request: Request<'_>) -> Result<Option<String>, String> {
    let name = header(&request, "name");
    let source = header(&request, "source");
    let bytes = body(&request)?;
    let folder = Path::new(&source)
        .parent()
        .filter(|p| !p.as_os_str().is_empty())
        .map(Path::to_path_buf)
        .or_else(|| app.path().document_dir().ok());

    let mut dialog = app.dialog().file().set_parent(&window).add_filter("PDF", &["pdf"]).set_file_name(file_name(Path::new(&name)));
    if let Some(folder) = folder {
        dialog = dialog.set_directory(folder);
    }
    let Some(chosen) = dialog.blocking_save_file() else { return Ok(None) };
    let path = chosen.into_path().map_err(|e| e.to_string())?;
    fs::write(&path, bytes).map_err(|e| e.to_string())?;
    Ok(Some(file_name(&path)))
}

#[tauri::command]
fn open_external(url: String) {
    let lower = url.to_lowercase();
    if ["http:", "https:", "mailto:"].iter().any(|s| lower.starts_with(s)) {
        let _ = open::that_detached(url);
    }
}

#[tauri::command]
async fn window_action(app: AppHandle, window: WebviewWindow, action: String) {
    match action.as_str() {
        "close" => {
            let _ = window.close();
        }
        "new" => {
            let _ = create_window(&app, None);
        }
        "fullscreen" => {
            let _ = window.set_fullscreen(!window.is_fullscreen().unwrap_or(false));
        }
        _ => {}
    }
}

fn main() {
    tauri::Builder::default()
        .plugin(tauri_plugin_single_instance::init(|app, argv, cwd| {
            let (app, files) = (app.clone(), pdf_args(&argv, Path::new(&cwd)));
            // creating a window inside this callback can deadlock on Windows
            std::thread::spawn(move || {
                if files.is_empty() {
                    let _ = create_window(&app, None);
                }
                for file in files {
                    open_document(&app, Pending::Path(file));
                }
            });
        }))
        .plugin(tauri_plugin_dialog::init())
        .manage(Windows::default())
        .invoke_handler(tauri::generate_handler![
            take_file, take_bytes, status, theme, pick_files, open_dropped, save_pdf, open_external, window_action
        ])
        .on_window_event(|window, event| match event {
            WindowEvent::CloseRequested { api, .. } => {
                let state = window.state::<Windows>();
                let dirty = state.list.lock().unwrap().get(window.label()).is_some_and(|e| e.dirty);
                if !dirty {
                    return;
                }
                api.prevent_close();
                let window = window.clone();
                window
                    .dialog()
                    .message("Edits that have not been saved will be lost.")
                    .title("Close without saving your changes?")
                    .kind(MessageDialogKind::Warning)
                    .parent(&window)
                    .buttons(MessageDialogButtons::OkCancelCustom("Close without saving".into(), "Cancel".into()))
                    .show({
                        let window = window.clone();
                        move |close| {
                            if close {
                                let _ = window.destroy();
                            }
                        }
                    });
            }
            WindowEvent::Destroyed => {
                window.state::<Windows>().list.lock().unwrap().remove(window.label());
            }
            _ => {}
        })
        .setup(|app| {
            let argv: Vec<String> = std::env::args().collect();
            let files = pdf_args(&argv, &std::env::current_dir().unwrap_or_default());
            if files.is_empty() {
                create_window(app.handle(), None)?;
            }
            for file in files {
                create_window(app.handle(), Some(Pending::Path(file)))?;
            }
            Ok(())
        })
        .run(tauri::generate_context!())
        .expect("could not start PDF Tools");
}
