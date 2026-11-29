#!/usr/bin/env node
/**
 * Zero-dependency local Node.js development bridge for SUPER-DITHER STUDIO 1.1.
 * Serves `app/ui/` and routes `/api/*` calls directly to the native C++20 `super-dither` binary.
 */

import { execFile } from 'node:child_process';
import fs from 'node:fs';
import http from 'node:http';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { promisify } from 'node:util';

const execFileAsync = promisify(execFile);
const __dirname = path.dirname(fileURLToPath(import.meta.url));
const repoRoot = path.resolve(__dirname, '..');
const uiDir = path.join(__dirname, 'ui');
const binaryPath = path.join(repoRoot, process.platform === 'win32' ? 'super-dither.exe' : 'super-dither');
const tmpDir = path.join(os.tmpdir(), 'super-dither-studio');
const configDir = path.join(os.homedir(), '.config', 'super-dither-studio');

fs.mkdirSync(tmpDir, { recursive: true });
fs.mkdirSync(configDir, { recursive: true });

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.js': 'application/javascript; charset=utf-8',
  '.png': 'image/png',
  '.gif': 'image/gif',
  '.svg': 'image/svg+xml',
  '.json': 'application/json'
};

function readJsonFile(name, fallback) {
  try {
    return JSON.parse(fs.readFileSync(path.join(configDir, name), 'utf8'));
  } catch {
    return fallback;
  }
}

function writeJsonFile(name, data) {
  fs.writeFileSync(path.join(configDir, name), JSON.stringify(data, null, 2), { mode: 0o600 });
}

function readJsonBody(req) {
  return new Promise((resolve, reject) => {
    const chunks = [];
    req.on('data', (c) => chunks.push(c));
    req.on('end', () => {
      try {
        const txt = Buffer.concat(chunks).toString('utf8');
        resolve(txt ? JSON.parse(txt) : {});
      } catch (e) {
        reject(e);
      }
    });
    req.on('error', reject);
  });
}

function buildCliArgs(req, outPath) {
  const args = [];
  if (req.mode === 'image') {
    if (!req.imagePath) throw new Error('Please select an image first.');
    args.push('--image', req.imagePath);
  } else if (req.mode === 'video') {
    if (!req.videoFramesDir) throw new Error('Please load a video or animated GIF first.');
    if (req.format === 'gif') {
      args.push('--frames-dir', req.videoFramesDir);
    } else {
      if (!req.imagePath) throw new Error('No preview frame found.');
      args.push('--image', req.imagePath);
    }
  } else if (req.mode === 'obj') {
    if (!req.objPath) throw new Error('Please select a .obj 3D mesh first.');
    args.push('--obj', req.objPath, '--yaw', String(req.objYaw || 0), '--pitch', String(req.objPitch || 0));
  } else if (req.mode === 'prompt') {
    if (!req.promptText) throw new Error('Please enter a prompt first.');
    args.push('--prompt', req.promptText, '--provider', req.promptProvider || 'auto');
    if (req.rawPrompt) args.push('--raw-prompt');
  } else {
    throw new Error(`Unsupported render mode: ${req.mode}`);
  }

  args.push(
    '-w', String(req.width || 720),
    '-h', String(req.height || 900),
    '--dpi', String(req.dpi || 300),
    '--dot-scale', String(req.dotScale || 1),
    '--dither', req.dither || 'modulation',
    '--gamma', String(req.gamma ?? 1.0)
  );

  if (Array.isArray(req.customColors) && req.customColors.length >= 2) {
    args.push('--colors', req.customColors.join(','));
  } else {
    args.push('--palette', req.palette || 'marathon');
  }

  if (Math.abs(req.exposure || 0) > 1e-4) args.push('--exposure', String(req.exposure));
  if (Math.abs((req.contrast ?? 1.0) - 1.0) > 1e-4) args.push('--contrast', String(req.contrast));
  if (Math.abs(req.shadows || 0) > 1e-4) args.push('--shadows', String(req.shadows));
  if (Math.abs(req.highlights || 0) > 1e-4) args.push('--highlights', String(req.highlights));
  if ((req.sharpen || 0) > 1e-4) args.push('--sharpen', String(req.sharpen));
  if (req.invert) args.push('--invert');
  if (Math.abs(req.cropX || 0) > 1e-4) args.push('--crop-x', String(req.cropX));
  if (Math.abs(req.cropY || 0) > 1e-4) args.push('--crop-y', String(req.cropY));

  args.push(req.border ? '--border' : '--no-border');
  if (!req.glitchAccents) args.push('--no-glitch');
  if (!req.serpentine) args.push('--no-serpentine');

  if (req.format === 'svg') {
    args.push('--svg');
  } else if (req.format === 'gif') {
    args.push('--gif', '--frames', String(req.gifFrames || 24), '--fps', String(req.gifFps || 12));
  }
  args.push('-o', outPath);
  return args;
}

