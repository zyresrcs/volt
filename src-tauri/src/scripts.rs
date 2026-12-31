//! Script folder: lists, reads, saves and deletes the user's Lua scripts. Every script Volt saves ends up here.
//!
//! Folder resolution: `VOLT_SCRIPTS_DIR` -> `<folder of volt.exe>\scripts` -> `F:\Projects\L4D2Lua\scripts` (development machine) -> `%LOCALAPPDATA%\Volt\scripts` (created on first use).
//! `read_script` only ever opens a plain file name inside that folder (no separators, no `..`), at most 1 MiB.

use serde::Serialize;
use std::path::PathBuf;

const MAX_SCRIPT_BYTES: u64 = 1 << 20;

fn scripts_dir() -> Option<PathBuf> {
    if let Some(p) = std::env::var_os("VOLT_SCRIPTS_DIR") {
        let p = PathBuf::from(p);
        if p.is_dir() {
            return Some(p);
        }
    }
    if let Ok(exe) = std::env::current_exe() {
        if let Some(dir) = exe.parent() {
            let local = dir.join("scripts");
            if local.is_dir() {
                return Some(local);
            }
        }
    }
    let fallback = PathBuf::from(r"F:\Projects\L4D2Lua\scripts");
    if fallback.is_dir() {
        return Some(fallback);
    }
    // installed copy: a per-user folder, created on first use
    let user = PathBuf::from(std::env::var_os("LOCALAPPDATA")?).join("Volt").join("scripts");
    std::fs::create_dir_all(&user).ok()?;
    Some(user)
}

fn is_lua(name: &str) -> bool {
    let lower = name.to_ascii_lowercase();
    lower.ends_with(".lua") || lower.ends_with(".luau")
}

#[derive(Serialize)]
pub struct ScriptInfo {
    name: String,
    size: u64,
}

#[tauri::command]
pub fn list_scripts() -> Result<Vec<ScriptInfo>, String> {
    let dir = scripts_dir().ok_or_else(|| "Scripts folder not found (set VOLT_SCRIPTS_DIR).".to_string())?;
    let mut out: Vec<ScriptInfo> = std::fs::read_dir(&dir)
        .map_err(|e| format!("Could not read {}: {e}", dir.display()))?
        .filter_map(|entry| {
            let entry = entry.ok()?;
            let meta = entry.metadata().ok()?;
            let name = entry.file_name().to_string_lossy().into_owned();
            (meta.is_file() && is_lua(&name)).then(|| ScriptInfo { name, size: meta.len() })
        })
        .collect();
    out.sort_by(|a, b| a.name.to_ascii_lowercase().cmp(&b.name.to_ascii_lowercase()));
    Ok(out)
}

#[tauri::command]
pub fn read_script(name: String) -> Result<String, String> {
    if name.is_empty() || name.contains(['/', '\\', ':']) || name.contains("..") || !is_lua(&name) {
        return Err("Invalid script name.".into());
    }
    let dir = scripts_dir().ok_or_else(|| "Scripts folder not found (set VOLT_SCRIPTS_DIR).".to_string())?;
    let path = dir.join(&name);
    let meta = std::fs::metadata(&path).map_err(|e| format!("{name}: {e}"))?;
    if !meta.is_file() {
        return Err(format!("{name} is not a file."));
    }
    if meta.len() > MAX_SCRIPT_BYTES {
        return Err(format!("{name} is larger than 1 MB."));
    }
    std::fs::read_to_string(&path).map_err(|e| format!("{name}: {e}"))
}

fn checked_name(name: &str) -> Result<String, String> {
    let name = name.trim();
    if name.is_empty() || name.len() > 100 || name.contains(['/', '\\', ':', '*', '?', '"', '<', '>', '|']) || name.contains("..") || name.starts_with('.') {
        return Err("Invalid script name.".into());
    }
    Ok(if is_lua(name) { name.to_string() } else { format!("{name}.lua") })
}

