// ============================================================================
// SUPER-DITHER STUDIO — Unified Tauri v2 + Local Dev Bridge Controller
// ============================================================================

const PALETTES = [
  { id: 'marathon',  label: 'Marathon',  colors: ['#000000', '#6e0000', '#ec0006', '#ff121c', '#f6e0e0'] },
  { id: 'solar',     label: 'Solar',     colors: ['#080a12', '#222230', '#6c4620', '#bc802a', '#eebc4e', '#fefae8'] },
  { id: 'moonlight', label: 'Moonlight', colors: ['#090e1a', '#152544', '#2e4c74', '#6288aa', '#a8c2d6', '#f2d692', '#f6f2e7'] },
  { id: 'pastel',    label: 'Pastel',    colors: ['#3a3042', '#8e6256', '#de9e86', '#f2c0ce', '#9cc2a6', '#b8ceea', '#faf5ec'] },
  { id: 'brimstone', label: 'Brimstone', colors: ['#0e0b10', '#3a1119', '#8e1b22', '#d0381e', '#ec7422', '#f4be4a', '#f7f1e2'] },
  { id: 'risograph', label: 'Risograph', colors: ['#171821', '#982236', '#e2808a', '#1f4f3e', '#66926d', '#d9a038', '#f6f1e6'] },
  { id: 'ink',       label: 'Archival Ink', colors: ['#141318', '#f5f1e8'] },
  { id: 'etching',   label: 'Etching',   colors: ['#131217', '#f4efe4'] },
  { id: 'obsidian',  label: 'Obsidian',  colors: ['#0b0b10', '#f2ece0'] },
  { id: 'noir',      label: 'Noir',      colors: ['#0e0f14', '#f3eee3'] },
  { id: 'cobalt',    label: 'Cobalt',    colors: ['#112a4c', '#f6f3eb'] },
  { id: 'sanguine',  label: 'Sanguine',  colors: ['#60101a', '#f5efe3'] }
];

const SIZE_PRESETS = {
  print300: { width: 2400, height: 3000, dpi: 300, dotScale: 2 },
  print150: { width: 1200, height: 1500, dpi: 150, dotScale: 1 },
  retro72:  { width: 576,  height: 720,  dpi: 72,  dotScale: 1 },
  square:   { width: 2048, height: 2048, dpi: 300, dotScale: 2 }
};

const isTauri = () => Boolean(window.__TAURI_INTERNALS__ && typeof window.__TAURI_INTERNALS__.invoke === 'function');

async function backendInvoke(cmd, payload = {}) {
  if (isTauri()) {
    return window.__TAURI_INTERNALS__.invoke(cmd, payload);
  }
  const resp = await fetch(`/api/${cmd}`, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(payload)
  });
  const data = await resp.json();
  if (!resp.ok || data.error) {
    throw new Error(data.error || `Request failed (${resp.status})`);
  }
  return data;
}

const state = {
  mode: 'image',          // image | prompt | obj | scene
  format: 'png',          // png | gif
  imagePath: '',
  imageLabel: '',
  imageDataUrl: '',       // original source image for split-compare
  objPath: '',
  objLabel: '',
  objYaw: 0,
  objPitch: 0,
  promptText: '',
  promptProvider: 'auto',
  promptEnhance: true,
  sceneName: 'dungeon',
  sceneCloseup: true,
  sceneOpenness: 1.0,
  palette: 'marathon',
  dither: 'modulation',
  dotScale: 2,
  gamma: 1.0,
  border: false,
  glitchAccents: true,
  serpentine: true,
  width: 2400,
  height: 3000,
  dpi: 300,
  gifFrames: 24,
  gifFps: 12,
  zoom: 'fit',
  compare: false,
  comparePct: 50,
  samples: [],
  renderSeq: 0,
  debounceTimer: null
};

