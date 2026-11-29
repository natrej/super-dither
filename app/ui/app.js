// ============================================================================
// SUPER-DITHER STUDIO 1.1 — Unified Tauri v2 + Local Dev Bridge Controller
// ============================================================================

const BUILTIN_PALETTES = [
  { id: 'marathon',  label: 'Marathon',     colors: ['#000000', '#6e0000', '#ec0006', '#ff121c', '#f6e0e0'] },
  { id: 'solar',     label: 'Solar',        colors: ['#080a12', '#222230', '#6c4620', '#bc802a', '#eebc4e', '#fefae8'] },
  { id: 'moonlight', label: 'Moonlight',    colors: ['#090e1a', '#152544', '#2e4c74', '#6288aa', '#a8c2d6', '#f2d692', '#f6f2e7'] },
  { id: 'pastel',    label: 'Pastel',       colors: ['#3a3042', '#8e6256', '#de9e86', '#f2c0ce', '#9cc2a6', '#b8ceea', '#faf5ec'] },
  { id: 'brimstone', label: 'Brimstone',    colors: ['#0e0b10', '#3a1119', '#8e1b22', '#d0381e', '#ec7422', '#f4be4a', '#f7f1e2'] },
  { id: 'risograph', label: 'Risograph',    colors: ['#171821', '#982236', '#e2808a', '#1f4f3e', '#66926d', '#d9a038', '#f6f1e6'] },
  { id: 'ink',       label: 'Archival Ink', colors: ['#141318', '#f5f1e8'] },
  { id: 'etching',   label: 'Etching',      colors: ['#131217', '#f4efe4'] },
  { id: 'obsidian',  label: 'Obsidian',     colors: ['#0b0b10', '#f2ece0'] },
  { id: 'noir',      label: 'Noir',         colors: ['#0e0f14', '#f3eee3'] },
  { id: 'cobalt',    label: 'Cobalt',       colors: ['#112a4c', '#f6f3eb'] },
  { id: 'sanguine',  label: 'Sanguine',     colors: ['#60101a', '#f5efe3'] }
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
    try {
      return await window.__TAURI_INTERNALS__.invoke(cmd, payload);
    } catch (e) {
      throw new Error(typeof e === 'string' ? e : (e?.message || String(e)));
    }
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

async function openExternalLink(url) {
  if (isTauri()) {
    try {
      await backendInvoke('open_external_url', { url });
      return;
    } catch {
      // fallback below
    }
  }
  window.open(url, '_blank', 'noopener,noreferrer');
}

const state = {
  mode: 'image',          // image | video | prompt | obj | batch
  format: 'png',          // png | gif | svg
  imagePath: '',
  imageLabel: '',
  imageDataUrl: '',
  naturalWidth: 0,
  naturalHeight: 0,
  videoFramesDir: '',
  videoLabel: '',
  videoFrameCount: 0,
  objPath: '',
  objLabel: '',
  objYaw: 0,
  objPitch: 0,
  promptText: '',
  promptProvider: 'auto',
  promptEnhance: true,
  batchFiles: [],
  batchOutputDir: '',
  batchMatchAspect: true,
  palette: 'marathon',
  useCustomPalette: false,
  customPaletteLabel: 'Custom',
  customColors: ['#141318', '#b8252a', '#e8a258', '#f5f1e8'],
  savedPalettes: [],
  savedRecipes: [],
  dither: 'modulation',
  dotScale: 2,
  gamma: 1.0,
  exposure: 0.0,
  contrast: 1.0,
  shadows: 0.0,
  highlights: 0.0,
  sharpen: 0.0,
  invert: false,
  cropX: 0.0,
  cropY: 0.0,
  border: false,
  glitchAccents: true,
  serpentine: true,
  aspectLock: true,
  width: 2400,
  height: 3000,
  dpi: 300,
  gifFrames: 24,
  gifFps: 12,
  zoom: 'fit',
  compare: false,
  comparePct: 50,
  lastRenderedDataUrl: '',
  updateReleaseUrl: '',
  updateCanAutoInstall: false,
  updateVersion: '',
  renderSeq: 0,
  debounceTimer: null
};

const el = {
  tabs: document.querySelectorAll('.mode-tab'),
  formatBtns: document.querySelectorAll('.format-btn'),
  btnUpdate: document.getElementById('btn-update'),
  btnCopy: document.getElementById('btn-copy'),
  btnRecipes: document.getElementById('btn-recipes'),
  btnSettings: document.getElementById('btn-settings'),
  btnExport: document.getElementById('btn-export'),
  btnGithub: document.getElementById('btn-github'),
  dropZone: document.getElementById('drop-zone'),
  specimenFrame: document.getElementById('specimen-frame'),
  previewImg: document.getElementById('preview-img'),
  sourceImg: document.getElementById('source-img'),
  compareLayer: document.getElementById('compare-layer'),
  compareHandle: document.getElementById('compare-handle'),
  stageBusy: document.getElementById('stage-busy'),
  busyLabel: document.getElementById('busy-label'),
  stageEmpty: document.getElementById('stage-empty'),
  btnEmptyOpen: document.getElementById('btn-empty-open'),
  btnEmptyPrompt: document.getElementById('btn-empty-prompt'),
  telemetry: document.getElementById('telemetry'),
  sourceMeta: document.getElementById('source-meta'),
  sourceGroups: document.querySelectorAll('.source-group'),
  imageFileName: document.getElementById('image-file-name'),
  btnBrowseImage: document.getElementById('btn-browse-image'),
  fileInputImage: document.getElementById('file-input-image'),
  cropX: document.getElementById('crop-x'),
  cropXVal: document.getElementById('crop-x-val'),
  cropY: document.getElementById('crop-y'),
  cropYVal: document.getElementById('crop-y-val'),
  videoFileName: document.getElementById('video-file-name'),
  videoMetaNote: document.getElementById('video-meta-note'),
  btnBrowseVideo: document.getElementById('btn-browse-video'),
  fileInputVideo: document.getElementById('file-input-video'),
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
  btnBatchAdd: document.getElementById('btn-batch-add'),
  btnBatchClear: document.getElementById('btn-batch-clear'),
  fileInputBatch: document.getElementById('file-input-batch'),
  batchList: document.getElementById('batch-list'),
  batchDirName: document.getElementById('batch-dir-name'),
  btnBatchDir: document.getElementById('btn-batch-dir'),
  batchMatchAspect: document.getElementById('batch-match-aspect'),
  btnRunBatch: document.getElementById('btn-run-batch'),
  paletteGrid: document.getElementById('palette-grid'),
  paletteMeta: document.getElementById('palette-meta'),
  customSwatchList: document.getElementById('custom-swatch-list'),
  btnAddColor: document.getElementById('btn-add-color'),
  btnUseCustom: document.getElementById('btn-use-custom'),
  extractCount: document.getElementById('extract-count'),
  btnExtractPalette: document.getElementById('btn-extract-palette'),
  customPaletteName: document.getElementById('custom-palette-name'),
  btnSavePalette: document.getElementById('btn-save-palette'),
  ditherSelect: document.getElementById('dither-select'),
  ditherMeta: document.getElementById('dither-meta'),
  dotScale: document.getElementById('dot-scale'),
  dotScaleVal: document.getElementById('dot-scale-val'),
  optBorder: document.getElementById('opt-border'),
  optGlitchRow: document.getElementById('opt-glitch-row'),
  optGlitch: document.getElementById('opt-glitch'),
  optSerpentineRow: document.getElementById('opt-serpentine-row'),
  optSerpentine: document.getElementById('opt-serpentine'),
  toneMeta: document.getElementById('tone-meta'),
  gammaSlider: document.getElementById('gamma-slider'),
  gammaVal: document.getElementById('gamma-val'),
  toneExposure: document.getElementById('tone-exposure'),
  toneExposureVal: document.getElementById('tone-exposure-val'),
  toneContrast: document.getElementById('tone-contrast'),
  toneContrastVal: document.getElementById('tone-contrast-val'),
  toneShadows: document.getElementById('tone-shadows'),
  toneShadowsVal: document.getElementById('tone-shadows-val'),
  toneHighlights: document.getElementById('tone-highlights'),
  toneHighlightsVal: document.getElementById('tone-highlights-val'),
  toneSharpen: document.getElementById('tone-sharpen'),
  toneSharpenVal: document.getElementById('tone-sharpen-val'),
  toneInvert: document.getElementById('tone-invert'),
  btnToneReset: document.getElementById('btn-tone-reset'),
  sizePresets: document.querySelectorAll('#size-presets .chip-btn'),
  optAspectLock: document.getElementById('opt-aspect-lock'),
  btnFlipOrient: document.getElementById('btn-flip-orient'),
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
  recipesDialog: document.getElementById('recipes-dialog'),
  btnCloseRecipes: document.getElementById('btn-close-recipes'),
  btnDoneRecipes: document.getElementById('btn-done-recipes'),
  recipeNameInput: document.getElementById('recipe-name-input'),
  btnSaveRecipe: document.getElementById('btn-save-recipe'),
  recipeList: document.getElementById('recipe-list'),
  btnImportRecipe: document.getElementById('btn-import-recipe'),
  btnExportRecipe: document.getElementById('btn-export-recipe'),
  fileInputRecipe: document.getElementById('file-input-recipe'),
  settingsDialog: document.getElementById('settings-dialog'),
  settingsForm: document.getElementById('settings-form'),
  btnCloseSettings: document.getElementById('btn-close-settings'),
  btnCancelSettings: document.getElementById('btn-cancel-settings'),
  keyGemini: document.getElementById('key-gemini'),
  keyOpenai: document.getElementById('key-openai'),
  toast: document.getElementById('toast')
};

let toastTimer = null;
function showToast(msg, duration = 3400) {
  el.toast.textContent = msg;
  el.toast.hidden = false;
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => { el.toast.hidden = true; }, duration);
}