/// Writes `content` to `<scripts folder>\<name>` (".lua" is appended when missing). Returns the stored file name.
/// With `overwrite = false` an existing file is refused so the UI can ask first.
#[tauri::command]
pub fn save_script(name: String, content: String, overwrite: bool) -> Result<String, String> {
    let name = checked_name(&name)?;
    if content.len() as u64 > MAX_SCRIPT_BYTES {
        return Err("Script is larger than 1 MB.".into());
    }
    let dir = scripts_dir().ok_or_else(|| "Scripts folder not found (set VOLT_SCRIPTS_DIR).".to_string())?;
    let path = dir.join(&name);
    if path.exists() && !overwrite {
        return Err("EXISTS".into());
    }
    std::fs::write(&path, content).map_err(|e| format!("{name}: {e}"))?;
    Ok(name)
}

#[tauri::command]
pub fn delete_script(name: String) -> Result<(), String> {
    let name = checked_name(&name)?;
    let dir = scripts_dir().ok_or_else(|| "Scripts folder not found (set VOLT_SCRIPTS_DIR).".to_string())?;
    std::fs::remove_file(dir.join(&name)).map_err(|e| format!("{name}: {e}"))?;
    let mut c = read_categories();
    if c.map.remove(&name).is_some() {
        let _ = write_categories(&c);
    }
    let mut list = read_autoload();
    let before = list.len();
    list.retain(|x| x != &name);
    if list.len() != before {
        let _ = write_autoload(&list);
    }
    Ok(())
}

#[tauri::command]
pub fn scripts_path() -> Result<String, String> {
    scripts_dir().map(|p| p.display().to_string()).ok_or_else(|| "Scripts folder not found.".to_string())
}

fn local_appdata() -> Result<PathBuf, String> {
    std::env::var_os("LOCALAPPDATA").map(PathBuf::from).ok_or_else(|| "LOCALAPPDATA is not set.".to_string())
}

fn autoload_path() -> Result<PathBuf, String> {
    let dir = local_appdata()?.join("L4D2Lua");
    std::fs::create_dir_all(&dir).map_err(|e| e.to_string())?;
    Ok(dir.join("autoload.txt"))
}

fn categories_path() -> Result<PathBuf, String> {
    let dir = local_appdata()?.join("Volt");
    std::fs::create_dir_all(&dir).map_err(|e| e.to_string())?;
    Ok(dir.join("categories.json"))
}

fn read_autoload() -> Vec<String> {
    let Ok(path) = autoload_path() else { return Vec::new() };
    let Ok(text) = std::fs::read_to_string(path) else { return Vec::new() };
    text.lines().map(|l| l.trim().to_string()).filter(|l| !l.is_empty() && !l.starts_with('#')).collect()
}

fn write_autoload(list: &[String]) -> Result<(), String> {
    let mut text = String::from("# scripts that load by themselves (one file name per line, in this order); edit here, in Volt or in the menu Autoload tab\n");
    for name in list {
        text.push_str(name);
        text.push('\n');
    }
    std::fs::write(autoload_path()?, text).map_err(|e| e.to_string())
}

#[derive(Serialize, serde::Deserialize, Default, Clone)]
pub struct Categories {
    #[serde(default)]
    cats: Vec<String>,
    #[serde(default)]
    map: std::collections::BTreeMap<String, String>,
}

fn read_categories() -> Categories {
    let Ok(path) = categories_path() else { return Categories::default() };
    let Ok(text) = std::fs::read_to_string(path) else { return Categories::default() };
    serde_json::from_str(&text).unwrap_or_default()
}

fn write_categories(c: &Categories) -> Result<(), String> {
    let text = serde_json::to_string_pretty(c).map_err(|e| e.to_string())?;
    std::fs::write(categories_path()?, text).map_err(|e| e.to_string())
}

#[derive(Serialize)]
pub struct ScriptMeta {
    categories: Categories,
    autoload: Vec<String>,
}