// DOM References
const el = {
  tabs: document.querySelectorAll('.mode-tab'),
  formatBtns: document.querySelectorAll('.format-btn'),
  btnExport: document.getElementById('btn-export'),
  btnSettings: document.getElementById('btn-settings'),
  dropZone: document.getElementById('drop-zone'),
  specimenFrame: document.getElementById('specimen-frame'),
  previewImg: document.getElementById('preview-img'),
  sourceImg: document.getElementById('source-img'),
  compareLayer: document.getElementById('compare-layer'),
  compareHandle: document.getElementById('compare-handle'),
  stageBusy: document.getElementById('stage-busy'),
  busyLabel: document.getElementById('busy-label'),
  stageEmpty: document.getElementById('stage-empty'),
  sampleStrip: document.getElementById('sample-strip'),
  telemetry: document.getElementById('telemetry'),
  sourceMeta: document.getElementById('source-meta'),
  sourceGroups: document.querySelectorAll('.source-group'),
  imageFileName: document.getElementById('image-file-name'),
  btnBrowseImage: document.getElementById('btn-browse-image'),
  fileInputImage: document.getElementById('file-input-image'),
  promptInput: document.getElementById('prompt-input'),
  promptProvider: document.getElementById('prompt-provider'),
  promptEnhance: document.getElementById('prompt-enhance'),
  btnGeneratePrompt: document.getElementById('btn-generate-prompt'),
  objFileName: document.getElementById('obj-file-name'),
  btnBrowseObj: document.getElementById('btn-browse-obj'),
  fileInputObj: document.getElementById('file-input-obj'),
  objYaw: document.getElementById('obj-yaw'),
  objYawVal: document.getElementById('obj-yaw-val'),
  objPitch: document.getElementById('obj-pitch'),
  objPitchVal: document.getElementById('obj-pitch-val'),
  sceneSelect: document.getElementById('scene-select'),
  sceneCloseupRow: document.getElementById('scene-closeup-row'),
  sceneCloseup: document.getElementById('scene-closeup'),
  sceneOpennessRow: document.getElementById('scene-openness-row'),
  sceneOpenness: document.getElementById('scene-openness'),
  sceneOpennessVal: document.getElementById('scene-openness-val'),
  paletteGrid: document.getElementById('palette-grid'),
  paletteMeta: document.getElementById('palette-meta'),
  ditherSelect: document.getElementById('dither-select'),
  ditherMeta: document.getElementById('dither-meta'),
  dotScale: document.getElementById('dot-scale'),
  dotScaleVal: document.getElementById('dot-scale-val'),
  gammaSlider: document.getElementById('gamma-slider'),
  gammaVal: document.getElementById('gamma-val'),
  optBorder: document.getElementById('opt-border'),
  optGlitchRow: document.getElementById('opt-glitch-row'),
  optGlitch: document.getElementById('opt-glitch'),
  optSerpentineRow: document.getElementById('opt-serpentine-row'),
  optSerpentine: document.getElementById('opt-serpentine'),
  sizePresets: document.querySelectorAll('#size-presets .chip-btn'),
  printSizeMeta: document.getElementById('print-size-meta'),
  outWidth: document.getElementById('out-width'),
  outHeight: document.getElementById('out-height'),
  outDpi: document.getElementById('out-dpi'),
  fieldDpi: document.getElementById('field-dpi'),
  gifControls: document.getElementById('gif-controls'),
  gifFrames: document.getElementById('gif-frames'),
  gifFps: document.getElementById('gif-fps'),
  btnViewFit: document.getElementById('btn-view-fit'),
  btnView100: document.getElementById('btn-view-100'),
  btnCompare: document.getElementById('btn-compare'),
  settingsDialog: document.getElementById('settings-dialog'),
  settingsForm: document.getElementById('settings-form'),
  btnCloseSettings: document.getElementById('btn-close-settings'),
  btnCancelSettings: document.getElementById('btn-cancel-settings'),
  keyGemini: document.getElementById('key-gemini'),
  keyOpenai: document.getElementById('key-openai'),
  toast: document.getElementById('toast')
};

let toastTimer = null;
function showToast(msg, duration = 3200) {
  el.toast.textContent = msg;
  el.toast.hidden = false;
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => { el.toast.hidden = true; }, duration);
}