function matchSourceAspect(keepLongEdge = true) {
  if (!state.naturalWidth || !state.naturalHeight) return;
  const aspect = state.naturalWidth / state.naturalHeight;
  const longEdge = keepLongEdge
    ? Math.max(state.width, state.height)
    : (state.format === 'gif' ? 900 : 3000);
  if (aspect >= 1) {
    state.width = Math.round(longEdge);
    state.height = Math.max(128, Math.round(longEdge / aspect));
  } else {
    state.height = Math.round(longEdge);
    state.width = Math.max(128, Math.round(longEdge * aspect));
  }
  state.cropX = 0;
  state.cropY = 0;
}

function buildPaletteGrid() {
  el.paletteGrid.innerHTML = '';

  const renderCard = (id, label, colors, isCustomSaved = false) => {
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = 'palette-card';
    btn.dataset.palette = id;
    btn.setAttribute('role', 'radio');

    const name = document.createElement('span');
    name.className = 'palette-name';
    name.textContent = label;

    const bar = document.createElement('div');
    bar.className = 'swatch-bar';
    for (const hex of colors) {
      const chip = document.createElement('span');
      chip.style.backgroundColor = hex;
      bar.appendChild(chip);
    }

    btn.appendChild(name);
    btn.appendChild(bar);

    if (isCustomSaved) {
      const del = document.createElement('button');
      del.type = 'button';
      del.className = 'palette-del';
      del.title = 'Delete palette';
      del.textContent = '×';
      del.addEventListener('click', async (e) => {
        e.stopPropagation();
        try {
          state.savedPalettes = await backendInvoke('delete_custom_palette', { name: label });
          if (state.useCustomPalette && state.customPaletteLabel === label) {
            state.useCustomPalette = false;
          }
          buildPaletteGrid();
          syncUI();
          scheduleRender(true);
        } catch (err) {
          showToast(err.message || 'Could not delete palette');
        }
      });
      btn.appendChild(del);
    }

    btn.addEventListener('click', () => {
      if (isCustomSaved) {
        state.useCustomPalette = true;
        state.customPaletteLabel = label;
        state.customColors = [...colors];
        renderCustomSwatchEditor();
      } else {
        state.useCustomPalette = false;
        state.palette = id;
      }
      syncUI();
      scheduleRender(true);
    });

    el.paletteGrid.appendChild(btn);
  };

  for (const p of BUILTIN_PALETTES) {
    renderCard(p.id, p.label, p.colors, false);
  }
  for (const cp of state.savedPalettes) {
    renderCard(`custom:${cp.name}`, cp.name, cp.colors, true);
  }
}

function renderCustomSwatchEditor() {
  el.customSwatchList.innerHTML = '';
  state.customColors.forEach((hex, idx) => {
    const wrap = document.createElement('div');
    wrap.className = 'swatch-item';

    const input = document.createElement('input');
    input.type = 'color';
    input.value = hex;
    input.addEventListener('input', () => {
      state.customColors[idx] = input.value;
      if (state.useCustomPalette) {
        state.customPaletteLabel = 'Custom';
        syncUI();
        scheduleRender();
      }
    });
    wrap.appendChild(input);

    if (state.customColors.length > 2) {
      const rm = document.createElement('button');
      rm.type = 'button';
      rm.className = 'swatch-remove';
      rm.textContent = '×';
      rm.title = 'Remove color';
      rm.addEventListener('click', () => {
        state.customColors.splice(idx, 1);
        renderCustomSwatchEditor();
        if (state.useCustomPalette) {
          syncUI();
          scheduleRender(true);
        }
      });
      wrap.appendChild(rm);
    }
    el.customSwatchList.appendChild(wrap);
  });
}