/// Categories (Volt's own file) and the autoload list (the file the host reads) in one call.
#[tauri::command]
pub fn script_meta() -> Result<ScriptMeta, String> {
    let mut categories = read_categories();
    // first run: the scripts of the script kit go to "Main"
    if !categories_path().map(|p| p.exists()).unwrap_or(true) {
        for name in ["antiaim", "autoclicker", "bhop", "chatspy", "esp", "hitlog", "misc", "rapidfire", "silentaim", "spammessage", "speedhack", "stealnames", "thirdperson", "triggerbot", "zmenu"] {
            categories.map.insert(format!("{name}.lua"), "Main".to_string());
        }
        categories.cats.push("Main".to_string());
        let _ = write_categories(&categories);
    }
    Ok(ScriptMeta { categories, autoload: read_autoload() })
}

/// `category` empty = no category. A new category name is remembered even when it has no script yet.
#[tauri::command]
pub fn set_category(name: String, category: String) -> Result<(), String> {
    let name = checked_name(&name)?;
    let category = category.trim().to_string();
    if category.len() > 40 {
        return Err("Category name is too long.".into());
    }
    let mut c = read_categories();
    if category.is_empty() {
        c.map.remove(&name);
    } else {
        if !c.cats.contains(&category) {
            c.cats.push(category.clone());
        }
        c.map.insert(name, category);
    }
    write_categories(&c)
}

#[tauri::command]
pub fn create_category(category: String) -> Result<(), String> {
    let category = category.trim().to_string();
    if category.is_empty() || category.len() > 40 {
        return Err("Invalid category name.".into());
    }
    let mut c = read_categories();
    if !c.cats.contains(&category) {
        c.cats.push(category);
    }
    write_categories(&c)
}

#[tauri::command]
pub fn delete_category(category: String) -> Result<(), String> {
    let mut c = read_categories();
    c.cats.retain(|x| x != &category);
    c.map.retain(|_, v| v != &category);
    write_categories(&c)
}

#[tauri::command]
pub fn set_autoload(name: String, on: bool) -> Result<(), String> {
    let name = checked_name(&name)?;
    let mut list = read_autoload();
    list.retain(|x| x != &name);
    if on {
        list.push(name);
    }
    write_autoload(&list)
}

fn dir_or_err() -> Result<PathBuf, String> {
    scripts_dir().ok_or_else(|| "Scripts folder not found (set VOLT_SCRIPTS_DIR).".to_string())
}

/// Renames a script and moves its category and autoload entry with it.
#[tauri::command]
pub fn rename_script(name: String, new_name: String) -> Result<String, String> {
    let old = checked_name(&name)?;
    let new = checked_name(&new_name)?;
    if old == new {
        return Ok(new);
    }
    let dir = dir_or_err()?;
    if dir.join(&new).exists() {
        return Err("EXISTS".into());
    }
    std::fs::rename(dir.join(&old), dir.join(&new)).map_err(|e| format!("{old}: {e}"))?;
    let mut c = read_categories();
    if let Some(cat) = c.map.remove(&old) {
        c.map.insert(new.clone(), cat);
        let _ = write_categories(&c);
    }
    let mut list = read_autoload();
    if let Some(pos) = list.iter().position(|x| x == &old) {
        list[pos] = new.clone();
        let _ = write_autoload(&list);
    }
    Ok(new)
}

#[tauri::command]
pub fn duplicate_script(name: String) -> Result<String, String> {
    let name = checked_name(&name)?;
    let dir = dir_or_err()?;
    let stem = name.trim_end_matches(".lua").trim_end_matches(".luau").to_string();
    let mut copy = format!("{stem}_copy.lua");
    let mut n = 2;
    while dir.join(&copy).exists() {
        copy = format!("{stem}_copy{n}.lua");
        n += 1;
    }
    std::fs::copy(dir.join(&name), dir.join(&copy)).map_err(|e| format!("{name}: {e}"))?;
    let mut c = read_categories();
    if let Some(cat) = c.map.get(&name).cloned() {
        c.map.insert(copy.clone(), cat);
        let _ = write_categories(&c);
    }
    Ok(copy)
}