function buildPaletteGrid() {
  el.paletteGrid.innerHTML = '';
  for (const p of PALETTES) {
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = 'palette-card' + (p.id === state.palette ? ' is-active' : '');
    btn.dataset.palette = p.id;
    btn.setAttribute('role', 'radio');
    btn.setAttribute('aria-checked', String(p.id === state.palette));

    const name = document.createElement('span');
    name.className = 'palette-name';
    name.textContent = p.label;

    const bar = document.createElement('div');
    bar.className = 'swatch-bar';
    for (const hex of p.colors) {
      const chip = document.createElement('span');
      chip.className = 'swatch-chip';
      chip.style.background = hex;
      bar.appendChild(chip);
    }

    btn.appendChild(name);
    btn.appendChild(bar);
    btn.addEventListener('click', () => {
      state.palette = p.id;
      syncUI();
      scheduleRender(true);
    });
    el.paletteGrid.appendChild(btn);
  }
}

function buildSampleStrip() {
  el.sampleStrip.innerHTML = '';
  for (const s of state.samples) {
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = 'chip-btn' + (state.mode === 'image' && state.imagePath === s.path ? ' is-active' : '');
    btn.textContent = s.label;
    btn.addEventListener('click', () => {
      state.mode = 'image';
      state.imagePath = s.path;
      state.imageLabel = s.filename;
      state.imageDataUrl = s.previewUrl || '';
      if (s.defaultPalette) state.palette = s.defaultPalette;
      if (s.defaultDither) state.dither = s.defaultDither;
      syncUI();
      scheduleRender(true);
    });
    el.sampleStrip.appendChild(btn);
  }
}

function syncUI() {
  // Mode tabs
  el.tabs.forEach((t) => {
    const active = t.dataset.mode === state.mode;
    t.classList.toggle('is-active', active);
    t.setAttribute('aria-selected', String(active));
  });
  el.sourceGroups.forEach((g) => {
    g.hidden = g.dataset.for !== state.mode;
  });
  const modeNames = { image: 'Image', prompt: 'AI Prompt', obj: '3D Mesh', scene: 'Procedural' };
  el.sourceMeta.textContent = modeNames[state.mode];

  // Format switch
  el.formatBtns.forEach((b) => b.classList.toggle('is-active', b.dataset.format === state.format));
  el.btnExport.textContent = state.format === 'gif' ? 'Export GIF' : 'Export PNG';
  el.gifControls.hidden = state.format !== 'gif';
  el.fieldDpi.hidden = state.format === 'gif';

  // Source fields
  el.imageFileName.textContent = state.imageLabel || 'No image selected';
  el.objFileName.textContent = state.objLabel || 'No .obj selected';
  el.sceneCloseupRow.hidden = state.sceneName !== 'dungeon';
  el.sceneOpennessRow.hidden = state.sceneName !== 'flower';

  // Palette cards
  const palObj = PALETTES.find((p) => p.id === state.palette);
  el.paletteMeta.textContent = palObj ? palObj.label : state.palette;
  el.paletteGrid.querySelectorAll('.palette-card').forEach((card) => {
    const active = card.dataset.palette === state.palette;
    card.classList.toggle('is-active', active);
    card.setAttribute('aria-checked', String(active));
  });

  // Dither controls
  el.ditherSelect.value = state.dither;
  const ditherLabels = {
    modulation: 'Modulation',
    atkinson: 'Atkinson',
    jjn: 'JJN',
    floyd: 'Floyd',
    stucki: 'Stucki',
    bayer8: 'Bayer 8×8'
  };
  el.ditherMeta.textContent = ditherLabels[state.dither] || state.dither;
  el.dotScale.value = String(state.dotScale);
  el.dotScaleVal.textContent = `${state.dotScale} px`;
  el.gammaSlider.value = String(state.gamma);
  el.gammaVal.textContent = state.gamma.toFixed(2);
  el.optBorder.checked = state.border;
  el.optGlitch.checked = state.glitchAccents;
  el.optSerpentine.checked = state.serpentine;

  const isMod = state.dither === 'modulation';
  el.optGlitchRow.hidden = !isMod || !['marathon', 'moonlight', 'solar'].includes(state.palette);
  el.optSerpentineRow.hidden = isMod || state.dither === 'bayer8';

  // Output spec
  el.outWidth.value = String(state.width);
  el.outHeight.value = String(state.height);
  el.outDpi.value = String(state.dpi);
  el.gifFrames.value = String(state.gifFrames);
  el.gifFps.value = String(state.gifFps);

  if (state.format === 'gif') {
    const secs = (state.gifFrames / Math.max(1, state.gifFps)).toFixed(1);
    el.printSizeMeta.textContent = `${secs}s loop`;
  } else {
    const wIn = (state.width / Math.max(1, state.dpi)).toFixed(1);
    const hIn = (state.height / Math.max(1, state.dpi)).toFixed(1);
    el.printSizeMeta.textContent = `${wIn}" × ${hIn}"`;
  }

  // Compare toggle only active in image PNG mode with a loaded source
  const canCompare = state.mode === 'image' && Boolean(state.imageDataUrl) && state.format === 'png';
  el.btnCompare.disabled = !canCompare;
  if (!canCompare && state.compare) {
    state.compare = false;
  }
  el.btnCompare.classList.toggle('is-active', state.compare);
  el.compareLayer.hidden = !state.compare;
  el.compareHandle.hidden = !state.compare;
  if (state.compare && state.imageDataUrl) {
    el.sourceImg.src = state.imageDataUrl;
    applyCompareSplit(state.comparePct);
  }

  // Zoom toggle
  el.btnViewFit.classList.toggle('is-active', state.zoom === 'fit');
  el.btnView100.classList.toggle('is-active', state.zoom === '100');
  el.specimenFrame.classList.toggle('is-zoom-100', state.zoom === '100');

  buildSampleStrip();
}