function renderBatchList() {
  el.batchList.innerHTML = '';
  if (state.batchFiles.length === 0) {
    const empty = document.createElement('span');
    empty.className = 'batch-empty';
    empty.textContent = 'Drop multiple images or click Add Images…';
    el.batchList.appendChild(empty);
    return;
  }
  state.batchFiles.forEach((f, idx) => {
    const row = document.createElement('div');
    row.className = 'batch-row';
    const label = document.createElement('span');
    label.textContent = `${idx + 1}. ${f.filename}`;
    const rm = document.createElement('button');
    rm.type = 'button';
    rm.className = 'swatch-remove';
    rm.textContent = '×';
    rm.addEventListener('click', () => {
      state.batchFiles.splice(idx, 1);
      renderBatchList();
    });
    row.appendChild(label);
    row.appendChild(rm);
    el.batchList.appendChild(row);
  });
}

function isToneNeutral() {
  return Math.abs(state.gamma - 1.0) < 1e-3 &&
    Math.abs(state.exposure) < 1e-3 &&
    Math.abs(state.contrast - 1.0) < 1e-3 &&
    Math.abs(state.shadows) < 1e-3 &&
    Math.abs(state.highlights) < 1e-3 &&
    state.sharpen < 1e-3 &&
    !state.invert;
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
  const modeNames = { image: 'Image', video: 'Video / GIF', prompt: 'AI Prompt', obj: '3D Mesh', batch: 'Batch Queue' };
  el.sourceMeta.textContent = modeNames[state.mode] || state.mode;

  // Format switch
  el.formatBtns.forEach((b) => b.classList.toggle('is-active', b.dataset.format === state.format));
  const fmtUpper = state.format.toUpperCase();
  el.btnExport.textContent = `Export ${fmtUpper}`;
  el.gifControls.hidden = state.format !== 'gif';
  el.fieldDpi.hidden = state.format === 'gif';
  el.btnCopy.disabled = !state.lastRenderedDataUrl || state.format !== 'png';

  // Source fields
  el.imageFileName.textContent = state.imageLabel || 'No image selected';
  el.videoFileName.textContent = state.videoLabel || 'No video or GIF selected';
  if (state.videoFrameCount > 0) {
    el.videoMetaNote.textContent = `Loaded ${state.videoFrameCount} frames (${state.naturalWidth}×${state.naturalHeight}). Switch format to GIF to render all frames.`;
  }
  el.objFileName.textContent = state.objLabel || 'No .obj selected';
  el.objYaw.value = String(Math.round(state.objYaw));
  el.objYawVal.textContent = `${Math.round(state.objYaw)}°`;
  el.objPitch.value = String(Math.round(state.objPitch));
  el.objPitchVal.textContent = `${Math.round(state.objPitch)}°`;
  el.batchDirName.textContent = state.batchOutputDir || 'No output folder selected';
  el.batchMatchAspect.checked = state.batchMatchAspect;

  el.cropX.value = String(state.cropX);
  el.cropXVal.textContent = `${Math.round(state.cropX * 100)}%`;
  el.cropY.value = String(state.cropY);
  el.cropYVal.textContent = `${Math.round(state.cropY * 100)}%`;

  // Palette cards
  if (state.useCustomPalette) {
    el.paletteMeta.textContent = `${state.customPaletteLabel} (${state.customColors.length})`;
  } else {
    const palObj = BUILTIN_PALETTES.find((p) => p.id === state.palette);
    el.paletteMeta.textContent = palObj ? palObj.label : state.palette;
  }
  const activeKey = state.useCustomPalette ? `custom:${state.customPaletteLabel}` : state.palette;
  el.paletteGrid.querySelectorAll('.palette-card').forEach((card) => {
    const active = card.dataset.palette === activeKey;
    card.classList.toggle('is-active', active);
    card.setAttribute('aria-checked', String(active));
  });

  // Dither controls
  el.ditherSelect.value = state.dither;
  const ditherLabels = {
    modulation: 'Modulation',
    bluenoise: 'Blue Noise',
    atkinson: 'Atkinson',
    jjn: 'JJN',
    floyd: 'Floyd',
    stucki: 'Stucki',
    bayer8: 'Bayer 8×8',
    halftone: 'Halftone',
    crosshatch: 'Crosshatch'
  };
  el.ditherMeta.textContent = ditherLabels[state.dither] || state.dither;
  el.dotScale.value = String(state.dotScale);
  el.dotScaleVal.textContent = `${state.dotScale} px`;
  el.optBorder.checked = state.border;
  el.optGlitch.checked = state.glitchAccents;
  el.optSerpentine.checked = state.serpentine;

  const isMod = state.dither === 'modulation';
  const isErrorDiff = ['atkinson', 'jjn', 'floyd', 'stucki'].includes(state.dither);
  el.optGlitchRow.hidden = !isMod || state.useCustomPalette || !['marathon', 'moonlight', 'solar'].includes(state.palette);
  el.optSerpentineRow.hidden = !isErrorDiff;

  // Tone Lab
  el.gammaSlider.value = String(state.gamma);
  el.gammaVal.textContent = state.gamma.toFixed(2);
  el.toneExposure.value = String(state.exposure);
  el.toneExposureVal.textContent = `${state.exposure >= 0 ? '+' : ''}${state.exposure.toFixed(2)} EV`;
  el.toneContrast.value = String(state.contrast);
  el.toneContrastVal.textContent = state.contrast.toFixed(2);
  el.toneShadows.value = String(state.shadows);
  el.toneShadowsVal.textContent = state.shadows.toFixed(2);
  el.toneHighlights.value = String(state.highlights);
  el.toneHighlightsVal.textContent = state.highlights.toFixed(2);
  el.toneSharpen.value = String(state.sharpen);
  el.toneSharpenVal.textContent = state.sharpen.toFixed(2);
  el.toneInvert.checked = state.invert;
  el.toneMeta.textContent = isToneNeutral() ? 'Neutral' : 'Active';

  // Output spec
  el.optAspectLock.checked = state.aspectLock;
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

  // Compare toggle
  const canCompare = (state.mode === 'image' || state.mode === 'video' || state.mode === 'prompt') && Boolean(state.imageDataUrl) && state.format !== 'gif';
  el.btnCompare.disabled = !canCompare;
  if (!canCompare && state.compare) state.compare = false;
  el.btnCompare.classList.toggle('is-active', state.compare);
  el.compareLayer.hidden = !state.compare;
  el.compareHandle.hidden = !state.compare;
  if (state.compare && state.imageDataUrl) {
    el.sourceImg.src = state.imageDataUrl;
    applyCompareSplit(state.comparePct);
  }

  // 3D Orbit cursor state
  el.specimenFrame.classList.toggle('is-orbitable', state.mode === 'obj' && Boolean(state.objPath));

  // Zoom toggle
  el.btnViewFit.classList.toggle('is-active', state.zoom === 'fit');
  el.btnView100.classList.toggle('is-active', state.zoom === '100');
  el.specimenFrame.classList.toggle('is-zoom-100', state.zoom === '100');
}