async function runSuperDither(req, explicitOutPath = null) {
  const ext = req.format === 'gif' ? 'gif' : req.format === 'svg' ? 'svg' : 'png';
  const outPath = explicitOutPath || path.join(tmpDir, `out_${Date.now()}_${Math.random().toString(36).slice(2)}.${ext}`);
  const keys = readJsonFile('keys.json', { geminiApiKey: '', openaiApiKey: '' });
  const env = { ...process.env };
  if (keys.geminiApiKey) env.GEMINI_API_KEY = keys.geminiApiKey;
  if (keys.openaiApiKey) env.OPENAI_API_KEY = keys.openaiApiKey;

  const args = buildCliArgs(req, outPath);
  try {
    await execFileAsync(binaryPath, args, { cwd: repoRoot, env, maxBuffer: 16 * 1024 * 1024 });
    if (explicitOutPath) return { savedPath: explicitOutPath };
    const buf = fs.readFileSync(outPath);
    const mime = ext === 'gif' ? 'image/gif' : ext === 'svg' ? 'image/svg+xml' : 'image/png';
    const palSlug = Array.isArray(req.customColors) && req.customColors.length >= 2 ? 'custom' : (req.palette || 'marathon');
    return {
      dataUrl: `data:${mime};base64,${buf.toString('base64')}`,
      byteSize: buf.length,
      width: req.width,
      height: req.height,
      suggestedName: `super_dither_${palSlug}_${req.dither}.${ext}`
    };
  } finally {
    if (!explicitOutPath) fs.rmSync(outPath, { force: true });
  }
}