function applyCompareSplit(pct) {
  state.comparePct = Math.max(2, Math.min(98, pct));
  el.compareLayer.style.clipPath = `inset(0 ${100 - state.comparePct}% 0 0)`;
  el.compareHandle.style.left = `${state.comparePct}%`;
}

function buildRenderRequest(isExport = false) {
  // Fast crisp studio preview size; full export uses exact user print/GIF resolution
  const aspect = state.width / Math.max(1, state.height);
  let rw = state.width;
  let rh = state.height;
  let rDot = state.dotScale;
  let rFrames = state.gifFrames;

  if (!isExport) {
    const maxPreviewH = state.format === 'gif' ? 600 : 960;
    if (rh > maxPreviewH) {
      rh = maxPreviewH;
      rw = Math.max(128, Math.round(rh * aspect));
      const scaleRatio = state.height / rh;
      rDot = Math.max(1, Math.round(state.dotScale / Math.max(1, scaleRatio * 0.55)));
    }
    if (state.format === 'gif') {
      rFrames = Math.min(18, state.gifFrames);
    }
  }

  return {
    mode: state.mode,
    format: state.format,
    imagePath: state.imagePath,
    objPath: state.objPath,
    objYaw: state.objYaw,
    objPitch: state.objPitch,
    promptText: state.promptText,
    promptProvider: state.promptProvider,
    rawPrompt: !state.promptEnhance,
    sceneName: state.sceneName,
    sceneCloseup: state.sceneCloseup,
    sceneOpenness: state.sceneOpenness,
    palette: state.palette,
    dither: state.dither,
    dotScale: rDot,
    gamma: state.gamma,
    border: state.border,
    glitchAccents: state.glitchAccents,
    serpentine: state.serpentine,
    width: rw,
    height: rh,
    dpi: state.dpi,
    gifFrames: rFrames,
    gifFps: state.gifFps
  };
}

function scheduleRender(immediate = false) {
  // Never auto-trigger paid API calls on Prompt mode unless user clicks Generate
  if (state.mode === 'prompt') return;
  if (state.mode === 'image' && !state.imagePath) {
    el.specimenFrame.hidden = true;
    el.stageEmpty.hidden = false;
    return;
  }
  if (state.mode === 'obj' && !state.objPath) {
    el.specimenFrame.hidden = true;
    el.stageEmpty.hidden = false;
    return;
  }
  clearTimeout(state.debounceTimer);
  state.debounceTimer = setTimeout(() => runPreviewRender(), immediate ? 10 : 160);
}

