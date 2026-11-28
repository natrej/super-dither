#!/usr/bin/env node
/**
 * Zero-dependency local Node.js development bridge for SUPER-DITHER STUDIO.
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
const assetsDir = path.join(repoRoot, 'assets');
const binaryPath = path.join(repoRoot, process.platform === 'win32' ? 'super-dither.exe' : 'super-dither');
const tmpDir = path.join(os.tmpdir(), 'super-dither-studio');
const settingsPath = path.join(os.homedir(), '.config', 'super-dither-studio', 'keys.json');

fs.mkdirSync(tmpDir, { recursive: true });

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.js': 'application/javascript; charset=utf-8',
  '.png': 'image/png',
  '.gif': 'image/gif',
  '.svg': 'image/svg+xml',
  '.json': 'application/json'
};

const BUILTIN_SAMPLES = [
  { file: 'dungeon_skeleton_photo.png', label: 'Dungeon Skull',  defaultPalette: 'marathon',  defaultDither: 'modulation' },
  { file: 'werewolf_photo.png',         label: 'Werewolf',       defaultPalette: 'marathon',  defaultDither: 'modulation' },
  { file: 'moonlight_sea_photo.png',    label: 'Moonlight Sea',  defaultPalette: 'moonlight', defaultDither: 'modulation' },
  { file: 'sun_heavens_photo.png',      label: 'Sun Heavens',    defaultPalette: 'solar',     defaultDither: 'atkinson' },
  { file: 'baby_deer_photo.png',        label: 'Baby Deer',      defaultPalette: 'pastel',    defaultDither: 'jjn' }
];

function loadKeys() {
  try {
    return JSON.parse(fs.readFileSync(settingsPath, 'utf8'));
  } catch {
    return { geminiApiKey: '', openaiApiKey: '' };
  }
}

function saveKeys(keys) {
  fs.mkdirSync(path.dirname(settingsPath), { recursive: true });
  fs.writeFileSync(settingsPath, JSON.stringify(keys, null, 2), { mode: 0o600 });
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
    args.push('--image', req.imagePath);
  } else if (req.mode === 'obj') {
    args.push('--obj', req.objPath, '--yaw', String(req.objYaw || 0), '--pitch', String(req.objPitch || 0));
  } else if (req.mode === 'prompt') {
    args.push('--prompt', req.promptText, '--provider', req.promptProvider || 'auto');
    if (req.rawPrompt) args.push('--raw-prompt');
  } else {
    args.push('--scene', req.sceneName || 'dungeon');
    if (req.sceneName === 'dungeon' && req.sceneCloseup) args.push('--closeup');
    if (req.sceneName === 'flower') args.push('--openness', String(req.sceneOpenness || 1.0));
  }

  args.push(
    '-w', String(req.width || 720),
    '-h', String(req.height || 900),
    '--dpi', String(req.dpi || 300),
    '--dot-scale', String(req.dotScale || 1),
    '--dither', req.dither || 'modulation',
    '--palette', req.palette || 'marathon',
    '--gamma', String(req.gamma || 1.0),
    req.border ? '--border' : '--no-border',
    '-o', outPath
  );

  if (!req.glitchAccents) args.push('--no-glitch');
  if (!req.serpentine) args.push('--no-serpentine');
  if (req.format === 'gif') {
    args.push('--gif', '--frames', String(req.gifFrames || 24), '--fps', String(req.gifFps || 12));
  }
  return args;
}

async function runSuperDither(req) {
  const ext = req.format === 'gif' ? 'gif' : 'png';
  const outPath = path.join(tmpDir, `out_${Date.now()}_${Math.random().toString(36).slice(2)}.${ext}`);
  const keys = loadKeys();
  const env = { ...process.env };
  if (keys.geminiApiKey) env.GEMINI_API_KEY = keys.geminiApiKey;
  if (keys.openaiApiKey) env.OPENAI_API_KEY = keys.openaiApiKey;

  const args = buildCliArgs(req, outPath);
  try {
    await execFileAsync(binaryPath, args, { cwd: repoRoot, env, maxBuffer: 8 * 1024 * 1024 });
    const buf = fs.readFileSync(outPath);
    const mime = ext === 'gif' ? 'image/gif' : 'image/png';
    return {
      dataUrl: `data:${mime};base64,${buf.toString('base64')}`,
      byteSize: buf.length,
      width: req.width,
      height: req.height,
      suggestedName: `super_dither_${req.palette}_${req.dither}.${ext}`
    };
  } finally {
    fs.rmSync(outPath, { force: true });
  }
}

async function handleApi(cmd, body) {
  if (cmd === 'list_samples') {
    const samples = [];
    for (const s of BUILTIN_SAMPLES) {
      const full = path.join(assetsDir, s.file);
      if (fs.existsSync(full)) {
        samples.push({
          label: s.label,
          filename: s.file,
          path: full,
          previewUrl: `/assets/${s.file}`,
          defaultPalette: s.defaultPalette,
          defaultDither: s.defaultDither
        });
      }
    }
    return { samples };
  }

  if (cmd === 'stage_upload') {
    const safeName = path.basename(body.filename || 'upload.png').replace(/[^a-zA-Z0-9._-]/g, '_');
    const rawBuf = Buffer.from(body.dataBase64 || '', 'base64');
    const rawPath = path.join(tmpDir, `upload_${Date.now()}_${safeName}`);
    fs.writeFileSync(rawPath, rawBuf);

    const lower = safeName.toLowerCase();
    if (lower.endsWith('.jpg') || lower.endsWith('.jpeg') || lower.endsWith('.webp')) {
      const pngPath = rawPath + '.png';
      await execFileAsync('python3', [
        '-c',
        'import sys; from PIL import Image; Image.open(sys.argv[1]).convert("RGB").save(sys.argv[2], "PNG")',
        rawPath,
        pngPath
      ]);
      fs.rmSync(rawPath, { force: true });
      const pngBuf = fs.readFileSync(pngPath);
      return {
        path: pngPath,
        previewUrl: `data:image/png;base64,${pngBuf.toString('base64')}`
      };
    }

    return {
      path: rawPath,
      previewUrl: lower.endsWith('.png') ? `data:image/png;base64,${rawBuf.toString('base64')}` : ''
    };
  }

  if (cmd === 'render_dither' || cmd === 'export_file') {
    return runSuperDither(body.req || {});
  }

  if (cmd === 'get_settings') {
    return loadKeys();
  }

  if (cmd === 'save_settings') {
    saveKeys({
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

    if (urlPath.startsWith('/assets/')) {
      const assetName = path.basename(urlPath);
      const assetPath = path.join(assetsDir, assetName);
      if (fs.existsSync(assetPath)) {
        res.writeHead(200, { 'Content-Type': MIME[path.extname(assetPath)] || 'application/octet-stream' });
        fs.createReadStream(assetPath).pipe(res);
        return;
      }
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
  console.log(`SUPER-DITHER STUDIO local bridge listening on http://127.0.0.1:${PORT}`);
  console.log(`Using C++20 engine: ${binaryPath}`);
});
