use base64::Engine;
use image::AnimationDecoder;
use serde::{Deserialize, Serialize};
use std::fs;
use std::io::Cursor;
use std::path::{Path, PathBuf};
use std::process::Command;
use std::sync::Mutex;
use std::time::{SystemTime, UNIX_EPOCH};
use tauri::{AppHandle, Manager, State};
use tauri_plugin_dialog::DialogExt;
use tauri_plugin_updater::{Update, UpdaterExt};

#[cfg(windows)]
use std::os::windows::process::CommandExt;

pub struct PendingUpdate(Mutex<Option<Update>>);

#[derive(Debug, Clone, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct RenderRequest {
    pub mode: String,
    pub format: String,
    #[serde(default)]
    pub image_path: String,
    #[serde(default)]
    pub video_frames_dir: String,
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
    #[serde(default = "default_palette")]
    pub palette: String,
    #[serde(default)]
    pub custom_colors: Vec<String>,
    #[serde(default = "default_dither")]
    pub dither: String,
    #[serde(default = "default_dot")]
    pub dot_scale: i32,
    #[serde(default = "default_one")]
    pub gamma: f64,
    #[serde(default)]
    pub exposure: f64,
    #[serde(default = "default_one")]
    pub contrast: f64,
    #[serde(default)]
    pub shadows: f64,
    #[serde(default)]
    pub highlights: f64,
    #[serde(default)]
    pub sharpen: f64,
    #[serde(default)]
    pub invert: bool,
    #[serde(default)]
    pub crop_x: f64,
    #[serde(default)]
    pub crop_y: f64,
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
    #[serde(skip_serializing_if = "Option::is_none")]
    pub source_image_path: Option<String>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub source_data_url: Option<String>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub natural_width: Option<u32>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub natural_height: Option<u32>,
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
    pub natural_width: u32,
    pub natural_height: u32,
    pub is_video: bool,
    pub frames_dir: String,
    pub frame_count: usize,
}

#[derive(Debug, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct BatchFileItem {
    pub path: String,
    pub filename: String,
    pub natural_width: u32,
    pub natural_height: u32,
}

#[derive(Debug, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct BatchPickResponse {
    pub cancelled: bool,
    pub files: Vec<BatchFileItem>,
}

#[derive(Debug, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct DirPickResponse {
    pub cancelled: bool,
    pub path: String,
}

#[derive(Debug, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct BatchRunResponse {
    pub total: usize,
    pub succeeded: usize,
    pub failed: usize,
    pub output_dir: String,
    pub errors: Vec<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct CustomPalette {
    pub name: String,
    pub colors: Vec<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct StyleRecipe {
    pub name: String,
    pub settings: serde_json::Value,
}

#[derive(Debug, Default, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct ApiKeys {
    #[serde(default)]
    pub gemini_api_key: String,
    #[serde(default)]
    pub openai_api_key: String,
}

#[derive(Debug, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct UpdateCheckResponse {
    pub current_version: String,
    pub latest_version: String,
    pub has_update: bool,
    pub can_auto_install: bool,
    pub release_notes: String,
    pub release_url: String,
}

fn unique_stamp() -> u128 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_nanos())
        .unwrap_or(0)
}

fn config_file_path(app: &AppHandle, name: &str) -> Result<PathBuf, String> {
    let dir = app
        .path()
        .app_config_dir()
        .map_err(|e| format!("Could not resolve config dir: {e}"))?;
    fs::create_dir_all(&dir).map_err(|e| format!("Could not create config dir: {e}"))?;
    Ok(dir.join(name))
}