async function runPreviewRender() {
  const seq = ++state.renderSeq;
  el.stageEmpty.hidden = true;
  el.stageBusy.hidden = false;
  el.busyLabel.textContent = state.mode === 'prompt'
    ? 'Generating photorealistic plate & dithering…'
    : state.format === 'gif'
      ? 'Encoding looping GIF…'
      : 'Rendering preview…';

  try {
    const req = buildRenderRequest(false);
    const t0 = performance.now();
    const res = await backendInvoke('render_dither', { req });
    if (seq !== state.renderSeq) return;

    el.specimenFrame.hidden = false;
    el.previewImg.src = res.dataUrl;
    if (res.sourceDataUrl) {
      state.imageDataUrl = res.sourceDataUrl;
      if (state.compare) el.sourceImg.src = state.imageDataUrl;
    }
    const elapsed = Math.round(performance.now() - t0);
    const kb = Math.round((res.byteSize || 0) / 1024);
    const fmtTag = state.format === 'gif'
      ? `${res.width}×${res.height} GIF (${req.gifFrames}f @ ${state.gifFps}fps)`
      : `${res.width}×${res.height} preview → ${state.width}×${state.height} @ ${state.dpi} DPI`;
    el.telemetry.textContent = `${fmtTag} · ${kb} KB · ${elapsed}ms`;
  } catch (err) {
    if (seq !== state.renderSeq) return;
    showToast(err.message || 'Render failed', 4800);
    el.telemetry.textContent = 'Error';
  } finally {
    if (seq === state.renderSeq) {
      el.stageBusy.hidden = true;
    }
  }
}

async function runFullExport() {
  if (state.mode === 'image' && !state.imagePath) {
    showToast('Select or drop an image first.');
    return;
  }
  if (state.mode === 'obj' && !state.objPath) {
    showToast('Select or drop a .obj mesh first.');
    return;
  }
  if (state.mode === 'prompt' && !state.promptText.trim()) {
    showToast('Enter a subject prompt first.');
    return;
  }

  el.btnExport.disabled = true;
  el.stageBusy.hidden = false;
  el.busyLabel.textContent = state.format === 'gif'
    ? `Exporting ${state.width}×${state.height} GIF (${state.gifFrames} frames)…`
    : `Exporting ${state.width}×${state.height} @ ${state.dpi} DPI PNG…`;

  try {
    const req = buildRenderRequest(true);
    const res = await backendInvoke('export_file', { req });
    if (res.cancelled) return;

    if (res.savedPath) {
      showToast(`Saved ${res.savedPath}`);
    } else if (res.dataUrl) {
      // Browser dev-server fallback download
      const a = document.createElement('a');
      a.href = res.dataUrl;
      a.download = res.suggestedName || `super_dither.${state.format}`;
      a.click();
      showToast(`Exported ${a.download}`);
    }
  } catch (err) {
    showToast(err.message || 'Export failed', 4800);
  } finally {
    el.btnExport.disabled = false;
    el.stageBusy.hidden = true;
  }
}

async function handleUploadedFile(file) {
  if (!file) return;
  const lower = file.name.toLowerCase();
  const isObjFile = lower.endsWith('.obj');
  const isImgFile = lower.endsWith('.png') || lower.endsWith('.jpg') || lower.endsWith('.jpeg') || lower.endsWith('.webp');
  if (!isObjFile && !isImgFile) {
    showToast('Unsupported file type. Drop PNG, JPG, WebP, or .OBJ.');
    return;
  }

  const base64 = await new Promise((resolve, reject) => {
    const reader = new FileReader();
    reader.onload = () => {
      const s = String(reader.result || '');
      resolve(s.includes(',') ? s.split(',')[1] : s);
    };
    reader.onerror = () => reject(new Error('Failed to read file'));
    reader.readAsDataURL(file);
  });

  try {
    const res = await backendInvoke('stage_upload', {
      filename: file.name,
      dataBase64: base64
    });
    if (isObjFile) {
      state.mode = 'obj';
      state.objPath = res.path;
      state.objLabel = file.name;
    } else {
      state.mode = 'image';
      state.imagePath = res.path;
      state.imageLabel = file.name;
      state.imageDataUrl = res.previewUrl || '';
    }
    syncUI();
    scheduleRender(true);
  } catch (err) {
    showToast(err.message || 'Failed to load file');
  }
}

async function openNativeFilePicker(kind) {
  if (isTauri()) {
    try {
      const res = await backendInvoke('pick_input_file', { kind });
      if (!res || res.cancelled) return;
      if (kind === 'obj') {
        state.mode = 'obj';
        state.objPath = res.path;
        state.objLabel = res.filename;
      } else {
        state.mode = 'image';
        state.imagePath = res.path;
        state.imageLabel = res.filename;
        state.imageDataUrl = res.previewUrl || '';
      }
      syncUI();
      scheduleRender(true);
    } catch (err) {
      showToast(err.message || 'Could not open file');
    }
  } else {
    (kind === 'obj' ? el.fileInputObj : el.fileInputImage).click();
  }
}

