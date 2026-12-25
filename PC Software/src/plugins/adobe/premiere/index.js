const ppro = require('premierepro');
const status = document.getElementById('status');
let socket;
let enabled = false;
let lastTime = 0;
let busy = false;
let queuedDelta = 0;
let queuedAxes = [0, 0, 0, 0, 0, 0];
let speed = 30;
let pan = 5;
let zoom = 5;

document.getElementById('toggle').addEventListener('click', () => {
  enabled = !enabled;
  document.getElementById('toggle').textContent = enabled ? '停用导航' : '启用导航';
});
document.getElementById('speed').addEventListener('input', e => speed = Number(e.target.value));
document.getElementById('pan').addEventListener('input', e => pan = Number(e.target.value));
document.getElementById('zoom').addEventListener('input', e => zoom = Number(e.target.value));

async function runPending() {
  if (busy || !enabled) return;
  busy = true;
  try {
    const seq = await ppro.Project.getActiveSequence();
    if (!seq) { status.textContent = '请先打开并激活一个序列'; return; }
    const delta = queuedDelta;
    const axes = queuedAxes;
    queuedDelta = 0;
    queuedAxes = [0, 0, 0, 0, 0, 0];
    if (delta) {
      const current = await seq.getPlayerPosition();
      const ticksPerSecond = 254016000000;
      const target = ppro.TickTime.createWithTicks(String(Math.max(0, Number(current.ticks) + delta * ticksPerSecond / speed)));
      await seq.setPlayerPosition(target);
    }
    // Timeline panel navigation is intentionally left to host shortcuts for now.
    // Axis values remain available here for the next UXP API revision.
    if (axes.some(value => Math.abs(value) > 0.05)) status.textContent = '已连接，播放头控制已启用';
  } catch (error) {
    status.textContent = `Premiere 命令失败：${error.message}`;
  } finally {
    busy = false;
    if (queuedDelta && enabled) runPending();
  }
}

function connect() {
  socket = new WebSocket('ws://127.0.0.1:29470/eda');
  socket.onopen = () => { status.textContent = '已连接 Orbi Studio'; lastTime = performance.now(); };
  socket.onclose = () => { status.textContent = 'Studio 桥接断开，正在重连…'; setTimeout(connect, 1500); };
  socket.onerror = () => { status.textContent = '连接失败，请在 Studio 集成设置中开启 LCEDA 桥接'; };
  socket.onmessage = event => {
    let state;
    try { state = JSON.parse(event.data); } catch { return; }
    if (state.type !== 'orbi-state' || !Array.isArray(state.axis)) return;
    const now = performance.now();
    const dt = Math.min(0.05, Math.max(0.001, (now - lastTime) / 1000));
    lastTime = now;
    if (!enabled || !state.connected || !state.outputOn) return;
    queuedDelta += state.axis[0] * dt;
    queuedAxes = state.axis;
    runPending();
  };
}
connect();
