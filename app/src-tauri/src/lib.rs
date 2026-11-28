use base64::Engine;
use serde::{Deserialize, Serialize};
use std::fs;
use std::path::{Path, PathBuf};
use std::process::Command;
use std::time::{SystemTime, UNIX_EPOCH};
use tauri::{AppHandle, Manager};
use tauri_plugin_dialog::DialogExt;

#[cfg(windows)]
use std::os::windows::process::CommandExt;

#[derive(Debug, Clone, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct RenderRequest {
    pub mode: String,
    pub format: String,
    #[serde(default)]
    pub image_path: String,
    #[serde(default)]
    pub obj_path: String,
    #[serde(default)]
    pub obj_yaw: f64,
    #[serde(default)]
    pub obj_pitch: f64,
    #[serde(default)]
    pub prompt_text: String,
    #[serde(default = "default_provider")]
    pub prompt_provider: String,
    #[serde(default)]
    pub raw_prompt: bool,
    #[serde(default = "default_scene")]
    pub scene_name: String,
    #[serde(default)]
    pub scene_closeup: bool,
    #[serde(default = "default_one")]
    pub scene_openness: f64,
    #[serde(default = "default_palette")]
    pub palette: String,
    #[serde(default = "default_dither")]
    pub dither: String,
    #[serde(default = "default_dot")]
    pub dot_scale: i32,
    #[serde(default = "default_one")]
    pub gamma: f64,
    #[serde(default)]
    pub border: bool,
    #[serde(default = "default_true")]
    pub glitch_accents: bool,
    #[serde(default = "default_true")]
    pub serpentine: bool,
    #[serde(default = "default_w")]
    pub width: i32,
    #[serde(default = "default_h")]
    pub height: i32,
    #[serde(default = "default_dpi")]
    pub dpi: i32,
    #[serde(default = "default_frames")]
    pub gif_frames: i32,
    #[serde(default = "default_fps")]
    pub gif_fps: i32,
}

fn default_provider() -> String { "auto".into() }
fn default_scene() -> String { "dungeon".into() }
fn default_palette() -> String { "marathon".into() }
fn default_dither() -> String { "modulation".into() }
fn default_one() -> f64 { 1.0 }
fn default_dot() -> i32 { 2 }
fn default_true() -> bool { true }
fn default_w() -> i32 { 2400 }
fn default_h() -> i32 { 3000 }
fn default_dpi() -> i32 { 300 }
fn default_frames() -> i32 { 24 }
fn default_fps() -> i32 { 12 }

#[derive(Debug, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct RenderResponse {
    pub data_url: String,
    pub byte_size: usize,
    pub width: i32,
    pub height: i32,
    pub suggested_name: String,
}

#[derive(Debug, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct ExportResponse {
    pub cancelled: bool,
    pub saved_path: Option<String>,
}

#[derive(Debug, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct StagedFileResponse {
    pub cancelled: bool,
    pub path: String,
    pub filename: String,
    pub preview_url: String,
}

#[derive(Debug, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct SampleItem {
    pub label: String,
    pub filename: String,
    pub path: String,
    pub preview_url: String,
    pub default_palette: String,
    pub default_dither: String,
}

#[derive(Debug, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct SamplesResponse {
    pub samples: Vec<SampleItem>,
}

#[derive(Debug, Default, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct ApiKeys {
    #[serde(default)]
    pub gemini_api_key: String,
    #[serde(default)]
    pub openai_api_key: String,
}

fn unique_stamp() -> u128 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_nanos())
        .unwrap_or(0)
}

fn keys_file_path(app: &AppHandle) -> Result<PathBuf, String> {
    let dir = app
        .path()
        .app_config_dir()
        .map_err(|e| format!("Could not resolve config dir: {e}"))?;
    fs::create_dir_all(&dir).map_err(|e| format!("Could not create config dir: {e}"))?;
    Ok(dir.join("keys.json"))
}

fn load_keys_internal(app: &AppHandle) -> ApiKeys {
    let Ok(path) = keys_file_path(app) else {
        return ApiKeys::default();
    };
    fs::read_to_string(path)
        .ok()
        .and_then(|s| serde_json::from_str(&s).ok())
        .unwrap_or_default()
}

fn cache_dir(app: &AppHandle) -> Result<PathBuf, String> {
    let dir = app
        .path()
        .app_cache_dir()
        .unwrap_or_else(|_| std::env::temp_dir().join("super-dither-studio"));
    fs::create_dir_all(&dir).map_err(|e| format!("Could not create cache dir: {e}"))?;
    Ok(dir)
}

