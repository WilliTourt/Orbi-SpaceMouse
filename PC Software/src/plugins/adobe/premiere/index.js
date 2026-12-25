const { Project, TickTime } = require('premierepro');
const { entrypoints } = require('uxp');
const speed = document.getElementById('speed');
const horizontalX = document.getElementById('horizontal-x');
const zoomSpeed = document.getElementById('zoom-speed');
const reverse = document.getElementById('reverse-x');
const reverseY = document.getElementById('reverse-y');
const reverseZ = document.getElementById('reverse-z');
const status = document.getElementById('status');
const interval = 25;
const ticksPerSecond = 254016000000;
let enabled = true;
let revision = 0;
let remainder = 0;
let lastInputTime = 0;
let sequenceId;
let viewTime = 0;
let wheelRemainder = 0;
let wheelMode;

speed.value = Math.max(6, Math.min(600, Number(localStorage.getItem('scrub-speed-v2')) || 180));
speed.addEventListener('change', () => localStorage.setItem('scrub-speed-v2', String(speed.value)));
horizontalX.checked = localStorage.getItem('horizontal-x') === 'true';
speed.disabled = horizontalX.checked;
horizontalX.addEventListener('change', () => {
  localStorage.setItem('horizontal-x', String(horizontalX.checked));
  speed.disabled = horizontalX.checked;
  resetMotion();
  resetViewMotion();
});
zoomSpeed.value = Math.max(25, Math.min(200, Number(localStorage.getItem('zoom-speed')) || 100));
zoomSpeed.addEventListener('change', () => localStorage.setItem('zoom-speed', String(zoomSpeed.value)));
for (const control of [reverse, reverseY, reverseZ]) {
  control.checked = localStorage.getItem(control.id) === 'true';
  control.addEventListener('change', () => {
    localStorage.setItem(control.id, String(control.checked));
    resetMotion();
    resetViewMotion();
  });
}

function resetViewMotion() {
  viewTime = 0;
  wheelRemainder = 0;
  wheelMode = undefined;
}

function resetMotion() {
  revision++;
  lastInputTime = 0;
  remainder = 0;
  sequenceId = undefined;
}

function setEnabled(value) {
  enabled = value;
  resetMotion();
  resetViewMotion();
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
    request.open('GET', 'http://localhost:29470/premiere');
    request.timeout = 500;
    request.onload = () => {
      try {
        if (request.status !== 200) throw new Error('HTTP ' + request.status);
        resolve(JSON.parse(request.responseText));
      } catch (error) {
        reject(error);
      }
    };
    request.onerror = request.ontimeout = () => reject(new Error('请确认最新版 Studio 已开启 WebSocket 桥接'));
    request.send();
  });
}

function sendViewStep(step) {
  return new Promise((resolve, reject) => {
    const request = new XMLHttpRequest();
    request.open('POST', 'http://localhost:29470/premiere/view/' + step);
    request.setRequestHeader('X-Orbi-Navigation', 'Premiere');
    request.timeout = 500;
    request.onload = () => request.status === 204 ? resolve() : reject(new Error('时间线桥接请求失败'));
    request.onerror = request.ontimeout = () => reject(new Error('时间线桥接无响应'));
    request.send();
  });
}