function wireEvents() {
  // Mode tabs
  el.tabs.forEach((tab) => {
    tab.addEventListener('click', () => {
      state.mode = tab.dataset.mode;
      syncUI();
      if (state.mode !== 'prompt') scheduleRender(true);
    });
  });

  // Format switch (PNG / GIF)
  el.formatBtns.forEach((btn) => {
    btn.addEventListener('click', () => {
      const next = btn.dataset.format;
      if (next === state.format) return;
      state.format = next;
      if (next === 'gif') {
        state.width = 720;
        state.height = 900;
        state.dotScale = 1;
        state.dither = 'modulation';
      } else {
        state.width = 2400;
        state.height = 3000;
        state.dpi = 300;
        state.dotScale = 2;
      }
      syncUI();
      scheduleRender(true);
    });
  });

  // File pickers
  el.btnBrowseImage.addEventListener('click', () => openNativeFilePicker('image'));
  el.btnBrowseObj.addEventListener('click', () => openNativeFilePicker('obj'));
  el.fileInputImage.addEventListener('change', (e) => handleUploadedFile(e.target.files?.[0]));
  el.fileInputObj.addEventListener('change', (e) => handleUploadedFile(e.target.files?.[0]));

  // Drag & drop anywhere on the stage
  let dragDepth = 0;
  el.dropZone.addEventListener('dragenter', (e) => {
    e.preventDefault();
    dragDepth++;
    el.dropZone.classList.add('is-dragover');
  });
  el.dropZone.addEventListener('dragover', (e) => e.preventDefault());
  el.dropZone.addEventListener('dragleave', () => {
    dragDepth = Math.max(0, dragDepth - 1);
    if (dragDepth === 0) el.dropZone.classList.remove('is-dragover');
  });
  el.dropZone.addEventListener('drop', (e) => {
    e.preventDefault();
    dragDepth = 0;
    el.dropZone.classList.remove('is-dragover');
    handleUploadedFile(e.dataTransfer?.files?.[0]);
  });

  // Prompt controls
  el.promptInput.addEventListener('input', () => { state.promptText = el.promptInput.value; });
  el.promptProvider.addEventListener('change', () => { state.promptProvider = el.promptProvider.value; });
  el.promptEnhance.addEventListener('change', () => { state.promptEnhance = el.promptEnhance.checked; });
  el.btnGeneratePrompt.addEventListener('click', () => {
    state.promptText = el.promptInput.value.trim();
    if (!state.promptText) {
      showToast('Describe a subject first.');
      return;
    }
    runPreviewRender();
  });

  // 3D OBJ sliders
  el.objYaw.addEventListener('input', () => {
    state.objYaw = Number(el.objYaw.value);
    el.objYawVal.textContent = `${state.objYaw}°`;
    scheduleRender();
  });
  el.objPitch.addEventListener('input', () => {
    state.objPitch = Number(el.objPitch.value);
    el.objPitchVal.textContent = `${state.objPitch}°`;
    scheduleRender();
  });

  // Scene controls
  el.sceneSelect.addEventListener('change', () => {
    state.sceneName = el.sceneSelect.value;
    syncUI();
    scheduleRender(true);
  });
  el.sceneCloseup.addEventListener('change', () => {
    state.sceneCloseup = el.sceneCloseup.checked;
    scheduleRender(true);
  });
  el.sceneOpenness.addEventListener('input', () => {
    state.sceneOpenness = Number(el.sceneOpenness.value);
    el.sceneOpennessVal.textContent = state.sceneOpenness.toFixed(2);
    scheduleRender();
  });

  // Dither engine controls
  el.ditherSelect.addEventListener('change', () => {
    state.dither = el.ditherSelect.value;
    syncUI();
    scheduleRender(true);
  });
  el.dotScale.addEventListener('input', () => {
    state.dotScale = Number(el.dotScale.value);
    el.dotScaleVal.textContent = `${state.dotScale} px`;
    scheduleRender();
  });
  el.gammaSlider.addEventListener('input', () => {
    state.gamma = Number(el.gammaSlider.value);
    el.gammaVal.textContent = state.gamma.toFixed(2);
    scheduleRender();
  });
  el.optBorder.addEventListener('change', () => {
    state.border = el.optBorder.checked;
    scheduleRender(true);
  });
  el.optGlitch.addEventListener('change', () => {
    state.glitchAccents = el.optGlitch.checked;
    scheduleRender(true);
  });
  el.optSerpentine.addEventListener('change', () => {
    state.serpentine = el.optSerpentine.checked;
    scheduleRender(true);
  });

  // Size presets & numeric fields
  el.sizePresets.forEach((btn) => {
    btn.addEventListener('click', () => {
      const p = SIZE_PRESETS[btn.dataset.preset];
      if (!p) return;
      state.width = p.width;
      state.height = p.height;
      state.dpi = p.dpi;
      state.dotScale = p.dotScale;
      el.sizePresets.forEach((b) => b.classList.toggle('is-active', b === btn));
      syncUI();
      scheduleRender(true);
    });
  });

  const bindNum = (input, key, rerender = false) => {
    input.addEventListener('change', () => {
      const v = Number(input.value);
      if (Number.isFinite(v) && v > 0) {
        state[key] = Math.round(v);
        syncUI();
        if (rerender) scheduleRender();
      }
    });
  };
  bindNum(el.outWidth, 'width', true);
  bindNum(el.outHeight, 'height', true);
  bindNum(el.outDpi, 'dpi', false);
  bindNum(el.gifFrames, 'gifFrames', true);
  bindNum(el.gifFps, 'gifFps', true);

  // View & Split-compare controls
  el.btnViewFit.addEventListener('click', () => { state.zoom = 'fit'; syncUI(); });
  el.btnView100.addEventListener('click', () => { state.zoom = '100'; syncUI(); });
  el.btnCompare.addEventListener('click', () => { state.compare = !state.compare; syncUI(); });

  let draggingSplit = false;
  el.compareHandle.addEventListener('pointerdown', (e) => {
    draggingSplit = true;
    el.compareHandle.setPointerCapture(e.pointerId);
  });
  el.compareHandle.addEventListener('pointermove', (e) => {
    if (!draggingSplit) return;
    const rect = el.specimenFrame.getBoundingClientRect();
    const pct = ((e.clientX - rect.left) / Math.max(1, rect.width)) * 100;
    applyCompareSplit(pct);
  });
  el.compareHandle.addEventListener('pointerup', () => { draggingSplit = false; });

  // Export
  el.btnExport.addEventListener('click', runFullExport);

  // Settings modal
  el.btnSettings.addEventListener('click', async () => {
    try {
      const cfg = await backendInvoke('get_settings');
      el.keyGemini.value = cfg.geminiApiKey || '';
      el.keyOpenai.value = cfg.openaiApiKey || '';
    } catch {
      // ignore
    }
    el.settingsDialog.showModal();
  });
  el.btnCloseSettings.addEventListener('click', () => el.settingsDialog.close());
  el.btnCancelSettings.addEventListener('click', () => el.settingsDialog.close());
  el.settingsForm.addEventListener('submit', async (e) => {
    e.preventDefault();
    try {
      await backendInvoke('save_settings', {
        geminiApiKey: el.keyGemini.value.trim(),
        openaiApiKey: el.keyOpenai.value.trim()
      });
      el.settingsDialog.close();
      showToast('API keys saved locally.');
    } catch (err) {
      showToast(err.message || 'Could not save keys');
    }
  });
}

async function init() {
  buildPaletteGrid();
  wireEvents();
  syncUI();

  try {
    const res = await backendInvoke('list_samples');
    state.samples = res.samples || [];
    if (state.samples.length > 0) {
      const first = state.samples[0];
      state.imagePath = first.path;
      state.imageLabel = first.filename;
      state.imageDataUrl = first.previewUrl || '';
      state.palette = first.defaultPalette || 'marathon';
      state.dither = first.defaultDither || 'modulation';
    }
  } catch (err) {
    console.warn('Could not load studio samples:', err);
  }

  syncUI();
  if (state.imagePath) {
    scheduleRender(true);
  } else {
    el.specimenFrame.hidden = true;
    el.stageEmpty.hidden = false;
  }
}

init();
