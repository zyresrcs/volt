//! Bridge between Volt and the Lua host running inside left4dead2.exe.
//!
//! The game-side DLL listens on 127.0.0.1 (ephemeral port) and writes `%LOCALAPPDATA%\L4D2Lua\session.json`
//! with `{port, token, pid}`. This module reads that file, connects, authenticates and then speaks
//! one-JSON-object-per-line in both directions. Everything the game says is forwarded to the UI as events:
//!   volt-status  {connected}                      volt-message {level, text}
//!   volt-state   {ingame, maxclients, local}      volt-result  {id, ok, err}
//!
//! `inject` only ever targets a left4dead2.exe that was started with `-insecure` (offline / self-hosted).

use serde_json::{json, Value};
use std::io::{BufRead, BufReader, Write};
use std::net::{SocketAddr, TcpStream};
use std::os::windows::process::CommandExt;
use std::path::PathBuf;
use std::process::Command;
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::Mutex;
use std::thread;
use std::time::Duration;
use tauri::{AppHandle, Emitter};

const CREATE_NO_WINDOW: u32 = 0x0800_0000;
const MAX_SCRIPT_BYTES: usize = 1 << 20;

static WRITER: Mutex<Option<TcpStream>> = Mutex::new(None);
static NEXT_ID: AtomicU64 = AtomicU64::new(1);

fn session_path() -> Option<PathBuf> {
    let base = std::env::var_os("LOCALAPPDATA")?;
    Some(PathBuf::from(base).join("L4D2Lua").join("session.json"))
}

fn read_session() -> Option<(u16, String)> {
    let text = std::fs::read_to_string(session_path()?).ok()?;
    let v: Value = serde_json::from_str(&text).ok()?;
    Some((v.get("port")?.as_u64()? as u16, v.get("token")?.as_str()?.to_string()))
}

/// Reads the game's own PID out of the same session file (written by the host DLL), for `unload(true)`.
fn read_session_pid() -> Option<u32> {
    let text = std::fs::read_to_string(session_path()?).ok()?;
    let v: Value = serde_json::from_str(&text).ok()?;
    Some(v.get("pid")?.as_u64()? as u32)
}

fn send_line(v: &Value) -> Result<(), String> {
    let mut guard = WRITER.lock().map_err(|_| "bridge lock poisoned".to_string())?;
    let stream = guard.as_mut().ok_or_else(|| "Not attached to the game. Press Inject first.".to_string())?;
    let mut line = v.to_string();
    line.push('\n');
    stream.write_all(line.as_bytes()).map_err(|e| {
        *guard = None;
        format!("Connection to the game was lost: {e}")
    })
}

fn emit_message(app: &AppHandle, level: &str, text: &str) {
    let _ = app.emit("volt-message", json!({ "level": level, "text": text }));
}

fn session_loop(app: AppHandle) {
    loop {
        if let Some((port, token)) = read_session() {
            let addr: SocketAddr = ([127, 0, 0, 1], port).into();
            if let Ok(stream) = TcpStream::connect_timeout(&addr, Duration::from_millis(500)) {
                run_connection(&app, stream, &token);
            }
        }
        thread::sleep(Duration::from_millis(1000));
    }
}

fn run_connection(app: &AppHandle, stream: TcpStream, token: &str) {
    let _ = stream.set_nodelay(true);
    let Ok(writer) = stream.try_clone() else { return };
    if let Ok(mut g) = WRITER.lock() {
        *g = Some(writer);
    }
    if send_line(&json!({ "t": "auth", "token": token })).is_err() {
        return;
    }
    let mut announced = false;
    let reader = BufReader::new(stream);
    for line in reader.lines() {
        let Ok(line) = line else { break };
        let Ok(v) = serde_json::from_str::<Value>(&line) else { continue };
        match v.get("t").and_then(Value::as_str).unwrap_or("") {
            "hello" => {
                announced = true;
                let _ = app.emit("volt-status", json!({ "connected": true }));
                emit_message(app, "success", &format!("Attached to the game (Lua {}).", v.get("lua").and_then(Value::as_str).unwrap_or("?")));
            }
            "print" => {
                let level = v.get("level").and_then(Value::as_str).unwrap_or("info");
                let text = v.get("text").and_then(Value::as_str).unwrap_or("");
                emit_message(app, level, text);
            }
            "result" => {
                let _ = app.emit("volt-result", v.clone());
            }
            "state" => {
                let _ = app.emit("volt-state", v.clone());
            }
            _ => {}
        }
    }
    if let Ok(mut g) = WRITER.lock() {
        *g = None;
    }
    if announced {
        let _ = app.emit("volt-status", json!({ "connected": false }));
        emit_message(app, "warn", "Disconnected from the game.");
    }
}