fn load_keys_internal(app: &AppHandle) -> ApiKeys {
    let Ok(path) = config_file_path(app, "keys.json") else {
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

fn build_cli_args(req: &RenderRequest, out_path: &Path) -> Result<Vec<String>, String> {
    let mut args: Vec<String> = Vec::new();

    match req.mode.as_str() {
        "image" => {
            if req.image_path.trim().is_empty() {
                return Err("Please select an image first.".into());
            }
            args.push("--image".into());
            args.push(req.image_path.clone());
        }
        "video" => {
            if req.video_frames_dir.trim().is_empty() {
                return Err("Please load a video or animated GIF first.".into());
            }
            if req.format == "gif" {
                args.push("--frames-dir".into());
                args.push(req.video_frames_dir.clone());
            } else {
                // Single-frame still / SVG from first extracted video frame
                let img = if !req.image_path.trim().is_empty() {
                    req.image_path.clone()
                } else {
                    return Err("No preview frame found for video.".into());
                };
                args.push("--image".into());
                args.push(img);
            }
        }
        "obj" => {
            if req.obj_path.trim().is_empty() {
                return Err("Please select a .obj 3D mesh first.".into());
            }
            args.push("--obj".into());
            args.push(req.obj_path.clone());
            args.push("--yaw".into());
            args.push(format!("{:.2}", req.obj_yaw));
            args.push("--pitch".into());
            args.push(format!("{:.2}", req.obj_pitch));
        }
        "prompt" => {
            if req.prompt_text.trim().is_empty() {
                return Err("Please enter a prompt first.".into());
            }
            args.push("--prompt".into());
            args.push(req.prompt_text.clone());
            args.push("--provider".into());
            args.push(req.prompt_provider.clone());
            if req.raw_prompt {
                args.push("--raw-prompt".into());
            }
        }
        other => {
            return Err(format!("Unsupported render mode: {other}"));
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

    if req.custom_colors.len() >= 2 {
        args.push("--colors".into());
        args.push(req.custom_colors.join(","));
    } else {
        args.push("--palette".into());
        args.push(req.palette.clone());
    }

    args.push("--gamma".into());
    args.push(format!("{:.3}", req.gamma));
    if req.exposure.abs() > 1e-4 {
        args.push("--exposure".into());
        args.push(format!("{:.3}", req.exposure));
    }
    if (req.contrast - 1.0).abs() > 1e-4 {
        args.push("--contrast".into());
        args.push(format!("{:.3}", req.contrast));
    }
    if req.shadows.abs() > 1e-4 {
        args.push("--shadows".into());
        args.push(format!("{:.3}", req.shadows));
    }
    if req.highlights.abs() > 1e-4 {
        args.push("--highlights".into());
        args.push(format!("{:.3}", req.highlights));
    }
    if req.sharpen > 1e-4 {
        args.push("--sharpen".into());
        args.push(format!("{:.3}", req.sharpen));
    }
    if req.invert {
        args.push("--invert".into());
    }
    if req.crop_x.abs() > 1e-4 {
        args.push("--crop-x".into());
        args.push(format!("{:.3}", req.crop_x));
    }
    if req.crop_y.abs() > 1e-4 {
        args.push("--crop-y".into());
        args.push(format!("{:.3}", req.crop_y));
    }

    args.push(if req.border { "--border".into() } else { "--no-border".into() });
    if !req.glitch_accents {
        args.push("--no-glitch".into());
    }
    if !req.serpentine {
        args.push("--no-serpentine".into());
    }

    if req.format == "svg" {
        args.push("--svg".into());
    } else if req.format == "gif" {
        args.push("--gif".into());
        args.push("--frames".into());
        args.push(req.gif_frames.clamp(2, 60).to_string());
        args.push("--fps".into());
        args.push(req.gif_fps.clamp(1, 50).to_string());
    }

    args.push("-o".into());
    args.push(out_path.to_string_lossy().to_string());
    Ok(args)
}

fn invoke_engine(app: &AppHandle, req: &RenderRequest, out_path: &Path) -> Result<(), String> {
    let bin = resolve_engine_binary()?;
    let args = build_cli_args(req, out_path)?;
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
    cmd.creation_flags(0x08000000);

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

fn stage_media_bytes(
    app: &AppHandle,
    raw_bytes: &[u8],
    filename: &str,
) -> Result<StagedFileResponse, String> {
    let dir = cache_dir(app)?;
    let safe: String = filename
        .chars()
        .map(|c| if c.is_ascii_alphanumeric() || c == '.' || c == '_' || c == '-' { c } else { '_' })
        .collect();
    let lower = safe.to_lowercase();

    // 1. Wavefront 3D .OBJ
    if lower.ends_with(".obj") {
        let dest = dir.join(format!("mesh_{}_{}", unique_stamp(), safe));
        fs::write(&dest, raw_bytes).map_err(|e| format!("Failed saving uploaded .obj: {e}"))?;
        return Ok(StagedFileResponse {
            cancelled: false,
            path: dest.to_string_lossy().to_string(),
            filename: filename.into(),
            preview_url: String::new(),
            natural_width: 0,
            natural_height: 0,
            is_video: false,
            frames_dir: String::new(),
            frame_count: 0,
        });
    }

    // 2. Video clips (.mp4 / .mov / .webm / .mkv) via ffmpeg frame extraction
    if lower.ends_with(".mp4") || lower.ends_with(".mov") || lower.ends_with(".webm") || lower.ends_with(".mkv") {
        let vid_path = dir.join(format!("vid_{}_{}", unique_stamp(), safe));
        let frames_dir = dir.join(format!("frames_{}", unique_stamp()));
        fs::write(&vid_path, raw_bytes).map_err(|e| format!("Failed saving video: {e}"))?;
        fs::create_dir_all(&frames_dir).map_err(|e| format!("Failed creating frames dir: {e}"))?;

        let pattern = frames_dir.join("frame_%04d.png");
        let mut cmd = Command::new("ffmpeg");
        cmd.args([
            "-y",
            "-i",
            &vid_path.to_string_lossy(),
            "-vf",
            "fps=12,scale='min(960,iw)':-2",
            "-frames:v",
            "48",
            &pattern.to_string_lossy(),
        ]);
        #[cfg(windows)]
        cmd.creation_flags(0x08000000);

        let output = cmd.output().map_err(|_| {
            "Video decoding requires `ffmpeg` on your PATH (or drop an animated .gif, which decodes natively without ffmpeg).".to_string()
        })?;
        let _ = fs::remove_file(&vid_path);
        if !output.status.success() {
            let err = String::from_utf8_lossy(&output.stderr);
            return Err(format!("ffmpeg failed to decode video: {}", err.lines().last().unwrap_or("unknown error")));
        }

        let mut extracted: Vec<PathBuf> = fs::read_dir(&frames_dir)
            .map_err(|e| e.to_string())?
            .filter_map(|e| e.ok().map(|x| x.path()))
            .filter(|p| p.extension().and_then(|s| s.to_str()) == Some("png"))
            .collect();
        extracted.sort();
        if extracted.is_empty() {
            return Err("No frames could be extracted from video.".into());
        }

        let first_bytes = fs::read(&extracted[0]).map_err(|e| e.to_string())?;
        let first_img = image::load_from_memory(&first_bytes).map_err(|e| e.to_string())?;
        let b64 = base64::engine::general_purpose::STANDARD.encode(&first_bytes);

        return Ok(StagedFileResponse {
            cancelled: false,
            path: extracted[0].to_string_lossy().to_string(),
            filename: filename.into(),
            preview_url: format!("data:image/png;base64,{b64}"),
            natural_width: first_img.width(),
            natural_height: first_img.height(),
            is_video: true,
            frames_dir: frames_dir.to_string_lossy().to_string(),
            frame_count: extracted.len(),
        });
    }

    // 3. Animated GIF (native Rust frame decoding — zero external tools!)
    if lower.ends_with(".gif") {
        if let Ok(decoder) = image::codecs::gif::GifDecoder::new(Cursor::new(raw_bytes)) {
            if let Ok(frames) = decoder.into_frames().collect_frames() {
                if frames.len() > 1 {
                    let frames_dir = dir.join(format!("gif_frames_{}", unique_stamp()));
                    fs::create_dir_all(&frames_dir).map_err(|e| e.to_string())?;
                    let limit = frames.len().min(48);
                    let mut first_path = PathBuf::new();
                    let mut nat_w = 0u32;
                    let mut nat_h = 0u32;

                    for i in 0..limit {
                        let idx = (i * (frames.len() - 1)) / limit.saturating_sub(1).max(1);
                        let dyn_img = image::DynamicImage::ImageRgba8(frames[idx].buffer().clone());
                        let rgb = dyn_img.to_rgb8();
                        if i == 0 {
                            nat_w = rgb.width();
                            nat_h = rgb.height();
                        }
                        let p = frames_dir.join(format!("frame_{:04}.png", i + 1));
                        rgb.save_with_format(&p, image::ImageFormat::Png).map_err(|e| e.to_string())?;
                        if i == 0 {
                            first_path = p;
                        }
                    }

                    let first_bytes = fs::read(&first_path).map_err(|e| e.to_string())?;
                    let b64 = base64::engine::general_purpose::STANDARD.encode(&first_bytes);
                    return Ok(StagedFileResponse {
                        cancelled: false,
                        path: first_path.to_string_lossy().to_string(),
                        filename: filename.into(),
                        preview_url: format!("data:image/png;base64,{b64}"),
                        natural_width: nat_w,
                        natural_height: nat_h,
                        is_video: true,
                        frames_dir: frames_dir.to_string_lossy().to_string(),
                        frame_count: limit,
                    });
                }
            }
        }
    }

    // 4. Static Image (PNG / JPEG / WebP / single-frame GIF)
    let img = image::load_from_memory(raw_bytes)
        .map_err(|e| format!("Unsupported or unreadable image '{filename}': {e}"))?;
    let nat_w = img.width();
    let nat_h = img.height();
    let rgb = img.to_rgb8();
    let dest = dir.join(format!("img_{}_{}.png", unique_stamp(), safe));
    rgb.save_with_format(&dest, image::ImageFormat::Png)
        .map_err(|e| format!("Failed converting image to PNG: {e}"))?;

    let png_bytes = fs::read(&dest).map_err(|e| format!("Failed reading normalized PNG: {e}"))?;
    let b64 = base64::engine::general_purpose::STANDARD.encode(&png_bytes);
    Ok(StagedFileResponse {
        cancelled: false,
        path: dest.to_string_lossy().to_string(),
        filename: filename.into(),
        preview_url: format!("data:image/png;base64,{b64}"),
        natural_width: nat_w,
        natural_height: nat_h,
        is_video: false,
        frames_dir: String::new(),
        frame_count: 1,
    })
}

fn pick_aspect_ratio(w: i32, h: i32) -> &'static str {
    let r = (w.max(1) as f64) / (h.max(1) as f64);
    let choices = [
        ("1:1", 1.0_f64),
        ("3:4", 0.75),
        ("4:3", 4.0 / 3.0),
        ("2:3", 2.0 / 3.0),
        ("3:2", 1.5),
        ("9:16", 9.0 / 16.0),
        ("16:9", 16.0 / 9.0),
    ];
    let mut best = "3:4";
    let mut best_diff = 1e9_f64;
    for (label, ratio) in choices {
        let d = (r - ratio).abs();
        if d < best_diff {
            best_diff = d;
            best = label;
        }
    }
    best
}

fn build_enhanced_prompt(req: &RenderRequest) -> String {
    let subject = req.prompt_text.trim();
    if req.raw_prompt {
        return subject.to_string();
    }
    let is_color = req.custom_colors.len() >= 3
        || matches!(
            req.palette.as_str(),
            "risograph" | "brimstone" | "moonlight" | "solar" | "pastel"
        );
    let is_dark = matches!(req.palette.as_str(), "noir" | "obsidian" | "marathon");
    if is_color {
        format!(
            "Hyper-photorealistic museum-grade fine-art photograph of {subject}. \
             Dramatic directional chiaroscuro lighting, rich natural colors, crisp micro-textures, \
             deep shadow contrast, shot on medium-format film, razor-sharp focus, ultra-high realism, \
             no text, no watermarks, no borders."
        )
    } else if is_dark {
        format!(
            "Hyper-photorealistic museum-grade black-and-white studio photograph of {subject}. \
             Extreme Caravaggio chiaroscuro lighting: intense raking key light from the front-left \
             illuminating crisp micro-textures, sculptural contours, and surface relief, while deep \
             shadows fall cleanly into pure pitch-black void. Shot on medium-format monochrome film, \
             razor-sharp focus, ultra-high realism, no text, no watermarks, no borders."
        )
    } else {
        format!(
            "Hyper-photorealistic museum-grade high-contrast monochrome photograph of {subject}. \
             Dramatic directional studio lighting with rich sculptural shadows, crisp fine surface \
             micro-textures, strong subject-to-background separation, shot on medium-format black-and-white \
             film, razor-sharp focus, ultra-high realism, no text, no watermarks, no borders."
        )
    }
}

fn curl_post_json(
    dir: &Path,
    url: &str,
    auth_header: &str,
    payload: &serde_json::Value,
) -> Result<(u16, String), String> {
    let body_path = dir.join(format!("prompt_req_{}.json", unique_stamp()));
    let body_bytes = serde_json::to_vec(payload).map_err(|e| format!("JSON encode error: {e}"))?;
    fs::write(&body_path, &body_bytes).map_err(|e| format!("Temp write error: {e}"))?;

    let mut cmd = Command::new("curl");
    cmd.args([
        "-sS",
        "--max-time",
        "120",
        "-w",
        "\n%{http_code}",
        "-X",
        "POST",
        "-H",
        "Content-Type: application/json",
        "-H",
        auth_header,
        "--data-binary",
        &format!("@{}", body_path.to_string_lossy()),
        url,
    ]);
    #[cfg(windows)]
    cmd.creation_flags(0x08000000);

    let output = cmd.output();
    let _ = fs::remove_file(&body_path);

    let output = output.map_err(|e| format!("Failed launching curl for API call: {e}"))?;
    if !output.status.success() {
        let err = String::from_utf8_lossy(&output.stderr).trim().to_string();
        return Err(if err.is_empty() {
            "Network request failed while contacting image API.".into()
        } else {
            format!("Network error: {err}")
        });
    }

    let raw = String::from_utf8_lossy(&output.stdout).to_string();
    let (body, code_str) = raw.rsplit_once('\n').unwrap_or((raw.as_str(), "0"));
    let status = code_str.trim().parse::<u16>().unwrap_or(0);
    Ok((status, body.to_string()))
}

fn extract_api_error(status: u16, body: &str) -> String {
    if let Ok(v) = serde_json::from_str::<serde_json::Value>(body) {
        if let Some(msg) = v.pointer("/error/message").and_then(|m| m.as_str()) {
            return format!("HTTP {status}: {msg}");
        }
    }
    let snippet: String = body.chars().take(240).collect();
    format!("HTTP {status}: {}", snippet.trim())
}

fn generate_prompt_image_native(
    app: &AppHandle,
    req: &RenderRequest,
) -> Result<(PathBuf, String, u32, u32), String> {
    let saved = load_keys_internal(app);
    let gemini_key = if !saved.gemini_api_key.trim().is_empty() {
        saved.gemini_api_key.trim().to_string()
    } else {
        std::env::var("GEMINI_API_KEY")
            .or_else(|_| std::env::var("GOOGLE_API_KEY"))
            .unwrap_or_default()
    };
    let openai_key = if !saved.openai_api_key.trim().is_empty() {
        saved.openai_api_key.trim().to_string()
    } else {
        std::env::var("OPENAI_API_KEY").unwrap_or_default()
    };

    let provider = match req.prompt_provider.as_str() {
        "gemini" => {
            if gemini_key.is_empty() {
                return Err("Gemini selected, but no Gemini API key is saved. Click Keys to add one.".into());
            }
            "gemini"
        }
        "openai" => {
            if openai_key.is_empty() {
                return Err("OpenAI selected, but no OpenAI API key is saved. Click Keys to add one.".into());
            }
            "openai"
        }
        _ => {
            if !gemini_key.is_empty() {
                "gemini"
            } else if !openai_key.is_empty() {
                "openai"
            } else {
                return Err("No API key configured. Click Keys in the top bar and save a Gemini or OpenAI API key.".into());
            }
        }
    };

    let dir = cache_dir(app)?;
    let full_prompt = build_enhanced_prompt(req);
    let aspect = pick_aspect_ratio(req.width, req.height);

    let raw_image_bytes: Vec<u8> = if provider == "gemini" {
        let models = [
            "gemini-nano-banana-2.1",
            "gemini-3.1-flash-image",
            "gemini-3.1-flash-lite-image",
            "gemini-3-pro-image",
            "gemini-3.1-flash-image-preview",
            "gemini-2.5-flash-image",
        ];
        let auth = format!("x-goog-api-key: {gemini_key}");
        let mut last_err = String::from("Gemini image generation failed.");
        let mut found_bytes: Option<Vec<u8>> = None;

        for model in models {
            let url = format!(
                "https://generativelanguage.googleapis.com/v1beta/models/{model}:generateContent"
            );
            let payload = serde_json::json!({
                "contents": [{ "parts": [{ "text": full_prompt }] }],
                "generationConfig": {
                    "responseModalities": ["IMAGE"],
                    "imageConfig": { "aspectRatio": aspect }
                }
            });

            match curl_post_json(&dir, &url, &auth, &payload) {
                Ok((200, body)) => {
                    let v: serde_json::Value = serde_json::from_str(&body)
                        .map_err(|e| format!("Invalid JSON from Gemini ({model}): {e}"))?;
                    let mut b64_opt: Option<&str> = None;
                    if let Some(cands) = v.get("candidates").and_then(|c| c.as_array()) {
                        'outer: for cand in cands {
                            if let Some(parts) = cand.pointer("/content/parts").and_then(|p| p.as_array()) {
                                for part in parts {
                                    let inline = part.get("inlineData").or_else(|| part.get("inline_data"));
                                    if let Some(d) = inline.and_then(|i| i.get("data")).and_then(|s| s.as_str()) {
                                        if !d.is_empty() {
                                            b64_opt = Some(d);
                                            break 'outer;
                                        }
                                    }
                                }
                            }
                        }
                    }
                    if let Some(b64) = b64_opt {
                        let decoded = base64::engine::general_purpose::STANDARD
                            .decode(b64.as_bytes())
                            .map_err(|e| format!("Failed decoding Gemini image bytes: {e}"))?;
                        found_bytes = Some(decoded);
                        break;
                    } else {
                        let reason = v
                            .pointer("/candidates/0/finishReason")
                            .and_then(|s| s.as_str())
                            .unwrap_or("no image data returned");
                        last_err = format!("Gemini ({model}) returned no image ({reason}).");
                    }
                }
                Ok((status, body)) => {
                    let msg = extract_api_error(status, &body);
                    last_err = format!("Gemini ({model}) — {msg}");
                    // Fail fast on auth/permission/billing/quota errors instead of trying every model
                    if status == 401 || status == 403 {
                        return Err(last_err);
                    }
                }
                Err(e) => {
                    return Err(e);
                }
            }
        }
        found_bytes.ok_or(last_err)?
    } else {
        let size = match aspect {
            "3:4" | "2:3" | "9:16" => "1024x1536",
            "4:3" | "3:2" | "16:9" => "1536x1024",
            _ => "1024x1024",
        };
        let auth = format!("Authorization: Bearer {openai_key}");
        let payload = serde_json::json!({
            "model": "gpt-image-1",
            "prompt": full_prompt,
            "size": size,
            "n": 1
        });
        let (status, body) = curl_post_json(
            &dir,
            "https://api.openai.com/v1/images/generations",
            &auth,
            &payload,
        )?;
        if status != 200 {
            return Err(format!("OpenAI — {}", extract_api_error(status, &body)));
        }
        let v: serde_json::Value = serde_json::from_str(&body)
            .map_err(|e| format!("Invalid JSON from OpenAI: {e}"))?;
        if let Some(b64) = v.pointer("/data/0/b64_json").and_then(|s| s.as_str()) {
            base64::engine::general_purpose::STANDARD
                .decode(b64.as_bytes())
                .map_err(|e| format!("Failed decoding OpenAI image: {e}"))?
        } else if let Some(img_url) = v.pointer("/data/0/url").and_then(|s| s.as_str()) {
            let mut dl = Command::new("curl");
            dl.args(["-fsSL", "--max-time", "120", img_url]);
            #[cfg(windows)]
            dl.creation_flags(0x08000000);
            let out = dl.output().map_err(|e| format!("Failed downloading OpenAI image: {e}"))?;
            if !out.status.success() {
                return Err("Failed downloading generated image from OpenAI URL.".into());
            }
            out.stdout
        } else {
            return Err("OpenAI returned neither b64_json nor image URL.".into());
        }
    };

    // Decode PNG/JPEG/WebP natively in Rust (zero Python / Pillow needed!)
    let dyn_img = image::load_from_memory(&raw_image_bytes)
        .map_err(|e| format!("Could not decode generated image bytes: {e}"))?;
    let nat_w = dyn_img.width();
    let nat_h = dyn_img.height();
    let rgb = dyn_img.to_rgb8();

    let png_path = dir.join(format!("prompt_plate_{}.png", unique_stamp()));
    rgb.save_with_format(&png_path, image::ImageFormat::Png)
        .map_err(|e| format!("Failed saving generated PNG plate: {e}"))?;
    let png_bytes = fs::read(&png_path).map_err(|e| format!("Failed reading generated PNG: {e}"))?;
    let preview_b64 = base64::engine::general_purpose::STANDARD.encode(&png_bytes);

    Ok((
        png_path,
        format!("data:image/png;base64,{preview_b64}"),
        nat_w,
        nat_h,
    ))
}

#[tauri::command]
async fn render_dither(app: AppHandle, req: RenderRequest) -> Result<RenderResponse, String> {
    tauri::async_runtime::spawn_blocking(move || {
        let ext = match req.format.as_str() {
            "gif" => "gif",
            "svg" => "svg",
            _ => "png",
        };
        let dir = cache_dir(&app)?;
        let out_path = dir.join(format!("preview_{}.{}", unique_stamp(), ext));

        let mut effective_req = req.clone();
        let mut source_image_path: Option<String> = None;
        let mut source_data_url: Option<String> = None;
        let mut natural_width: Option<u32> = None;
        let mut natural_height: Option<u32> = None;

        if req.mode == "prompt" {
            let (plate_path, plate_url, nw, nh) = generate_prompt_image_native(&app, &req)?;
            let plate_str = plate_path.to_string_lossy().to_string();
            effective_req.mode = "image".into();
            effective_req.image_path = plate_str.clone();
            source_image_path = Some(plate_str);
            source_data_url = Some(plate_url);
            natural_width = Some(nw);
            natural_height = Some(nh);
        }

        invoke_engine(&app, &effective_req, &out_path)?;

        let bytes = fs::read(&out_path).map_err(|e| format!("Failed reading rendered output: {e}"))?;
        let _ = fs::remove_file(&out_path);

        let mime = match ext {
            "gif" => "image/gif",
            "svg" => "image/svg+xml",
            _ => "image/png",
        };
        let b64 = base64::engine::general_purpose::STANDARD.encode(&bytes);
        let pal_slug = if req.custom_colors.len() >= 2 { "custom" } else { req.palette.as_str() };

        Ok(RenderResponse {
            data_url: format!("data:{mime};base64,{b64}"),
            byte_size: bytes.len(),
            width: req.width,
            height: req.height,
            suggested_name: format!("super_dither_{}_{}.{}", pal_slug, req.dither, ext),
            source_image_path,
            source_data_url,
            natural_width,
            natural_height,
        })
    })
    .await
    .map_err(|e| format!("Render task failed: {e}"))?
}

#[tauri::command]
async fn export_file(app: AppHandle, req: RenderRequest) -> Result<ExportResponse, String> {
    tauri::async_runtime::spawn_blocking(move || {
        let (ext, filter_label) = match req.format.as_str() {
            "gif" => ("gif", "Animated GIF"),
            "svg" => ("svg", "Vector SVG"),
            _ => ("png", "PNG Image"),
        };
        let pal_slug = if req.custom_colors.len() >= 2 { "custom" } else { req.palette.as_str() };
        let default_name = format!("super_dither_{}_{}.{}", pal_slug, req.dither, ext);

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

        let mut effective_req = req.clone();
        if req.mode == "prompt" {
            if !req.image_path.trim().is_empty() && Path::new(&req.image_path).is_file() {
                effective_req.mode = "image".into();
            } else {
                let (plate_path, _, _, _) = generate_prompt_image_native(&app, &req)?;
                effective_req.mode = "image".into();
                effective_req.image_path = plate_path.to_string_lossy().to_string();
            }
        }

        invoke_engine(&app, &effective_req, &dest)?;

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
        let dialog = match kind.as_str() {
            "obj" => dialog.add_filter("Wavefront 3D OBJ", &["obj"]),
            "video" => dialog.add_filter("Video / Animated GIF", &["mp4", "mov", "webm", "mkv", "gif"]),
            _ => dialog.add_filter("Images", &["png", "jpg", "jpeg", "webp", "gif"]),
        };

        let Some(picked) = dialog.blocking_pick_file() else {
            return Ok(StagedFileResponse {
                cancelled: true,
                path: String::new(),
                filename: String::new(),
                preview_url: String::new(),
                natural_width: 0,
                natural_height: 0,
                is_video: false,
                frames_dir: String::new(),
                frame_count: 0,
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
        stage_media_bytes(&app, &raw_bytes, &filename)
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
        stage_media_bytes(&app, &raw, &filename)
    })
    .await
    .map_err(|e| format!("Upload staging failed: {e}"))?
}

#[tauri::command]
async fn extract_palette(image_path: String, count: i32) -> Result<Vec<String>, String> {
    tauri::async_runtime::spawn_blocking(move || {
        if image_path.trim().is_empty() {
            return Err("Load an image first to extract its palette.".into());
        }
        let bin = resolve_engine_binary()?;
        let mut cmd = Command::new(&bin);
        cmd.args([
            "--image",
            &image_path,
            "--extract-palette",
            &count.clamp(2, 16).to_string(),
        ]);
        #[cfg(windows)]
        cmd.creation_flags(0x08000000);

        let output = cmd
            .output()
            .map_err(|e| format!("Failed running palette extraction: {e}"))?;
        if !output.status.success() {
            return Err(String::from_utf8_lossy(&output.stderr).trim().to_string());
        }
        let stdout = String::from_utf8_lossy(&output.stdout);
        serde_json::from_str::<Vec<String>>(stdout.trim())
            .map_err(|e| format!("Failed parsing extracted palette: {e}"))
    })
    .await
    .map_err(|e| format!("Extract task failed: {e}"))?
}

#[tauri::command]
fn list_palettes(app: AppHandle) -> Vec<CustomPalette> {
    let Ok(path) = config_file_path(&app, "palettes.json") else {
        return Vec::new();
    };
    fs::read_to_string(path)
        .ok()
        .and_then(|s| serde_json::from_str(&s).ok())
        .unwrap_or_default()
}

#[tauri::command]
fn save_custom_palette(app: AppHandle, name: String, colors: Vec<String>) -> Result<Vec<CustomPalette>, String> {
    let trimmed = name.trim().to_string();
    if trimmed.is_empty() || colors.len() < 2 {
        return Err("Palette needs a name and at least 2 colors.".into());
    }
    let mut items = list_palettes(app.clone());
    items.retain(|p| p.name.to_lowercase() != trimmed.to_lowercase());
    items.push(CustomPalette { name: trimmed, colors });
    let path = config_file_path(&app, "palettes.json")?;
    let json = serde_json::to_string_pretty(&items).map_err(|e| e.to_string())?;
    fs::write(path, json).map_err(|e| format!("Failed saving custom palette: {e}"))?;
    Ok(items)
}

#[tauri::command]
fn delete_custom_palette(app: AppHandle, name: String) -> Result<Vec<CustomPalette>, String> {
    let mut items = list_palettes(app.clone());
    items.retain(|p| p.name != name);
    let path = config_file_path(&app, "palettes.json")?;
    let json = serde_json::to_string_pretty(&items).map_err(|e| e.to_string())?;
    fs::write(path, json).map_err(|e| format!("Failed deleting custom palette: {e}"))?;
    Ok(items)
}

#[tauri::command]
fn list_recipes(app: AppHandle) -> Vec<StyleRecipe> {
    let Ok(path) = config_file_path(&app, "recipes.json") else {
        return Vec::new();
    };
    fs::read_to_string(path)
        .ok()
        .and_then(|s| serde_json::from_str(&s).ok())
        .unwrap_or_default()
}

#[tauri::command]
fn save_recipe(app: AppHandle, name: String, settings: serde_json::Value) -> Result<Vec<StyleRecipe>, String> {
    let trimmed = name.trim().to_string();
    if trimmed.is_empty() {
        return Err("Recipe name cannot be empty.".into());
    }
    let mut items = list_recipes(app.clone());
    items.retain(|r| r.name.to_lowercase() != trimmed.to_lowercase());
    items.push(StyleRecipe { name: trimmed, settings });
    let path = config_file_path(&app, "recipes.json")?;
    let json = serde_json::to_string_pretty(&items).map_err(|e| e.to_string())?;
    fs::write(path, json).map_err(|e| format!("Failed saving recipe: {e}"))?;
    Ok(items)
}

#[tauri::command]
fn delete_recipe(app: AppHandle, name: String) -> Result<Vec<StyleRecipe>, String> {
    let mut items = list_recipes(app.clone());
    items.retain(|r| r.name != name);
    let path = config_file_path(&app, "recipes.json")?;
    let json = serde_json::to_string_pretty(&items).map_err(|e| e.to_string())?;
    fs::write(path, json).map_err(|e| format!("Failed deleting recipe: {e}"))?;
    Ok(items)
}

#[tauri::command]
async fn pick_batch_files(app: AppHandle) -> Result<BatchPickResponse, String> {
    tauri::async_runtime::spawn_blocking(move || {
        let Some(picked) = app
            .dialog()
            .file()
            .add_filter("Images", &["png", "jpg", "jpeg", "webp"])
            .blocking_pick_files()
        else {
            return Ok(BatchPickResponse {
                cancelled: true,
                files: Vec::new(),
            });
        };

        let mut files = Vec::new();
        for fp in picked {
            let Ok(src_path) = fp.into_path() else { continue };
            let filename = src_path
                .file_name()
                .map(|n| n.to_string_lossy().to_string())
                .unwrap_or_else(|| "image.png".into());
            let Ok(raw) = fs::read(&src_path) else { continue };
            if let Ok(staged) = stage_media_bytes(&app, &raw, &filename) {
                if !staged.is_video && !staged.path.is_empty() {
                    files.push(BatchFileItem {
                        path: staged.path,
                        filename: staged.filename,
                        natural_width: staged.natural_width,
                        natural_height: staged.natural_height,
                    });
                }
            }
        }
        Ok(BatchPickResponse {
            cancelled: false,
            files,
        })
    })
    .await
    .map_err(|e| format!("Batch file picker failed: {e}"))?
}

#[tauri::command]
async fn pick_output_dir(app: AppHandle) -> Result<DirPickResponse, String> {
    tauri::async_runtime::spawn_blocking(move || {
        let Some(folder) = app.dialog().file().blocking_pick_folder() else {
            return Ok(DirPickResponse {
                cancelled: true,
                path: String::new(),
            });
        };
        let p = folder.into_path().map_err(|e| format!("Invalid folder: {e}"))?;
        Ok(DirPickResponse {
            cancelled: false,
            path: p.to_string_lossy().to_string(),
        })
    })
    .await
    .map_err(|e| format!("Folder picker failed: {e}"))?
}

#[derive(Debug, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct BatchInputItem {
    pub path: String,
    pub filename: String,
    #[serde(default)]
    pub natural_width: u32,
    #[serde(default)]
    pub natural_height: u32,
}

#[tauri::command]
async fn run_batch(
    app: AppHandle,
    req: RenderRequest,
    files: Vec<BatchInputItem>,
    output_dir: String,
    match_aspect: bool,
) -> Result<BatchRunResponse, String> {
    tauri::async_runtime::spawn_blocking(move || {
        if files.is_empty() {
            return Err("Add at least one image to the batch queue.".into());
        }
        let out_dir = PathBuf::from(&output_dir);
        fs::create_dir_all(&out_dir).map_err(|e| format!("Could not create output directory: {e}"))?;

        let ext = match req.format.as_str() {
            "gif" => "gif",
            "svg" => "svg",
            _ => "png",
        };
        let pal_slug = if req.custom_colors.len() >= 2 { "custom" } else { req.palette.as_str() };

        let mut succeeded = 0usize;
        let mut errors = Vec::new();

        for item in &files {
            let mut item_req = req.clone();
            item_req.mode = "image".into();
            item_req.image_path = item.path.clone();
            if match_aspect && item.natural_width > 0 && item.natural_height > 0 {
                let aspect = item.natural_width as f64 / item.natural_height as f64;
                let long_edge = req.width.max(req.height) as f64;
                if aspect >= 1.0 {
                    item_req.width = long_edge.round() as i32;
                    item_req.height = (long_edge / aspect).round().max(64.0) as i32;
                } else {
                    item_req.height = long_edge.round() as i32;
                    item_req.width = (long_edge * aspect).round().max(64.0) as i32;
                }
            }

            let stem = Path::new(&item.filename)
                .file_stem()
                .map(|s| s.to_string_lossy().to_string())
                .unwrap_or_else(|| "image".into());
            let out_file = out_dir.join(format!("{}_{}_{}.{}", stem, pal_slug, req.dither, ext));

            match invoke_engine(&app, &item_req, &out_file) {
                Ok(()) => succeeded += 1,
                Err(e) => errors.push(format!("{}: {}", item.filename, e)),
            }
        }

        let total = files.len();
        Ok(BatchRunResponse {
            total,
            succeeded,
            failed: total - succeeded,
            output_dir,
            errors,
        })
    })
    .await
    .map_err(|e| format!("Batch job failed: {e}"))?
}

fn parse_semver_tuple(v: &str) -> (u32, u32, u32) {
    let clean = v.trim().trim_start_matches('v');
    let mut parts = clean.split('.').map(|s| s.parse::<u32>().unwrap_or(0));
    (
        parts.next().unwrap_or(0),
        parts.next().unwrap_or(0),
        parts.next().unwrap_or(0),
    )
}

#[tauri::command]
async fn check_update(
    app: AppHandle,
    pending: State<'_, PendingUpdate>,
) -> Result<UpdateCheckResponse, String> {
    let current = env!("CARGO_PKG_VERSION").to_string();

    if let Ok(updater) = app.updater() {
        if let Ok(Some(update)) = updater.check().await {
            let version = update.version.clone();
            let notes = update.body.clone().unwrap_or_default();
            let tag = if version.starts_with('v') {
                version
            } else {
                format!("v{version}")
            };
            if let Ok(mut slot) = pending.0.lock() {
                *slot = Some(update);
            }
            return Ok(UpdateCheckResponse {
                current_version: current,
                latest_version: tag,
                has_update: true,
                can_auto_install: true,
                release_notes: notes,
                release_url: "https://github.com/natrej/super-dither/releases/latest".into(),
            });
        }
    }

    if let Ok(mut slot) = pending.0.lock() {
        *slot = None;
    }

    tauri::async_runtime::spawn_blocking(move || {
        let mut cmd = Command::new("curl");
        cmd.args([
            "-fsSL",
            "--max-time",
            "6",
            "-H",
            "User-Agent: super-dither-desktop",
            "-H",
            "Accept: application/vnd.github+json",
            "https://api.github.com/repos/natrej/super-dither/releases/latest",
        ]);
        #[cfg(windows)]
        cmd.creation_flags(0x08000000);

        let Ok(out) = cmd.output() else {
            return Ok(UpdateCheckResponse {
                current_version: current.clone(),
                latest_version: current,
                has_update: false,
                can_auto_install: false,
                release_notes: String::new(),
                release_url: "https://github.com/natrej/super-dither/releases".into(),
            });
        };
        if !out.status.success() {
            return Ok(UpdateCheckResponse {
                current_version: current.clone(),
                latest_version: current,
                has_update: false,
                can_auto_install: false,
                release_notes: String::new(),
                release_url: "https://github.com/natrej/super-dither/releases".into(),
            });
        }

        let json: serde_json::Value = serde_json::from_slice(&out.stdout).unwrap_or_default();
        let tag = json.get("tag_name").and_then(|v| v.as_str()).unwrap_or(&current).to_string();
        let html_url = json
            .get("html_url")
            .and_then(|v| v.as_str())
            .unwrap_or("https://github.com/natrej/super-dither/releases")
            .to_string();
        let has_update = parse_semver_tuple(&tag) > parse_semver_tuple(&current);

        Ok(UpdateCheckResponse {
            current_version: current,
            latest_version: tag,
            has_update,
            can_auto_install: false,
            release_notes: String::new(),
            release_url: html_url,
        })
    })
    .await
    .map_err(|e| format!("Update check failed: {e}"))?
}

#[tauri::command]
async fn install_update(
    app: AppHandle,
    pending: State<'_, PendingUpdate>,
) -> Result<(), String> {
    let update_opt = pending
        .0
        .lock()
        .map_err(|_| "Updater state lock failed.".to_string())?
        .take();

    let update = match update_opt {
        Some(u) => u,
        None => {
            let updater = app
                .updater()
                .map_err(|e| format!("Updater unavailable: {e}"))?;
            updater
                .check()
                .await
                .map_err(|e| format!("Update check failed: {e}"))?
                .ok_or_else(|| "No update available.".to_string())?
        }
    };

    update
        .download_and_install(|_, _| {}, || {})
        .await
        .map_err(|e| format!("Update installation failed: {e}"))?;

    app.restart();
}

#[tauri::command]
fn open_external_url(url: String) -> Result<(), String> {
    if !url.starts_with("https://") {
        return Err("Only https:// URLs can be opened.".into());
    }
    #[cfg(target_os = "macos")]
    let status = Command::new("open").arg(&url).status();
    #[cfg(target_os = "linux")]
    let status = Command::new("xdg-open").arg(&url).status();
    #[cfg(target_os = "windows")]
    let status = {
        let mut c = Command::new("cmd");
        c.args(["/C", "start", "", &url]);
        c.creation_flags(0x08000000);
        c.status()
    };

    status
        .map_err(|e| format!("Failed opening URL: {e}"))
        .map(|_| ())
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
    let path = config_file_path(&app, "keys.json")?;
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
        .plugin(tauri_plugin_updater::Builder::new().build())
        .manage(PendingUpdate(Mutex::new(None)))
        .invoke_handler(tauri::generate_handler![
            render_dither,
            export_file,
            pick_input_file,
            stage_upload,
            extract_palette,
            list_palettes,
            save_custom_palette,
            delete_custom_palette,
            list_recipes,
            save_recipe,
            delete_recipe,
            pick_batch_files,
            pick_output_dir,
            run_batch,
            check_update,
            install_update,
            open_external_url,
            get_settings,
            save_settings
        ])
        .run(tauri::generate_context!())
        .expect("error while running Super Dither desktop application");
}
