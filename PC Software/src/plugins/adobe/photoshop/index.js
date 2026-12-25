const { action, app, core } = require('photoshop');
const { entrypoints } = require('uxp');
const zoom = document.getElementById('zoom');
const pan = document.getElementById('pan');
const axisControls = ['x', 'y', 'z'].map(axis => document.getElementById('reverse-' + axis));
const baseDirections = [1, 1, -1];
let enabled = true;
let previousFrame = 0;
let viewCenter;
let viewDocumentId;
let lastError;
const interval = 12;

for (const control of axisControls) {
  const key = control.id === 'reverse-z' ? 'orbi-reverse-z-v4' : 'orbi-' + control.id;
  control.checked = localStorage.getItem(key) === 'true';
  control.addEventListener('change', () => {
    localStorage.setItem(key, String(control.checked));
  });
}

function resetMotion() {
  previousFrame = 0;
  viewCenter = undefined;
  viewDocumentId = undefined;
}

function setEnabled(value) {
  enabled = value;
  resetMotion();
}

entrypoints.setup({
  commands: {
    enableNavigation: () => setEnabled(true),
    disableNavigation: () => setEnabled(false)
  }
});

function readState() {
  return new Promise((resolve, reject) => {
    const request = new XMLHttpRequest();
    request.open('GET', 'http://localhost:29470/photoshop');
    request.timeout = 750;
    request.onload = () => {
      try {
        if (request.status !== 200) throw new Error('HTTP ' + request.status);
        resolve(JSON.parse(request.responseText));
      } catch (error) {
        reject(error);
      }
    };
    request.onerror = () => reject(new Error('连接失败，请开启 Studio 的 WebSocket 桥接'));
    request.ontimeout = () => reject(new Error('Studio 响应超时'));
    request.send();
  });
}

function motion(state) {
  const deadzone = 0.08;
  const directions = axisControls.map((control, axis) =>
    baseDirections[axis] * (control.checked ? -1 : 1));
  return state.axis.slice(0, 3).map((value, axis) => Number.isFinite(value)
    ? directions[axis] * Math.sign(value) *
      Math.max(0, Math.min(Math.abs(value), 1) - deadzone) / (1 - deadzone)
    : 0);
}

async function readCenter(doc, scale) {
  const [view] = await action.batchPlay([{
    _obj: 'get',
    _target: [{ _ref: 'property', _property: 'center' }, { _ref: 'document', _id: doc.id }],
    _options: { dialogOptions: 'dontDisplay' }
  }], {});
  const { horizontal, vertical } = view?.center ?? {};
  const x = horizontal?._value ?? horizontal;
  const y = vertical?._value ?? vertical;
  // Some Photoshop builds do not expose the current view center.
  return Number.isFinite(x) && Number.isFinite(y)
    ? { x: x / scale, y: y / scale }
    : { x: doc.width / 2, y: doc.height / 2 };
}

async function moveView(doc, [x, y, depth], elapsed, center) {
  const speed = Number(zoom.value) || 1;
  const current = doc.zoom / 100;
  if (!Number.isFinite(current) || current <= 0) throw new Error('无法读取当前缩放倍率');
  const target = Math.min(32, Math.max(0.0001, current * Math.exp(depth * speed * 1.5 * elapsed)));
  const command = {
    _obj: 'setPanZoom',
    _target: [{ _ref: 'document', _id: doc.id }],
    z: { _unit: 'percentUnit', _value: target },
    resize: false,
    animate: false,
    _options: { dialogOptions: 'dontDisplay' }
  };
  if (x || y) {
    center ??= await readCenter(doc, current);
    const distance = 650 * (Number(pan.value) || 1) * elapsed / current;
    center.x = Math.max(0, Math.min(doc.width, center.x + x * distance));
    center.y = Math.max(0, Math.min(doc.height, center.y - y * distance));
    command.x = { _unit: 'pixelsUnit', _value: center.x * target };
    command.y = { _unit: 'pixelsUnit', _value: center.y * target };
  }
  if (command.x || Math.abs(target - current) >= 0.000001) {
    const [result] = await action.batchPlay([command], { immediateRedraw: true });
    if (result?._obj === 'error') throw new Error(result.message);
  }
  return center;
}

async function update(state) {
  if (!state.connected || !enabled || !state.active || !app.documents.length) {
    resetMotion();
    return;
  }

  const axes = motion(state);
  if (!axes.some(Boolean)) {
    resetMotion();
    return;
  }

  const doc = app.activeDocument;
  if (viewDocumentId !== doc.id) {
    resetMotion();
    viewDocumentId = doc.id;
  }
  const now = Date.now();
  const elapsed = previousFrame ? Math.min((now - previousFrame) / 1000, 0.05) : interval / 1000;
  previousFrame = now;
  // Release the modal scope after each update so Photoshop paints while the device moves.
  await core.executeAsModal(async context => {
    if (context.isCancelled || !enabled || app.activeDocument?.id !== doc.id) return;
    viewCenter = await moveView(doc, axes, elapsed, viewCenter);
  }, { commandName: 'Orbi 画布导航', timeOut: 0 });
}

async function poll() {
  const started = Date.now();
  let delay = enabled ? interval : 400;
  try {
    if (enabled) await update(await readState());
    lastError = undefined;
  } catch (error) {
    resetMotion();
    if (lastError !== error.message) console.warn('Orbi:', error);
    lastError = error.message;
    delay = 750;
  } finally {
    // Keep a single request in flight and count Photoshop's work toward the interval.
    setTimeout(poll, Math.max(1, delay - (Date.now() - started)));
  }
}

poll();