async function updateView(state) {
  if (!enabled || !state?.connected || !state.active) {
    resetViewMotion();
    return;
  }
  const y = Number(state.axis?.[1]) || 0;
  const z = Number(state.axis?.[2]) || 0;
  const x = horizontalX.checked ? Number(state.axis?.[0]) || 0 : 0;
  const horizontal = Math.abs(x) > Math.max(Math.abs(y), Math.abs(z));
  const zoom = !horizontal && Math.abs(z) > Math.abs(y);
  const axis = horizontal ? x : zoom ? -z : y;
  if (Math.abs(axis) <= 0.08) {
    resetViewMotion();
    return;
  }
  const now = performance.now();
  const elapsed = viewTime ? Math.min((now - viewTime) / 1000, 0.05) : interval / 1000;
  viewTime = now;
  const direction = horizontal ? reverse : zoom ? reverseZ : reverseY;
  const positive = Math.sign(axis) * (direction.checked ? -1 : 1) > 0;
  const step = horizontal ? (positive ? 'right' : 'left')
    : zoom ? (positive ? 'zoom-in' : 'zoom-out') : (positive ? 'up' : 'down');
  if (wheelMode !== step) {
    wheelRemainder = 0;
    wheelMode = step;
  }
  const strength = (Math.min(Math.abs(axis), 1) - 0.08) / 0.92;
  const rate = zoom ? (18 + 54 * strength) * Number(zoomSpeed.value) / 100 : 14;
  wheelRemainder = Math.min(4, wheelRemainder + strength * rate * elapsed);
  if (wheelRemainder >= 1) {
    const steps = zoom ? Math.min(4, Math.floor(wheelRemainder)) : 1;
    wheelRemainder -= steps;
    await sendViewStep(steps > 1 ? step + '/' + steps : step);
  }
}

async function update(state) {
  if (!enabled || !state?.connected || !state.active) {
    resetMotion();
    return !enabled ? '导航已停用' : state?.connected ? '等待 Premiere 回到前台' : '等待 Orbi 设备';
  }
  if (horizontalX.checked) return '沿 X 轴推杆以横移时间线';

  const x = state.axis?.[0];
  if (!Number.isFinite(x) || Math.abs(x) <= 0.08) {
    resetMotion();
    return '沿 X 轴推杆以移动播放头';
  }

  const now = performance.now();
  const elapsed = lastInputTime ? Math.min((now - lastInputTime) / 1000, 0.05) : interval / 1000;
  lastInputTime = now;
  const currentRevision = revision;
  const project = await Project.getActiveProject();
  const sequence = await project?.getActiveSequence();
  if (!sequence) {
    resetMotion();
    return '请打开一个序列';
  }

  const id = String(sequence.guid);
  if (id !== sequenceId) {
    sequenceId = id;
    remainder = 0;
  }
  const input = Math.sign(x) * (Math.min(1, Math.abs(x)) - 0.08) / 0.92;
  const delta = input * (reverse.checked ? -1 : 1) * Number(speed.value) * elapsed;
  if (Math.sign(remainder) !== Math.sign(delta)) remainder = 0;
  if (currentRevision !== revision || performance.now() - now > 100) return '等待新输入';

  const frames = Math.trunc(remainder + delta);
  remainder += delta - frames;
  if (!frames) return '沿 X 轴推杆以移动播放头';

  const position = await sequence.getPlayerPosition();
  const end = await sequence.getEndTime();
  const timebase = Number(await sequence.getTimebase());
  if (!Number.isFinite(timebase) || timebase <= 0 ||
      !Number.isFinite(position.seconds) || !Number.isFinite(end.seconds)) {
    throw new Error('无法读取当前序列的帧率或时间');
  }

  const frameSeconds = timebase / ticksPerSecond;
  const currentFrame = Math.round(position.seconds / frameSeconds);
  const endFrame = Math.round(end.seconds / frameSeconds);
  const targetFrame = Math.max(0, Math.min(endFrame, currentFrame + frames));
  if (targetFrame !== currentFrame && currentRevision === revision && performance.now() - now <= 100) {
    const target = TickTime.createWithTicks(String(Math.round(targetFrame * timebase)));
    if (!(await sequence.setPlayerPosition(target))) throw new Error('Premiere 未接受播放头位置');
  }
  return '沿 X 轴推杆以移动播放头';
}

async function poll() {
  const started = performance.now();
  let delay = enabled ? interval : 250;
  let message;
  try {
    const state = enabled ? await readState() : null;
    await updateView(state);
    message = await update(state);
  } catch (error) {
    resetMotion();
    resetViewMotion();
    message = error.message || String(error);
    delay = 400;
  }
  if (status.textContent !== message) status.textContent = message;
  setTimeout(poll, Math.max(1, delay - (performance.now() - started)));
}

poll();