fn resolve_engine_binary() -> Result<PathBuf, String> {
    let bin_name = if cfg!(windows) {
        "super-dither.exe"
    } else {
        "super-dither"
    };

    if let Ok(exe) = std::env::current_exe() {
        if let Some(dir) = exe.parent() {
            let candidates = [
                dir.join(bin_name),
                dir.join("..").join("..").join(bin_name),
                dir.join("..").join("..").join("..").join(bin_name),
                dir.join("..").join("..").join("..").join("..").join(bin_name),
            ];
            for c in candidates {
                if c.is_file() {
                    return Ok(c);
                }
            }
        }
    }

    if let Ok(cwd) = std::env::current_dir() {
        for c in [cwd.join(bin_name), cwd.join("..").join(bin_name)] {
            if c.is_file() {
                return Ok(c);
            }
        }
    }

    Err("Bundled super-dither engine binary was not found. Run `npm run prepare:sidecar` first.".into())
}

fn build_cli_args(req: &RenderRequest, out_path: &Path) -> Vec<String> {
    let mut args: Vec<String> = Vec::new();

    match req.mode.as_str() {
        "image" => {
            args.push("--image".into());
            args.push(req.image_path.clone());
        }
        "obj" => {
            args.push("--obj".into());
            args.push(req.obj_path.clone());
            args.push("--yaw".into());
            args.push(format!("{:.2}", req.obj_yaw));
            args.push("--pitch".into());
            args.push(format!("{:.2}", req.obj_pitch));
        }
        "prompt" => {
            args.push("--prompt".into());
            args.push(req.prompt_text.clone());
            args.push("--provider".into());
            args.push(req.prompt_provider.clone());
            if req.raw_prompt {
                args.push("--raw-prompt".into());
            }
        }
        _ => {
            args.push("--scene".into());
            args.push(req.scene_name.clone());
            if req.scene_name == "dungeon" && req.scene_closeup {
                args.push("--closeup".into());
            }
            if req.scene_name == "flower" {
                args.push("--openness".into());
                args.push(format!("{:.2}", req.scene_openness));
            }
        }
    }

    args.push("-w".into());
    args.push(req.width.max(64).to_string());
    args.push("-h".into());
    args.push(req.height.max(64).to_string());
    args.push("--dpi".into());
    args.push(req.dpi.max(36).to_string());
    args.push("--dot-scale".into());
    args.push(req.dot_scale.max(1).to_string());
    args.push("--dither".into());
    args.push(req.dither.clone());
    args.push("--palette".into());
    args.push(req.palette.clone());
    args.push("--gamma".into());
    args.push(format!("{:.3}", req.gamma));
    args.push(if req.border { "--border".into() } else { "--no-border".into() });
    if !req.glitch_accents {
        args.push("--no-glitch".into());
    }
    if !req.serpentine {
        args.push("--no-serpentine".into());
    }
    if req.format == "gif" {
        args.push("--gif".into());
        args.push("--frames".into());
        args.push(req.gif_frames.clamp(2, 60).to_string());
        args.push("--fps".into());
        args.push(req.gif_fps.clamp(1, 50).to_string());
    }
    args.push("-o".into());
    args.push(out_path.to_string_lossy().to_string());
    args
}

fn invoke_engine(app: &AppHandle, req: &RenderRequest, out_path: &Path) -> Result<(), String> {
    let bin = resolve_engine_binary()?;
    let args = build_cli_args(req, out_path);
    let keys = load_keys_internal(app);

    let mut cmd = Command::new(&bin);
    cmd.args(&args);
    if let Ok(res_dir) = app.path().resource_dir() {
        for cand in [
            res_dir.join("resources").join("scripts").join("generate_base.py"),
            res_dir.join("scripts").join("generate_base.py"),
            res_dir.join("generate_base.py"),
        ] {
            if cand.is_file() {
                cmd.env("SUPER_DITHER_SCRIPT", cand);
                break;
            }
        }
    }
    if !keys.gemini_api_key.is_empty() {
        cmd.env("GEMINI_API_KEY", &keys.gemini_api_key);
    }
    if !keys.openai_api_key.is_empty() {
        cmd.env("OPENAI_API_KEY", &keys.openai_api_key);
    }
    #[cfg(windows)]
    cmd.creation_flags(0x08000000); // CREATE_NO_WINDOW

    let output = cmd
        .output()
        .map_err(|e| format!("Failed to launch super-dither engine ({}): {e}", bin.display()))?;

    if !output.status.success() {
        let stderr = String::from_utf8_lossy(&output.stderr);
        let stdout = String::from_utf8_lossy(&output.stdout);
        let msg = if !stderr.trim().is_empty() {
            stderr.trim().to_string()
        } else {
            stdout.trim().to_string()
        };
        return Err(if msg.is_empty() {
            format!("super-dither exited with status {}", output.status)
        } else {
            msg
        });
    }

    Ok(())
}

