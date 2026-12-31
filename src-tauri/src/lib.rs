mod bridge;
mod scripts;

use tauri::Manager;

#[cfg_attr(mobile, tauri::mobile_entry_point)]
pub fn run() {
    tauri::Builder::default()
        .plugin(tauri_plugin_opener::init())
        .setup(|app| {
            bridge::start(app.handle().clone());
            let _ = app.get_webview_window("main");
            Ok(())
        })
        .invoke_handler(tauri::generate_handler![
            bridge::inject,
            bridge::execute_script,
            bridge::reset_lua,
            bridge::bridge_connected,
            bridge::unload,
            scripts::list_scripts,
            scripts::read_script,
            scripts::save_script,
            scripts::delete_script,
            scripts::scripts_path,
            scripts::script_meta,
            scripts::set_category,
            scripts::create_category,
            scripts::delete_category,
            scripts::set_autoload,
            scripts::rename_script,
            scripts::duplicate_script
        ])
        .run(tauri::generate_context!())
        .expect("error while running tauri application");
}
