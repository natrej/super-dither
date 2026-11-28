#!/usr/bin/env node
/**
 * Builds the native C++20 `super-dither` binary for the current OS/architecture
 * and copies it into `src-tauri/binaries/super-dither-<target-triple>[.exe]`
 * along with `scripts/generate_base.py` so Tauri bundles both cleanly.
 */

import { execFileSync, execSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const appDir = path.resolve(__dirname, '..');
const repoRoot = path.resolve(appDir, '..');
const binDir = path.join(appDir, 'src-tauri', 'binaries');
const resDir = path.join(appDir, 'src-tauri', 'resources', 'scripts');

function detectTargetTriple() {
  if (process.env.TAURI_ENV_TARGET_TRIPLE) {
    return process.env.TAURI_ENV_TARGET_TRIPLE;
  }
  try {
    const out = execSync('rustc -vV', { encoding: 'utf8' });
    const match = out.match(/^host:\s+(.+)$/m);
    if (match) return match[1].trim();
  } catch {
    // Fallback below
  }
  const archMap = { arm64: 'aarch64', x64: 'x86_64' };
  const arch = archMap[process.arch] || process.arch;
  if (process.platform === 'darwin') return `${arch}-apple-darwin`;
  if (process.platform === 'win32') return `${arch}-pc-windows-msvc`;
  return `${arch}-unknown-linux-gnu`;
}

function buildEngine(outputBinary, triple) {
  const srcMain = path.join(repoRoot, 'src', 'main.cpp');
  fs.mkdirSync(path.dirname(outputBinary), { recursive: true });

  if (process.platform === 'darwin') {
    const archFlag = triple.startsWith('aarch64') ? 'arm64' : 'x86_64';
    // Link only Apple system frameworks/libz so the bundled .dmg runs on any Mac without Homebrew
    const args = ['-std=c++20', '-O3', '-arch', archFlag, srcMain, '-o', outputBinary, '-lz'];
    console.log('[prepare-sidecar] clang++', args.join(' '));
    execFileSync('clang++', args, { stdio: 'inherit', cwd: repoRoot });
  } else if (process.platform === 'win32') {
    // Build with MinGW-w64 g++ (static runtime so zero external DLLs needed on end-user machines)
    const args = [
      '-std=c++20', '-O3', '-fopenmp',
      srcMain, '-o', outputBinary,
      '-lz', '-static-libgcc', '-static-libstdc++', '-static', '-lpthread'
    ];
    console.log('[prepare-sidecar] g++', args.join(' '));
    execFileSync('g++', args, { stdio: 'inherit', cwd: repoRoot });
  } else {
    const args = ['-std=c++20', '-O3', '-fopenmp', srcMain, '-o', outputBinary, '-lz', '-fopenmp'];
    console.log('[prepare-sidecar] g++', args.join(' '));
    execFileSync('g++', args, { stdio: 'inherit', cwd: repoRoot });
  }
}

const triple = detectTargetTriple();
const ext = process.platform === 'win32' ? '.exe' : '';
const sidecarPath = path.join(binDir, `super-dither-${triple}${ext}`);

console.log(`[prepare-sidecar] Target triple: ${triple}`);
buildEngine(sidecarPath, triple);

// Bundle scripts/generate_base.py for --prompt support inside desktop packages
fs.mkdirSync(resDir, { recursive: true });
fs.copyFileSync(
  path.join(repoRoot, 'scripts', 'generate_base.py'),
  path.join(resDir, 'generate_base.py')
);

// Bundle studio specimen photographs so standalone desktop installs have instant samples
const assetsSrc = path.join(repoRoot, 'assets');
const assetsDest = path.join(appDir, 'src-tauri', 'resources', 'assets');
fs.mkdirSync(assetsDest, { recursive: true });
if (fs.existsSync(assetsSrc)) {
  for (const name of fs.readdirSync(assetsSrc)) {
    if (name.endsWith('.png')) {
      fs.copyFileSync(path.join(assetsSrc, name), path.join(assetsDest, name));
    }
  }
}

console.log(`[prepare-sidecar] Ready: ${sidecarPath}`);