fn normalize_image_to_png(app: &AppHandle, raw_bytes: &[u8], filename: &str) -> Result<(PathBuf, String), String> {
    let dir = cache_dir(app)?;
    let safe: String = filename
        .chars()
        .map(|c| if c.is_ascii_alphanumeric() || c == '.' || c == '_' || c == '-' { c } else { '_' })
        .collect();
    let lower = safe.to_lowercase();

    if lower.ends_with(".obj") {
        let dest = dir.join(format!("mesh_{}_{}", unique_stamp(), safe));
        fs::write(&dest, raw_bytes).map_err(|e| format!("Failed saving uploaded .obj: {e}"))?;
        return Ok((dest, String::new()));
    }

    // Decode PNG/JPEG/WebP natively in Rust and save normalized 8-bit RGB PNG for super-dither
    let img = image::load_from_memory(raw_bytes)
        .map_err(|e| format!("Unsupported or unreadable image '{filename}': {e}"))?;
    let rgb = img.to_rgb8();
    let dest = dir.join(format!("img_{}_{}.png", unique_stamp(), safe));
    rgb.save_with_format(&dest, image::ImageFormat::Png)
        .map_err(|e| format!("Failed converting image to PNG: {e}"))?;

    let png_bytes = fs::read(&dest).map_err(|e| format!("Failed reading normalized PNG: {e}"))?;
    let b64 = base64::engine::general_purpose::STANDARD.encode(&png_bytes);
    Ok((dest, format!("data:image/png;base64,{b64}")))
}

#[tauri::command]
async fn render_dither(app: AppHandle, req: RenderRequest) -> Result<RenderResponse, String> {
    tauri::async_runtime::spawn_blocking(move || {
        let ext = if req.format == "gif" { "gif" } else { "png" };
        let dir = cache_dir(&app)?;
        let out_path = dir.join(format!("preview_{}.{}", unique_stamp(), ext));

        invoke_engine(&app, &req, &out_path)?;

        let bytes = fs::read(&out_path).map_err(|e| format!("Failed reading rendered output: {e}"))?;
        let _ = fs::remove_file(&out_path);

        let mime = if ext == "gif" { "image/gif" } else { "image/png" };
        let b64 = base64::engine::general_purpose::STANDARD.encode(&bytes);

        Ok(RenderResponse {
            data_url: format!("data:{mime};base64,{b64}"),
            byte_size: bytes.len(),
            width: req.width,
            height: req.height,
            suggested_name: format!("super_dither_{}_{}.{}", req.palette, req.dither, ext),
        })
    })
    .await
    .map_err(|e| format!("Render task failed: {e}"))?
}

#[tauri::command]
async fn export_file(app: AppHandle, req: RenderRequest) -> Result<ExportResponse, String> {
    tauri::async_runtime::spawn_blocking(move || {
        let ext = if req.format == "gif" { "gif" } else { "png" };
        let default_name = format!("super_dither_{}_{}.{}", req.palette, req.dither, ext);
        let filter_label = if ext == "gif" { "Animated GIF" } else { "PNG Image" };

        let Some(file_path) = app
            .dialog()
            .file()
            .set_file_name(&default_name)
            .add_filter(filter_label, &[ext])
            .blocking_save_file()
        else {
            return Ok(ExportResponse {
                cancelled: true,
                saved_path: None,
            });
        };

        let dest = file_path
            .into_path()
            .map_err(|e| format!("Invalid save path: {e}"))?;

        invoke_engine(&app, &req, &dest)?;

        Ok(ExportResponse {
            cancelled: false,
            saved_path: Some(dest.to_string_lossy().to_string()),
        })
    })
    .await
    .map_err(|e| format!("Export task failed: {e}"))?
}