async function handleApi(cmd, body) {
  if (cmd === 'stage_upload') {
    const safeName = path.basename(body.filename || 'upload.png').replace(/[^a-zA-Z0-9._-]/g, '_');
    const rawBuf = Buffer.from(body.dataBase64 || '', 'base64');
    const rawPath = path.join(tmpDir, `upload_${Date.now()}_${Math.random().toString(36).slice(2)}_${safeName}`);
    fs.writeFileSync(rawPath, rawBuf);
    const lower = safeName.toLowerCase();

    if (lower.endsWith('.obj')) {
      return { path: rawPath, filename: body.filename || safeName, previewUrl: '', naturalWidth: 0, naturalHeight: 0, isVideo: false, framesDir: '', frameCount: 0 };
    }

    if (lower.endsWith('.mp4') || lower.endsWith('.mov') || lower.endsWith('.webm') || lower.endsWith('.mkv')) {
      const framesDir = path.join(tmpDir, `frames_${Date.now()}`);
      fs.mkdirSync(framesDir, { recursive: true });
      await execFileAsync('ffmpeg', ['-y', '-i', rawPath, '-vf', "fps=12,scale='min(960,iw)':-2", '-frames:v', '48', path.join(framesDir, 'frame_%04d.png')]);
      fs.rmSync(rawPath, { force: true });
      const files = fs.readdirSync(framesDir).filter((f) => f.endsWith('.png')).sort();
      const firstPath = path.join(framesDir, files[0]);
      const { stdout } = await execFileAsync('python3', ['-c', 'import sys; from PIL import Image; im=Image.open(sys.argv[1]); print(im.width, im.height)', firstPath]);
      const [w, h] = stdout.trim().split(/\s+/).map(Number);
      const firstBuf = fs.readFileSync(firstPath);
      return { path: firstPath, filename: body.filename || safeName, previewUrl: `data:image/png;base64,${firstBuf.toString('base64')}`, naturalWidth: w || 0, naturalHeight: h || 0, isVideo: true, framesDir, frameCount: files.length };
    }

    if (lower.endsWith('.gif')) {
      const framesDir = path.join(tmpDir, `gif_${Date.now()}`);
      fs.mkdirSync(framesDir, { recursive: true });
      const { stdout } = await execFileAsync('python3', [
        '-c',
        `import sys, os
from PIL import Image, ImageSequence
im = Image.open(sys.argv[1])
frames = [f.convert("RGB") for f in ImageSequence.Iterator(im)]
if len(frames) > 1:
    limit = min(48, len(frames))
    for i in range(limit):
        idx = int(i * (len(frames)-1) / max(1, limit-1))
        frames[idx].save(os.path.join(sys.argv[2], f"frame_{i+1:04d}.png"), "PNG")
    print("VIDEO", len(frames), limit, frames[0].width, frames[0].height)
else:
    p = os.path.join(sys.argv[2], "single.png")
    frames[0].save(p, "PNG")
    print("SINGLE", 1, 1, frames[0].width, frames[0].height)`,
        rawPath,
        framesDir
      ]);
      fs.rmSync(rawPath, { force: true });
      const parts = stdout.trim().split(/\s+/);
      if (parts[0] === 'VIDEO') {
        const firstPath = path.join(framesDir, 'frame_0001.png');
        const buf = fs.readFileSync(firstPath);
        return { path: firstPath, filename: body.filename || safeName, previewUrl: `data:image/png;base64,${buf.toString('base64')}`, naturalWidth: Number(parts[3]), naturalHeight: Number(parts[4]), isVideo: true, framesDir, frameCount: Number(parts[2]) };
      }
      const singlePath = path.join(framesDir, 'single.png');
      const buf = fs.readFileSync(singlePath);
      return { path: singlePath, filename: body.filename || safeName, previewUrl: `data:image/png;base64,${buf.toString('base64')}`, naturalWidth: Number(parts[3]), naturalHeight: Number(parts[4]), isVideo: false, framesDir: '', frameCount: 1 };
    }

    const pngPath = rawPath + '.png';
    const { stdout } = await execFileAsync('python3', [
      '-c',
      'import sys; from PIL import Image; im=Image.open(sys.argv[1]).convert("RGB"); im.save(sys.argv[2], "PNG"); print(im.width, im.height)',
      rawPath,
      pngPath
    ]);
    fs.rmSync(rawPath, { force: true });
    const [w, h] = stdout.trim().split(/\s+/).map(Number);
    const pngBuf = fs.readFileSync(pngPath);
    return {
      path: pngPath,
      filename: body.filename || safeName,
      previewUrl: `data:image/png;base64,${pngBuf.toString('base64')}`,
      naturalWidth: w || 0,
      naturalHeight: h || 0,
      isVideo: false,
      framesDir: '',
      frameCount: 1
    };
  }

  if (cmd === 'render_dither' || cmd === 'export_file') {
    return runSuperDither(body.req || {});
  }

  if (cmd === 'extract_palette') {
    const { stdout } = await execFileAsync(binaryPath, [
      '--image', String(body.imagePath || ''),
      '--extract-palette', String(body.count || 6)
    ], { cwd: repoRoot });
    return JSON.parse(stdout.trim());
  }

  if (cmd === 'list_palettes') return readJsonFile('palettes.json', []);
  if (cmd === 'save_custom_palette') {
    const items = readJsonFile('palettes.json', []).filter((p) => p.name.toLowerCase() !== String(body.name || '').trim().toLowerCase());
    items.push({ name: String(body.name || '').trim(), colors: body.colors || [] });
    writeJsonFile('palettes.json', items);
    return items;
  }
  if (cmd === 'delete_custom_palette') {
    const items = readJsonFile('palettes.json', []).filter((p) => p.name !== body.name);
    writeJsonFile('palettes.json', items);
    return items;
  }

  if (cmd === 'list_recipes') return readJsonFile('recipes.json', []);
  if (cmd === 'save_recipe') {
    const items = readJsonFile('recipes.json', []).filter((r) => r.name.toLowerCase() !== String(body.name || '').trim().toLowerCase());
    items.push({ name: String(body.name || '').trim(), settings: body.settings || {} });
    writeJsonFile('recipes.json', items);
    return items;
  }
  if (cmd === 'delete_recipe') {
    const items = readJsonFile('recipes.json', []).filter((r) => r.name !== body.name);
    writeJsonFile('recipes.json', items);
    return items;
  }

  if (cmd === 'run_batch') {
    const outDir = body.outputDir || path.join(os.tmpdir(), 'super-dither-batch');
    fs.mkdirSync(outDir, { recursive: true });
    const files = body.files || [];
    const req = body.req || {};
    const ext = req.format === 'gif' ? 'gif' : req.format === 'svg' ? 'svg' : 'png';
    const palSlug = Array.isArray(req.customColors) && req.customColors.length >= 2 ? 'custom' : (req.palette || 'marathon');
    let succeeded = 0;
    const errors = [];
    for (const f of files) {
      const itemReq = { ...req, mode: 'image', imagePath: f.path };
      if (body.matchAspect && f.naturalWidth > 0 && f.naturalHeight > 0) {
        const aspect = f.naturalWidth / f.naturalHeight;
        const longEdge = Math.max(req.width || 1200, req.height || 1500);
        if (aspect >= 1) {
          itemReq.width = Math.round(longEdge);
          itemReq.height = Math.max(64, Math.round(longEdge / aspect));
        } else {
          itemReq.height = Math.round(longEdge);
          itemReq.width = Math.max(64, Math.round(longEdge * aspect));
        }
      }
      const stem = path.parse(f.filename || 'image').name;
      const outPath = path.join(outDir, `${stem}_${palSlug}_${req.dither}.${ext}`);
      try {
        await runSuperDither(itemReq, outPath);
        succeeded++;
      } catch (err) {
        errors.push(`${f.filename}: ${err.message}`);
      }
    }
    return { total: files.length, succeeded, failed: files.length - succeeded, outputDir: outDir, errors };
  }

  if (cmd === 'check_update') {
    return { currentVersion: '1.1.0', latestVersion: '1.1.0', hasUpdate: false, releaseUrl: 'https://github.com/natrej/super-dither/releases' };
  }

  if (cmd === 'open_external_url') return { ok: true };

  if (cmd === 'get_settings') return readJsonFile('keys.json', { geminiApiKey: '', openaiApiKey: '' });
  if (cmd === 'save_settings') {
    writeJsonFile('keys.json', {
      geminiApiKey: String(body.geminiApiKey || ''),
      openaiApiKey: String(body.openaiApiKey || '')
    });
    return { ok: true };
  }

  throw new Error(`Unknown API command: ${cmd}`);
}