function applyCompareSplit(pct) {
  state.comparePct = Math.max(2, Math.min(98, pct));
  el.compareLayer.style.clipPath = `inset(0 ${100 - state.comparePct}% 0 0)`;
  el.compareHandle.style.left = `${state.comparePct}%`;
}

function buildRenderRequest(isExport = false, forcePromptGen = false) {
  const aspect = state.width / Math.max(1, state.height);
  let rw = state.width;
  let rh = state.height;
  let rDot = state.dotScale;
  let rFrames = state.gifFrames;

  if (!isExport) {
    const maxPreviewH = state.format === 'gif' ? 540 : state.format === 'svg' ? 760 : 960;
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

  const effectiveMode = state.mode === 'batch'
    ? 'image'
    : (state.mode === 'prompt' && !forcePromptGen && state.imagePath)
      ? 'image'
      : state.mode;

  return {
    mode: effectiveMode,
    format: state.format,
    imagePath: state.imagePath,
    videoFramesDir: state.videoFramesDir,
    objPath: state.objPath,
    objYaw: state.objYaw,
    objPitch: state.objPitch,
    promptText: state.promptText,
    promptProvider: state.promptProvider,
    rawPrompt: !state.promptEnhance,
    palette: state.palette,
    customColors: state.useCustomPalette ? state.customColors : [],
    dither: state.dither,
    dotScale: rDot,
    gamma: state.gamma,
    exposure: state.exposure,
    contrast: state.contrast,
    shadows: state.shadows,
    highlights: state.highlights,
    sharpen: state.sharpen,
    invert: state.invert,
    cropX: state.cropX,
    cropY: state.cropY,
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
  if (state.mode === 'batch') return;
  if (state.mode === 'prompt' && !state.imagePath) return;
  if (state.mode === 'image' && !state.imagePath) {
    el.specimenFrame.hidden = true;
    el.stageEmpty.hidden = false;
    return;
  }
  if (state.mode === 'video' && !state.videoFramesDir) {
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
  state.debounceTimer = setTimeout(() => runPreviewRender(false), immediate ? 10 : 150);
}

async function runPreviewRender(forcePromptGen = false) {
  const seq = ++state.renderSeq;
  el.stageEmpty.hidden = true;
  el.stageBusy.hidden = false;
  const isPromptCall = state.mode === 'prompt' && (forcePromptGen || !state.imagePath);
  el.busyLabel.textContent = isPromptCall
    ? 'Generating photorealistic plate & dithering…'
    : state.format === 'gif'
      ? (state.mode === 'obj' ? 'Rendering 360° turntable GIF…' : 'Encoding looping GIF…')
      : state.format === 'svg'
        ? 'Tracing vector SVG…'
        : 'Rendering preview…';

  try {
    const req = buildRenderRequest(false, forcePromptGen);
    const t0 = performance.now();
    const res = await backendInvoke('render_dither', { req });
    if (seq !== state.renderSeq) return;

    if (res.sourceImagePath) {
      state.imagePath = res.sourceImagePath;
      state.imageLabel = 'Generated prompt plate';
      if (res.sourceDataUrl) state.imageDataUrl = res.sourceDataUrl;
      if (res.naturalWidth) state.naturalWidth = res.naturalWidth;
      if (res.naturalHeight) state.naturalHeight = res.naturalHeight;
      syncUI();
    }

    state.lastRenderedDataUrl = res.dataUrl;
    el.specimenFrame.hidden = false;
    el.previewImg.src = res.dataUrl;
    el.btnCopy.disabled = state.format !== 'png';

    const elapsed = Math.round(performance.now() - t0);
    const kb = Math.round((res.byteSize || 0) / 1024);
    const fmtTag = state.format === 'gif'
      ? `${res.width}×${res.height} GIF (${req.gifFrames}f @ ${state.gifFps}fps)`
      : state.format === 'svg'
        ? `${res.width}×${res.height} Vector SVG`
        : `${res.width}×${res.height} preview → ${state.width}×${state.height} @ ${state.dpi} DPI`;
    el.telemetry.textContent = `${fmtTag} · ${kb} KB · ${elapsed}ms`;
  } catch (err) {
    if (seq !== state.renderSeq) return;
    showToast(err.message || 'Render failed', 7500);
    el.telemetry.textContent = 'Error';
  } finally {
    if (seq === state.renderSeq) el.stageBusy.hidden = true;
  }
}

async function runFullExport() {
  if (state.mode === 'batch') {
    await runBatchExport();
    return;
  }
  if (state.mode === 'image' && !state.imagePath) { showToast('Load an image first.'); return; }
  if (state.mode === 'video' && !state.videoFramesDir) { showToast('Load a video or animated GIF first.'); return; }
  if (state.mode === 'obj' && !state.objPath) { showToast('Load a 3D .obj file first.'); return; }
  if (state.mode === 'prompt' && !state.promptText.trim()) { showToast('Enter a prompt first.'); return; }

  el.stageBusy.hidden = false;
  el.busyLabel.textContent = `Exporting full-resolution ${state.format.toUpperCase()}…`;
  try {
    const req = buildRenderRequest(true);
    const res = await backendInvoke('export_file', { req });
    if (res && res.cancelled) return;

    if (res && res.savedPath) {
      showToast(`Saved: ${res.savedPath}`);
    } else if (res && res.dataUrl) {
      const a = document.createElement('a');
      a.href = res.dataUrl;
      a.download = res.suggestedName || `super_dither.${state.format}`;
      document.body.appendChild(a);
      a.click();
      a.remove();
      showToast(`Downloaded ${a.download}`);
    }
  } catch (err) {
    showToast(err.message || 'Export failed', 5000);
  } finally {
    el.stageBusy.hidden = true;
  }
}

async function copyPreviewToClipboard() {
  if (!state.lastRenderedDataUrl || state.format !== 'png') {
    showToast('Render a PNG preview first to copy to clipboard.');
    return;
  }
  try {
    const resp = await fetch(state.lastRenderedDataUrl);
    const blob = await resp.blob();
    if (navigator.clipboard && window.ClipboardItem) {
      await navigator.clipboard.write([new ClipboardItem({ 'image/png': blob })]);
      showToast('Copied PNG to clipboard.');
    } else {
      throw new Error('Clipboard image API unavailable');
    }
  } catch (err) {
    showToast(err.message || 'Could not copy to clipboard');
  }
}

function readFileAsBase64(file) {
  return new Promise((resolve, reject) => {
    const reader = new FileReader();
    reader.onload = () => {
      const s = String(reader.result || '');
      resolve(s.includes(',') ? s.split(',')[1] : s);
    };
    reader.onerror = () => reject(new Error('Failed to read file'));
    reader.readAsDataURL(file);
  });
}

function applyStagedMedia(res, fallbackName) {
  const filename = res.filename || fallbackName || 'input';
  if (filename.toLowerCase().endsWith('.obj')) {
    state.mode = 'obj';
    state.objPath = res.path;
    state.objLabel = filename;
  } else if (res.isVideo) {
    state.mode = 'video';
    state.format = 'gif';
    state.videoFramesDir = res.framesDir;
    state.videoLabel = filename;
    state.videoFrameCount = res.frameCount || 0;
    state.imagePath = res.path;
    state.imageDataUrl = res.previewUrl || '';
    state.naturalWidth = res.naturalWidth || 0;
    state.naturalHeight = res.naturalHeight || 0;
    if (state.naturalWidth && state.naturalHeight) matchSourceAspect(false);
  } else {
    state.mode = 'image';
    state.imagePath = res.path;
    state.imageLabel = filename;
    state.imageDataUrl = res.previewUrl || '';
    state.naturalWidth = res.naturalWidth || 0;
    state.naturalHeight = res.naturalHeight || 0;
    if (state.aspectLock && state.naturalWidth && state.naturalHeight) {
      matchSourceAspect(true);
    }
  }
  syncUI();
  scheduleRender(true);
}

async function handleUploadedFiles(fileList) {
  const files = Array.from(fileList || []);
  if (files.length === 0) return;

  // Multiple image files dropped -> Batch Queue!
  if (files.length > 1) {
    state.mode = 'batch';
    el.stageBusy.hidden = false;
    el.busyLabel.textContent = `Staging ${files.length} images for batch queue…`;
    try {
      for (const f of files) {
        const b64 = await readFileAsBase64(f);
        const res = await backendInvoke('stage_upload', { filename: f.name, dataBase64: b64 });
        if (!res.isVideo && res.path) {
          state.batchFiles.push({
            path: res.path,
            filename: f.name,
            naturalWidth: res.naturalWidth || 0,
            naturalHeight: res.naturalHeight || 0
          });
        }
      }
      renderBatchList();
      syncUI();
      showToast(`Added ${files.length} images to Batch Queue.`);
    } catch (err) {
      showToast(err.message || 'Batch staging failed');
    } finally {
      el.stageBusy.hidden = true;
    }
    return;
  }

  const file = files[0];
  el.stageBusy.hidden = false;
  el.busyLabel.textContent = `Loading ${file.name}…`;
  try {
    const b64 = await readFileAsBase64(file);
    const res = await backendInvoke('stage_upload', { filename: file.name, dataBase64: b64 });
    applyStagedMedia(res, file.name);
  } catch (err) {
    showToast(err.message || 'Failed to load file', 5000);
  } finally {
    el.stageBusy.hidden = true;
  }
}

async function openNativeFilePicker(kind) {
  if (isTauri()) {
    try {
      const res = await backendInvoke('pick_input_file', { kind });
      if (!res || res.cancelled) return;
      applyStagedMedia(res, res.filename);
    } catch (err) {
      showToast(err.message || 'Could not open file', 5000);
    }
  } else {
    if (kind === 'obj') el.fileInputObj.click();
    else if (kind === 'video') el.fileInputVideo.click();
    else el.fileInputImage.click();
  }
}

async function runBatchExport() {
  if (state.batchFiles.length === 0) {
    showToast('Add images to the Batch Queue first.');
    return;
  }
  if (isTauri() && !state.batchOutputDir) {
    const dirRes = await backendInvoke('pick_output_dir');
    if (dirRes.cancelled || !dirRes.path) return;
    state.batchOutputDir = dirRes.path;
    syncUI();
  }
  el.stageBusy.hidden = false;
  el.busyLabel.textContent = `Batch exporting ${state.batchFiles.length} images…`;
  try {
    const req = buildRenderRequest(true);
    const res = await backendInvoke('run_batch', {
      req,
      files: state.batchFiles,
      outputDir: state.batchOutputDir || '',
      matchAspect: state.batchMatchAspect
    });
    if (res.failed > 0) {
      showToast(`Batch done: ${res.succeeded}/${res.total} succeeded (${res.failed} failed).`, 5500);
    } else {
      showToast(`Batch exported ${res.succeeded} files to ${res.outputDir}`, 4800);
    }
  } catch (err) {
    showToast(err.message || 'Batch export failed', 5000);
  } finally {
    el.stageBusy.hidden = true;
  }
}

// Style Recipes helpers
function currentRecipePayload() {
  return {
    palette: state.palette,
    useCustomPalette: state.useCustomPalette,
    customPaletteLabel: state.customPaletteLabel,
    customColors: state.useCustomPalette ? [...state.customColors] : [],
    dither: state.dither,
    dotScale: state.dotScale,
    gamma: state.gamma,
    exposure: state.exposure,
    contrast: state.contrast,
    shadows: state.shadows,
    highlights: state.highlights,
    sharpen: state.sharpen,
    invert: state.invert,
    border: state.border,
    glitchAccents: state.glitchAccents,
    serpentine: state.serpentine
  };
}

function applyRecipeSettings(s) {
  if (!s || typeof s !== 'object') return;
  if (s.palette) state.palette = s.palette;
  state.useCustomPalette = Boolean(s.useCustomPalette && Array.isArray(s.customColors) && s.customColors.length >= 2);
  if (state.useCustomPalette) {
    state.customColors = [...s.customColors];
    state.customPaletteLabel = s.customPaletteLabel || 'Custom';
    renderCustomSwatchEditor();
  }
  if (s.dither) state.dither = s.dither;
  if (Number.isFinite(s.dotScale)) state.dotScale = s.dotScale;
  if (Number.isFinite(s.gamma)) state.gamma = s.gamma;
  if (Number.isFinite(s.exposure)) state.exposure = s.exposure;
  if (Number.isFinite(s.contrast)) state.contrast = s.contrast;
  if (Number.isFinite(s.shadows)) state.shadows = s.shadows;
  if (Number.isFinite(s.highlights)) state.highlights = s.highlights;
  if (Number.isFinite(s.sharpen)) state.sharpen = s.sharpen;
  if (typeof s.invert === 'boolean') state.invert = s.invert;
  if (typeof s.border === 'boolean') state.border = s.border;
  if (typeof s.glitchAccents === 'boolean') state.glitchAccents = s.glitchAccents;
  if (typeof s.serpentine === 'boolean') state.serpentine = s.serpentine;
  syncUI();
  scheduleRender(true);
}

function renderRecipesList() {
  el.recipeList.innerHTML = '';
  if (state.savedRecipes.length === 0) {
    const empty = document.createElement('p');
    empty.className = 'helper-note';
    empty.textContent = 'No saved recipes yet. Configure any algorithm, palette, and Tone Lab settings, then click Save Current.';
    el.recipeList.appendChild(empty);
    return;
  }
  for (const r of state.savedRecipes) {
    const row = document.createElement('div');
    row.className = 'recipe-item';

    const info = document.createElement('div');
    info.className = 'recipe-info';
    const title = document.createElement('span');
    title.className = 'recipe-title';
    title.textContent = r.name;
    const meta = document.createElement('span');
    meta.className = 'recipe-meta';
    const s = r.settings || {};
    meta.textContent = `${s.dither || 'modulation'} · ${s.useCustomPalette ? 'custom' : (s.palette || 'marathon')} · ${s.dotScale || 2}px`;
    info.appendChild(title);
    info.appendChild(meta);

    const actions = document.createElement('div');
    actions.className = 'inline-actions';
    const btnApply = document.createElement('button');
    btnApply.type = 'button';
    btnApply.className = 'chip-btn';
    btnApply.textContent = 'Apply';
    btnApply.addEventListener('click', () => {
      applyRecipeSettings(r.settings);
      el.recipesDialog.close();
      showToast(`Applied recipe "${r.name}".`);
    });
    const btnDel = document.createElement('button');
    btnDel.type = 'button';
    btnDel.className = 'btn-ghost-sm';
    btnDel.textContent = '×';
    btnDel.addEventListener('click', async () => {
      state.savedRecipes = await backendInvoke('delete_recipe', { name: r.name });
      renderRecipesList();
    });
    actions.appendChild(btnApply);
    actions.appendChild(btnDel);

    row.appendChild(info);
    row.appendChild(actions);
    el.recipeList.appendChild(row);
  }
}

function wireEvents() {
  // GitHub Avatar Button -> https://github.com/natrej
  el.btnGithub.addEventListener('click', () => openExternalLink('https://github.com/natrej'));

  // Update badge (one-click in-app install & restart, or browser fallback)
  el.btnUpdate.addEventListener('click', async () => {
    if (isTauri() && state.updateCanAutoInstall) {
      el.btnUpdate.disabled = true;
      el.btnUpdate.textContent = 'Updating…';
      showToast(`Downloading ${state.updateVersion || 'update'}…`, 15000);
      try {
        await backendInvoke('install_update');
      } catch (err) {
        el.btnUpdate.disabled = false;
        el.btnUpdate.textContent = `Update ${state.updateVersion}`;
        showToast(err.message || 'Auto-update failed — opening download page.');
        if (state.updateReleaseUrl) openExternalLink(state.updateReleaseUrl);
      }
      return;
    }
    if (state.updateReleaseUrl) openExternalLink(state.updateReleaseUrl);
  });

  // Mode tabs
  el.tabs.forEach((tab) => {
    tab.addEventListener('click', () => {
      state.mode = tab.dataset.mode;
      syncUI();
      if (state.mode !== 'prompt' && state.mode !== 'batch') scheduleRender(true);
    });
  });

  // Format switch
  el.formatBtns.forEach((btn) => {
    btn.addEventListener('click', () => {
      const next = btn.dataset.format;
      if (next === state.format) return;
      state.format = next;
      if (next === 'gif' && state.width > 1080) {
        if (state.naturalWidth && state.naturalHeight) {
          matchSourceAspect(false);
        } else {
          state.width = 720;
          state.height = 900;
        }
        state.dotScale = 1;
      } else if (next !== 'gif' && state.width === 720 && state.height === 900) {
        state.width = 2400;
        state.height = 3000;
        state.dotScale = 2;
      }
      syncUI();
      scheduleRender(true);
    });
  });

  // File pickers
  el.btnBrowseImage.addEventListener('click', () => openNativeFilePicker('image'));
  el.btnBrowseVideo.addEventListener('click', () => openNativeFilePicker('video'));
  el.btnBrowseObj.addEventListener('click', () => openNativeFilePicker('obj'));
  el.fileInputImage.addEventListener('change', (e) => handleUploadedFiles(e.target.files));
  el.fileInputVideo.addEventListener('change', (e) => handleUploadedFiles(e.target.files));
  el.fileInputObj.addEventListener('change', (e) => handleUploadedFiles(e.target.files));

  // Empty-state quick actions
  el.btnEmptyOpen.addEventListener('click', () => openNativeFilePicker('image'));
  el.btnEmptyPrompt.addEventListener('click', () => {
    state.mode = 'prompt';
    syncUI();
    el.promptInput.focus();
  });

  // Drag & Drop anywhere on stage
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
    handleUploadedFiles(e.dataTransfer?.files);
  });

  // Global Clipboard Paste (⌘V / Ctrl+V) & Copy (⌘C / Ctrl+C)
  window.addEventListener('paste', (e) => {
    const activeTag = document.activeElement?.tagName;
    if (activeTag === 'INPUT' || activeTag === 'TEXTAREA') return;
    const items = e.clipboardData?.items || [];
    for (const item of items) {
      if (item.type && item.type.startsWith('image/')) {
        const file = item.getAsFile();
        if (file) {
          e.preventDefault();
          handleUploadedFiles([file]);
          showToast('Pasted image from clipboard.');
          return;
        }
      }
    }
  });

  window.addEventListener('keydown', (e) => {
    const mod = e.metaKey || e.ctrlKey;
    const activeTag = document.activeElement?.tagName;
    if (mod && e.key.toLowerCase() === 'c' && activeTag !== 'INPUT' && activeTag !== 'TEXTAREA' && !window.getSelection()?.toString()) {
      e.preventDefault();
      copyPreviewToClipboard();
    }
  });
  el.btnCopy.addEventListener('click', copyPreviewToClipboard);

  // Crop Pan X/Y
  el.cropX.addEventListener('input', () => {
    state.cropX = Number(el.cropX.value);
    el.cropXVal.textContent = `${Math.round(state.cropX * 100)}%`;
    scheduleRender();
  });
  el.cropY.addEventListener('input', () => {
    state.cropY = Number(el.cropY.value);
    el.cropYVal.textContent = `${Math.round(state.cropY * 100)}%`;
    scheduleRender();
  });

  // Prompt controls
  el.promptInput.addEventListener('input', () => { state.promptText = el.promptInput.value; });
  el.promptProvider.addEventListener('change', () => { state.promptProvider = el.promptProvider.value; });
  el.promptEnhance.addEventListener('change', () => { state.promptEnhance = el.promptEnhance.checked; });
  el.btnGeneratePrompt.addEventListener('click', () => {
    state.promptText = el.promptInput.value.trim();
    if (!state.promptText) { showToast('Describe a subject first.'); return; }
    runPreviewRender(true);
  });

  // 3D OBJ Sliders + Direct Interactive Canvas Drag-Orbit!
  el.objYaw.addEventListener('input', () => {
    state.objYaw = Number(el.objYaw.value);
    el.objYawVal.textContent = `${Math.round(state.objYaw)}°`;
    scheduleRender();
  });
  el.objPitch.addEventListener('input', () => {
    state.objPitch = Number(el.objPitch.value);
    el.objPitchVal.textContent = `${Math.round(state.objPitch)}°`;
    scheduleRender();
  });

  let orbiting = false;
  let orbitStartX = 0;
  let orbitStartY = 0;
  let orbitBaseYaw = 0;
  let orbitBasePitch = 0;
  el.specimenFrame.addEventListener('pointerdown', (e) => {
    if (state.mode !== 'obj' || !state.objPath || e.target === el.compareHandle) return;
    orbiting = true;
    orbitStartX = e.clientX;
    orbitStartY = e.clientY;
    orbitBaseYaw = state.objYaw;
    orbitBasePitch = state.objPitch;
    el.specimenFrame.classList.add('is-orbiting');
    el.specimenFrame.setPointerCapture(e.pointerId);
  });
  el.specimenFrame.addEventListener('pointermove', (e) => {
    if (!orbiting) return;
    const dx = e.clientX - orbitStartX;
    const dy = e.clientY - orbitStartY;
    let ny = orbitBaseYaw + dx * 0.55;
    while (ny > 180) ny -= 360;
    while (ny < -180) ny += 360;
    state.objYaw = Math.round(ny);
    state.objPitch = Math.max(-60, Math.min(60, Math.round(orbitBasePitch + dy * 0.35)));
    el.objYaw.value = String(state.objYaw);
    el.objYawVal.textContent = `${state.objYaw}°`;
    el.objPitch.value = String(state.objPitch);
    el.objPitchVal.textContent = `${state.objPitch}°`;
    scheduleRender();
  });
  el.specimenFrame.addEventListener('pointerup', () => {
    if (!orbiting) return;
    orbiting = false;
    el.specimenFrame.classList.remove('is-orbiting');
    scheduleRender(true);
  });

  // Batch controls
  el.btnBatchAdd.addEventListener('click', async () => {
    if (isTauri()) {
      try {
        const res = await backendInvoke('pick_batch_files');
        if (!res.cancelled && Array.isArray(res.files)) {
          state.batchFiles.push(...res.files);
          renderBatchList();
        }
      } catch (err) {
        showToast(err.message || 'Could not pick files');
      }
    } else {
      el.fileInputBatch.click();
    }
  });
  el.fileInputBatch.addEventListener('change', (e) => handleUploadedFiles(e.target.files));
  el.btnBatchClear.addEventListener('click', () => {
    state.batchFiles = [];
    renderBatchList();
  });
  el.btnBatchDir.addEventListener('click', async () => {
    if (isTauri()) {
      const res = await backendInvoke('pick_output_dir');
      if (!res.cancelled && res.path) {
        state.batchOutputDir = res.path;
        syncUI();
      }
    } else {
      const entered = window.prompt('Output folder path for batch export:', state.batchOutputDir || '/tmp/super-dither-batch');
      if (entered) { state.batchOutputDir = entered; syncUI(); }
    }
  });
  el.batchMatchAspect.addEventListener('change', () => { state.batchMatchAspect = el.batchMatchAspect.checked; });
  el.btnRunBatch.addEventListener('click', runBatchExport);

  // Custom Palette Studio & Auto-Extract
  el.btnAddColor.addEventListener('click', () => {
    if (state.customColors.length >= 16) { showToast('Maximum 16 ink colors.'); return; }
    state.customColors.push('#88aacc');
    renderCustomSwatchEditor();
    if (state.useCustomPalette) { syncUI(); scheduleRender(true); }
  });
  el.btnUseCustom.addEventListener('click', () => {
    state.useCustomPalette = true;
    state.customPaletteLabel = el.customPaletteName.value.trim() || 'Custom';
    syncUI();
    scheduleRender(true);
  });
  el.btnExtractPalette.addEventListener('click', async () => {
    if (!state.imagePath) { showToast('Load an image or video first to extract colors.'); return; }
    el.stageBusy.hidden = false;
    el.busyLabel.textContent = 'Extracting dominant inks…';
    try {
      const count = Number(el.extractCount.value) || 6;
      const colors = await backendInvoke('extract_palette', { imagePath: state.imagePath, count });
      if (Array.isArray(colors) && colors.length >= 2) {
        state.customColors = colors;
        state.useCustomPalette = true;
        state.customPaletteLabel = 'Extracted';
        renderCustomSwatchEditor();
        syncUI();
        scheduleRender(true);
        showToast(`Extracted ${colors.length} dominant inks.`);
      }
    } catch (err) {
      showToast(err.message || 'Palette extraction failed');
    } finally {
      el.stageBusy.hidden = true;
    }
  });
  el.btnSavePalette.addEventListener('click', async () => {
    const name = el.customPaletteName.value.trim();
    if (!name) { showToast('Enter a palette name first.'); return; }
    try {
      state.savedPalettes = await backendInvoke('save_custom_palette', { name, colors: state.customColors });
      state.useCustomPalette = true;
      state.customPaletteLabel = name;
      el.customPaletteName.value = '';
      buildPaletteGrid();
      syncUI();
      showToast(`Saved palette "${name}".`);
    } catch (err) {
      showToast(err.message || 'Could not save palette');
    }
  });

  // Dither controls
  el.ditherSelect.addEventListener('change', () => { state.dither = el.ditherSelect.value; syncUI(); scheduleRender(true); });
  el.dotScale.addEventListener('input', () => { state.dotScale = Number(el.dotScale.value); el.dotScaleVal.textContent = `${state.dotScale} px`; scheduleRender(); });
  el.optBorder.addEventListener('change', () => { state.border = el.optBorder.checked; scheduleRender(true); });
  el.optGlitch.addEventListener('change', () => { state.glitchAccents = el.optGlitch.checked; scheduleRender(true); });
  el.optSerpentine.addEventListener('change', () => { state.serpentine = el.optSerpentine.checked; scheduleRender(true); });

  // Tone Lab controls
  const bindTone = (input, key, fmt) => {
    input.addEventListener('input', () => {
      state[key] = Number(input.value);
      syncUI();
      scheduleRender();
    });
  };
  bindTone(el.gammaSlider, 'gamma');
  bindTone(el.toneExposure, 'exposure');
  bindTone(el.toneContrast, 'contrast');
  bindTone(el.toneShadows, 'shadows');
  bindTone(el.toneHighlights, 'highlights');
  bindTone(el.toneSharpen, 'sharpen');
  el.toneInvert.addEventListener('change', () => { state.invert = el.toneInvert.checked; syncUI(); scheduleRender(true); });
  el.btnToneReset.addEventListener('click', () => {
    state.gamma = 1.0; state.exposure = 0.0; state.contrast = 1.0;
    state.shadows = 0.0; state.highlights = 0.0; state.sharpen = 0.0; state.invert = false;
    syncUI();
    scheduleRender(true);
  });

  // Size presets, Aspect Lock, Orientation Flip
  el.sizePresets.forEach((btn) => {
    btn.addEventListener('click', () => {
      const key = btn.dataset.preset;
      if (key === 'match') {
        if (!state.naturalWidth || !state.naturalHeight) {
          showToast('Load an image first to match its aspect ratio.');
          return;
        }
        matchSourceAspect(true);
      } else {
        const p = SIZE_PRESETS[key];
        if (!p) return;
        state.width = p.width;
        state.height = p.height;
        state.dpi = p.dpi;
        state.dotScale = p.dotScale;
      }
      el.sizePresets.forEach((b) => b.classList.toggle('is-active', b === btn));
      syncUI();
      scheduleRender(true);
    });
  });

  el.optAspectLock.addEventListener('change', () => { state.aspectLock = el.optAspectLock.checked; });
  el.btnFlipOrient.addEventListener('click', () => {
    const tmp = state.width;
    state.width = state.height;
    state.height = tmp;
    syncUI();
    scheduleRender(true);
  });

  el.outWidth.addEventListener('change', () => {
    const v = Math.round(Number(el.outWidth.value));
    if (!Number.isFinite(v) || v < 64) return;
    if (state.aspectLock && state.width > 0) {
      const ratio = state.height / state.width;
      state.height = Math.max(64, Math.round(v * ratio));
    }
    state.width = v;
    syncUI();
    scheduleRender();
  });
  el.outHeight.addEventListener('change', () => {
    const v = Math.round(Number(el.outHeight.value));
    if (!Number.isFinite(v) || v < 64) return;
    if (state.aspectLock && state.height > 0) {
      const ratio = state.width / state.height;
      state.width = Math.max(64, Math.round(v * ratio));
    }
    state.height = v;
    syncUI();
    scheduleRender();
  });
  el.outDpi.addEventListener('change', () => {
    const v = Math.round(Number(el.outDpi.value));
    if (Number.isFinite(v) && v >= 36) { state.dpi = v; syncUI(); }
  });
  el.gifFrames.addEventListener('change', () => {
    const v = Math.round(Number(el.gifFrames.value));
    if (Number.isFinite(v) && v >= 2) { state.gifFrames = v; syncUI(); scheduleRender(); }
  });
  el.gifFps.addEventListener('change', () => {
    const v = Math.round(Number(el.gifFps.value));
    if (Number.isFinite(v) && v >= 1) { state.gifFps = v; syncUI(); scheduleRender(); }
  });

  // View & Split-compare controls
  el.btnViewFit.addEventListener('click', () => { state.zoom = 'fit'; syncUI(); });
  el.btnView100.addEventListener('click', () => { state.zoom = '100'; syncUI(); });
  el.btnCompare.addEventListener('click', () => { state.compare = !state.compare; syncUI(); });

  let draggingSplit = false;
  el.compareHandle.addEventListener('pointerdown', (e) => {
    e.stopPropagation();
    draggingSplit = true;
    el.compareHandle.setPointerCapture(e.pointerId);
  });
  el.compareHandle.addEventListener('pointermove', (e) => {
    if (!draggingSplit) return;
    const rect = el.specimenFrame.getBoundingClientRect();
    applyCompareSplit(((e.clientX - rect.left) / Math.max(1, rect.width)) * 100);
  });
  el.compareHandle.addEventListener('pointerup', () => { draggingSplit = false; });

  // Export
  el.btnExport.addEventListener('click', runFullExport);

  // Recipes modal
  el.btnRecipes.addEventListener('click', async () => {
    try { state.savedRecipes = await backendInvoke('list_recipes'); } catch { /* ignore */ }
    renderRecipesList();
    el.recipesDialog.showModal();
  });
  el.btnCloseRecipes.addEventListener('click', () => el.recipesDialog.close());
  el.btnDoneRecipes.addEventListener('click', () => el.recipesDialog.close());
  el.btnSaveRecipe.addEventListener('click', async () => {
    const name = el.recipeNameInput.value.trim();
    if (!name) { showToast('Enter a recipe name first.'); return; }
    try {
      state.savedRecipes = await backendInvoke('save_recipe', { name, settings: currentRecipePayload() });
      el.recipeNameInput.value = '';
      renderRecipesList();
      showToast(`Saved recipe "${name}".`);
    } catch (err) {
      showToast(err.message || 'Could not save recipe');
    }
  });
  el.btnExportRecipe.addEventListener('click', () => {
    const blob = new Blob([JSON.stringify({ name: 'Super Dither Recipe', settings: currentRecipePayload() }, null, 2)], { type: 'application/json' });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = `super_dither_recipe_${state.dither}.json`;
    a.click();
    URL.revokeObjectURL(url);
  });
  el.btnImportRecipe.addEventListener('click', () => el.fileInputRecipe.click());
  el.fileInputRecipe.addEventListener('change', async (e) => {
    const file = e.target.files?.[0];
    if (!file) return;
    try {
      const parsed = JSON.parse(await file.text());
      const settings = parsed.settings || parsed;
      applyRecipeSettings(settings);
      el.recipesDialog.close();
      showToast(`Imported recipe "${parsed.name || file.name}".`);
    } catch {
      showToast('Invalid JSON recipe file.');
    }
    e.target.value = '';
  });

  // Settings modal
  el.btnSettings.addEventListener('click', async () => {
    try {
      const cfg = await backendInvoke('get_settings');
      el.keyGemini.value = cfg.geminiApiKey || '';
      el.keyOpenai.value = cfg.openaiApiKey || '';
    } catch { /* ignore */ }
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
  try {
    state.savedPalettes = await backendInvoke('list_palettes');
  } catch { state.savedPalettes = []; }
  try {
    state.savedRecipes = await backendInvoke('list_recipes');
  } catch { state.savedRecipes = []; }

  buildPaletteGrid();
  renderCustomSwatchEditor();
  renderBatchList();
  wireEvents();
  syncUI();
  el.specimenFrame.hidden = true;
  el.stageEmpty.hidden = false;

  // Non-blocking background check for newer GitHub Releases
  backendInvoke('check_update')
    .then((info) => {
      if (info && info.hasUpdate) {
        state.updateReleaseUrl = info.releaseUrl || 'https://github.com/natrej/super-dither/releases/latest';
        state.updateCanAutoInstall = Boolean(info.canAutoInstall);
        state.updateVersion = info.latestVersion || '';
        el.btnUpdate.textContent = `Update ${state.updateVersion}`;
        el.btnUpdate.title = state.updateCanAutoInstall
          ? `Click to download & install ${state.updateVersion} and restart`
          : `New release ${state.updateVersion} available on GitHub`;
        el.btnUpdate.hidden = false;
      }
    })
    .catch(() => {});
}

init();