/// Starts the background connector. Safe to call once at startup.
pub fn start(app: AppHandle) {
    thread::spawn(move || session_loop(app));
}

#[tauri::command]
pub fn bridge_connected() -> bool {
    WRITER.lock().map(|g| g.is_some()).unwrap_or(false)
}

#[tauri::command]
pub fn execute_script(code: String) -> Result<u64, String> {
    if code.trim().is_empty() {
        return Err("Nothing to run.".into());
    }
    if code.len() > MAX_SCRIPT_BYTES {
        return Err("Script is larger than 1 MB.".into());
    }
    let id = NEXT_ID.fetch_add(1, Ordering::Relaxed);
    send_line(&json!({ "t": "run", "id": id, "code": code }))?;
    Ok(id)
}

#[tauri::command]
pub fn reset_lua() -> Result<(), String> {
    send_line(&json!({ "t": "reset" }))
}

/// Unloads the host DLL from the game (same effect as typing `l4d2menu unload` in the game's own console).
/// With `quit_game: true`, also force-closes left4dead2.exe itself, via `taskkill` on the PID the host DLL
/// already wrote to session.json — not by calling into the engine from inside the DLL (that would need a
/// verified calling convention for an engine "quit" command this project hasn't tested live; killing the
/// process from the outside needs no such guess and cannot leave the game in a bad state, since the whole
/// process is torn down by Windows regardless of what the DLL's own cleanup did or didn't finish).
#[tauri::command]
pub fn unload(quit_game: bool) -> Result<(), String> {
    let unload_result = send_line(&json!({ "t": "unload" }));
    if quit_game {
        if let Some(pid) = read_session_pid() {
            let _ = Command::new("taskkill")
                .args(["/PID", &pid.to_string(), "/F"])
                .creation_flags(CREATE_NO_WINDOW)
                .output();
        }
        Ok(())
    } else {
        unload_result
    }
}

fn host_dir() -> PathBuf {
    if let Some(p) = std::env::var_os("VOLT_HOST_DIR") {
        return PathBuf::from(p);
    }
    if let Ok(exe) = std::env::current_exe() {
        if let Some(dir) = exe.parent() {
            let local = dir.join("host");
            if local.join("menu.dll").exists() {
                return local;
            }
        }
    }
    PathBuf::from(r"F:\Projects\L4D2Lua\menu\out")
}

struct GameProc {
    pid: u32,
}

fn find_game() -> Result<Vec<GameProc>, String> {
    let script = "Get-CimInstance -ClassName Win32_Process | Where-Object { $_.Name -eq 'left4dead2.exe' } | Select-Object ProcessId,CommandLine | ConvertTo-Json -Compress";
    let out = Command::new("powershell")
        .args(["-NoProfile", "-NonInteractive", "-Command", script])
        .creation_flags(CREATE_NO_WINDOW)
        .output()
        .map_err(|e| format!("Could not list processes: {e}"))?;
    let text = String::from_utf8_lossy(&out.stdout).trim().to_string();
    if text.is_empty() {
        return Ok(vec![]);
    }
    let v: Value = serde_json::from_str(&text).map_err(|e| format!("Unexpected process list: {e}"))?;
    let items: Vec<Value> = match v {
        Value::Array(a) => a,
        o @ Value::Object(_) => vec![o],
        _ => vec![],
    };
    Ok(items
        .iter()
        .filter_map(|p| {
            let pid = p.get("ProcessId")?.as_u64()? as u32;
            Some(GameProc { pid })
        })
        .collect())
}

#[tauri::command]
pub fn inject() -> Result<String, String> {
    if bridge_connected() {
        return Ok("Already attached.".into());
    }
    let procs = find_game()?;
    match procs.len() {
        0 => return Err("Left 4 Dead 2 is not running. Start it and load a map.".into()),
        1 => {}
        _ => return Err("More than one left4dead2.exe is running; close the extra ones.".into()),
    }
    let game = &procs[0];
    let dir = host_dir();
    let dll = dir.join("menu.dll");
    let injector = dir.join("injector.exe");
    if !dll.exists() || !injector.exists() {
        return Err(format!("Host files not found in {} (need menu.dll and injector.exe).", dir.display()));
    }
    let out = Command::new(&injector)
        .arg(game.pid.to_string())
        .arg(&dll)
        .arg("--confirm-insecure")
        .creation_flags(CREATE_NO_WINDOW)
        .output()
        .map_err(|e| format!("Could not start the injector: {e}"))?;
    let text = String::from_utf8_lossy(&out.stdout).trim().to_string();
    if !out.status.success() {
        return Err(format!("Injection failed: {}", if text.is_empty() { "unknown error".into() } else { text }));
    }
    Ok(format!("Injected into PID {}. Waiting for the host to start...", game.pid))
}