#[tauri::command]
async fn pick_input_file(app: AppHandle, kind: String) -> Result<StagedFileResponse, String> {
    tauri::async_runtime::spawn_blocking(move || {
        let dialog = app.dialog().file();
        let dialog = if kind == "obj" {
            dialog.add_filter("Wavefront 3D OBJ", &["obj"])
        } else {
            dialog.add_filter("Images", &["png", "jpg", "jpeg", "webp"])
        };

        let Some(picked) = dialog.blocking_pick_file() else {
            return Ok(StagedFileResponse {
                cancelled: true,
                path: String::new(),
                filename: String::new(),
                preview_url: String::new(),
            });
        };

        let src_path = picked
            .into_path()
            .map_err(|e| format!("Invalid selected file path: {e}"))?;
        let filename = src_path
            .file_name()
            .map(|n| n.to_string_lossy().to_string())
            .unwrap_or_else(|| "input.png".into());
        let raw_bytes = fs::read(&src_path).map_err(|e| format!("Failed reading file: {e}"))?;
        let (staged, preview_url) = normalize_image_to_png(&app, &raw_bytes, &filename)?;

        Ok(StagedFileResponse {
            cancelled: false,
            path: staged.to_string_lossy().to_string(),
            filename,
            preview_url,
        })
    })
    .await
    .map_err(|e| format!("File picker task failed: {e}"))?
}

#[tauri::command]
async fn stage_upload(
    app: AppHandle,
    filename: String,
    data_base64: String,
) -> Result<StagedFileResponse, String> {
    tauri::async_runtime::spawn_blocking(move || {
        let raw = base64::engine::general_purpose::STANDARD
            .decode(data_base64.as_bytes())
            .map_err(|e| format!("Invalid base64 upload: {e}"))?;
        let (staged, preview_url) = normalize_image_to_png(&app, &raw, &filename)?;
        Ok(StagedFileResponse {
            cancelled: false,
            path: staged.to_string_lossy().to_string(),
            filename,
            preview_url,
        })
    })
    .await
    .map_err(|e| format!("Upload staging failed: {e}"))?
}

#[tauri::command]
fn list_samples(app: AppHandle) -> SamplesResponse {
    let specs = [
        ("dungeon_skeleton_photo.png", "Dungeon Skull", "marathon", "modulation"),
        ("werewolf_photo.png", "Werewolf", "marathon", "modulation"),
        ("moonlight_sea_photo.png", "Moonlight Sea", "moonlight", "modulation"),
        ("sun_heavens_photo.png", "Sun Heavens", "solar", "atkinson"),
        ("baby_deer_photo.png", "Baby Deer", "pastel", "jjn"),
    ];

    let mut search_dirs: Vec<PathBuf> = Vec::new();
    if let Ok(res_dir) = app.path().resource_dir() {
        search_dirs.push(res_dir.join("resources").join("assets"));
        search_dirs.push(res_dir.join("assets"));
    }
    if let Ok(cwd) = std::env::current_dir() {
        search_dirs.push(cwd.join("assets"));
        search_dirs.push(cwd.join("..").join("assets"));
    }
    if let Ok(exe) = std::env::current_exe() {
        if let Some(dir) = exe.parent() {
            search_dirs.push(dir.join("assets"));
            search_dirs.push(dir.join("resources").join("assets"));
            search_dirs.push(dir.join("..").join("Resources").join("resources").join("assets"));
            search_dirs.push(dir.join("..").join("Resources").join("assets"));
            search_dirs.push(dir.join("..").join("..").join("assets"));
        }
    }

    let mut samples = Vec::new();
    for (file, label, pal, dither) in specs {
        if let Some(found) = search_dirs.iter().map(|d| d.join(file)).find(|p| p.is_file()) {
            let preview_url = fs::read(&found)
                .ok()
                .map(|b| {
                    format!(
                        "data:image/png;base64,{}",
                        base64::engine::general_purpose::STANDARD.encode(b)
                    )
                })
                .unwrap_or_default();
            samples.push(SampleItem {
                label: label.into(),
                filename: file.into(),
                path: found.to_string_lossy().to_string(),
                preview_url,
                default_palette: pal.into(),
                default_dither: dither.into(),
            });
        }
    }

    SamplesResponse { samples }
}

#[tauri::command]
fn get_settings(app: AppHandle) -> ApiKeys {
    load_keys_internal(&app)
}

#[tauri::command]
fn save_settings(
    app: AppHandle,
    gemini_api_key: String,
    openai_api_key: String,
) -> Result<(), String> {
    let path = keys_file_path(&app)?;
    let data = ApiKeys {
        gemini_api_key,
        openai_api_key,
    };
    let json = serde_json::to_string_pretty(&data).map_err(|e| e.to_string())?;
    fs::write(path, json).map_err(|e| format!("Failed saving API keys: {e}"))
}

#[cfg_attr(mobile, tauri::mobile_entry_point)]
pub fn run() {
    tauri::Builder::default()
        .plugin(tauri_plugin_dialog::init())
        .invoke_handler(tauri::generate_handler![
            render_dither,
            export_file,
            pick_input_file,
            stage_upload,
            list_samples,
            get_settings,
            save_settings
        ])
        .run(tauri::generate_context!())
        .expect("error while running Super Dither desktop application");
}