const PORT = Number(process.env.PORT || 4173);
const server = http.createServer(async (req, res) => {
  try {
    const urlPath = (req.url || '/').split('?')[0];

    if (req.method === 'POST' && urlPath.startsWith('/api/')) {
      const cmd = urlPath.slice('/api/'.length);
      const body = await readJsonBody(req);
      const result = await handleApi(cmd, body);
      const json = JSON.stringify(result);
      res.writeHead(200, { 'Content-Type': 'application/json', 'Content-Length': Buffer.byteLength(json) });
      res.end(json);
      return;
    }

    const rel = urlPath === '/' ? 'index.html' : urlPath.replace(/^\/+/, '');
    const filePath = path.join(uiDir, rel);
    if (!filePath.startsWith(uiDir) || !fs.existsSync(filePath)) {
      res.writeHead(404);
      res.end('Not found');
      return;
    }
    res.writeHead(200, { 'Content-Type': MIME[path.extname(filePath)] || 'application/octet-stream' });
    fs.createReadStream(filePath).pipe(res);
  } catch (err) {
    const msg = JSON.stringify({ error: err.message || String(err) });
    res.writeHead(500, { 'Content-Type': 'application/json' });
    res.end(msg);
  }
});

server.listen(PORT, '127.0.0.1', () => {
  console.log(`SUPER-DITHER STUDIO 1.1 local bridge listening on http://127.0.0.1:${PORT}`);
  console.log(`Using C++20 engine: ${binaryPath}`);
});
