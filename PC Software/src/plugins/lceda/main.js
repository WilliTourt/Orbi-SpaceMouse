const TIMER_ID = "orbi-lceda-navigation";
const SOCKET_ID = "orbi-lceda-bridge";
const EXTENSION_VERSION = "0.1.24";
const TAB_LISTENER_ID = "orbi-lceda-tab-lifecycle";
const INPUT_TIMEOUT_MS = 120;
const RECONNECT_MS = 1500;
// LCEDA evaluates this entry again for each menu action, with the same eda object.
const runtimeKey = "orbiNavigationRuntime";
let runtime = Reflect.get(eda, runtimeKey);
if (runtime?.version !== EXTENSION_VERSION) {
  runtime?.deactivate();
  runtime = createRuntime();
  Reflect.set(eda, runtimeKey, runtime);
}

export const { activate, deactivate, showStatus } = runtime;

function createRuntime() {
  let running = false;
  let busyRevision = -1;
  let latestState = null;
  let bridgeConnected = false;
  let socketGeneration = 0;
  let lastConnectAttempt = -Infinity;
  let lastTime = 0;
  const viewports2D = new Map();
  let tabRevision = 0;
  let nextViewportRead = 0;
  let nextCameraRead = 0;
  let viewOperation = "";
  let lastViewResult = "等待轴输入";
  let lastReceiveTime = 0;
  let receiveCount = 0;
  let receiveError = "";
  let currentDocument = null;
  let activeTab = null;

  function setCurrentDocument(doc) {
    if (currentDocument?.tabId !== doc?.tabId ||
        currentDocument?.documentType !== doc?.documentType) {
      nextCameraRead = 0;
      nextViewportRead = 0;
      lastViewResult = doc?.documentType === 15
        ? "3D 预览：等待 Z 或旋转轴输入" : "等待轴输入";
    }
    currentDocument = doc;
  }

  function movePointAround(point, target, axis, angle) {
    const x = point.x - target.x;
    const y = point.y - target.y;
    const z = point.z - target.z;
    const c = Math.cos(angle);
    const s = Math.sin(angle);
    if (axis === "x") return { x: point.x, y: target.y + y*c - z*s, z: target.z + y*s + z*c };
    if (axis === "y") return { x: target.x + x*c + z*s, y: point.y, z: target.z - x*s + z*c };
    return { x: target.x + x*c - y*s, y: target.y + x*s + y*c, z: point.z };
  }

  function freshAxes() {
    if (!running || !latestState?.connected || !latestState.outputOn ||
        performance.now() - lastReceiveTime >= INPUT_TIMEOUT_MS) return null;
    return latestState.axis;
  }

  async function update2D(doc, axis, dt) {
    if (!doc.tabId || !axis.slice(0, 3).some((value) => Math.abs(value) > 0.0001)) return;
    const { tabId, documentType } = doc;
    const revision = tabRevision;
    const viewport2D = viewports2D.get(tabId);
    if (!viewport2D) {
      if (performance.now() < nextViewportRead) return;
      nextViewportRead = performance.now() + 500;
      viewOperation = "2D getCurrentRenderedAreaImage";
      const image = await eda.dmt_EditorControl.getCurrentRenderedAreaImage(tabId);
      if (!running || revision !== tabRevision) return;
      if (!image) {
        lastViewResult = "未取得画布尺寸，等待图纸就绪";
        return;
      }
      // The PNG header contains the actual drawing canvas size, excluding the editor panels.
      const header = await image.slice(0, 24).arrayBuffer();
      if (!freshAxes()?.slice(0, 3).some((value) => Math.abs(value) > 0.0001) ||
          revision !== tabRevision) return;
      const png = new DataView(header);
      if (header.byteLength !== 24 || png.getUint32(0) !== 0x89504e47 ||
          png.getUint32(12) !== 0x49484452) {
        lastViewResult = "画布截图未返回有效 PNG 尺寸";
        return;
      }
      const width = png.getUint32(16);
      const height = png.getUint32(20);
      if (width <= 1 || height <= 1) return;

      viewOperation = "2D zoomToAllPrimitives";
      const bounds = await eda.dmt_EditorControl.zoomToAllPrimitives(tabId);
      if (!running || revision !== tabRevision) return;
      const spanX = Math.abs(bounds?.right - bounds?.left);
      const spanY = Math.abs(bounds?.bottom - bounds?.top);
      if (!Number.isFinite(spanX) || !Number.isFinite(spanY) || spanX <= 0 || spanY <= 0) {
        lastViewResult = "未取得图纸适应范围";
        return;
      }
      // Schematic zoom takes a percentage. PCB uses the engine scale directly,
      // and the fitted bounds are returned in mil (10 mil per engine unit).
      const board = documentType !== 1;
      const scale = Math.min(width / spanX, height / spanY) * (board ? 10 : 100);
      if (!Number.isFinite(scale) || scale <= 0) return;
      viewports2D.set(tabId, {
        x: (bounds.left + bounds.right) / 2,
        y: (bounds.top + bounds.bottom) / 2,
        scale,
        fittedScale: scale,
      });
      lastViewResult = "2D 已适应全部图元";
      return;
    }
    const [x, y, z] = axis;
    const nextX = viewport2D.x + x * 1200 * dt;
    // Map the device directions to LCEDA's 2D view center and zoom.
    const nextY = viewport2D.y + y * 1200 * dt;
    const { fittedScale } = viewport2D;
    const nextScale = Math.max(fittedScale / 100, Math.min(fittedScale * 100,
      viewport2D.scale * Math.exp(-z * dt)));
    viewOperation = "2D zoomTo";
    if (!Number.isFinite(nextScale) || nextScale <= 0) return;
    const result = await eda.dmt_EditorControl.zoomTo(nextX, nextY, nextScale, tabId);
    if (!running || revision !== tabRevision) return;
    if (!result) { lastViewResult = "2D zoomTo returned no viewport bounds"; return; }
    viewports2D.set(tabId, { x: nextX, y: nextY, scale: nextScale, fittedScale });
    lastViewResult = `2D zoomTo succeeded, center ${nextX.toFixed(2)}, ${nextY.toFixed(2)}`;
    return true;
  }

  function validPoint(point) {
    return point && [point.x, point.y, point.z].every(Number.isFinite);
  }

  async function update3D(dt, revision) {
    if (performance.now() < nextCameraRead ||
        !freshAxes()?.slice(2).some((value) => Math.abs(value) > 0.0001)) return;
    viewOperation = "3D getCamera";
    nextCameraRead = performance.now() + 250;
    const response = await eda.pcb_3DPreview.getCamera();
    if (!running || revision !== tabRevision) return;
    // The installed editor can return the camera inside its RPC reply.
    const current = response && typeof response === "object" && "message" in response
      ? response.message : response;
    if (!validPoint(current?.position) || !validPoint(current?.target)) {
      lastViewResult = current == null
        ? "PCB 3D 相机尚未就绪，正在重试"
        : "PCB 3D 相机返回字段：" + Object.keys(current).join(", ");
      return;
    }
    nextCameraRead = 0;
    const axis = freshAxes();
    if (!axis) return;
    const [, , z, rx, ry, rz] = axis;
    const update = {};
    if ([rx, ry, rz].some((value) => Math.abs(value) > 0.0001)) {
      let position = movePointAround(current.position, current.target, "x", rx * dt);
      position = movePointAround(position, current.target, "y", ry * dt);
      update.position = movePointAround(position, current.target, "z", rz * dt);
    }
    // Use the viewer's zoom scale without moving the camera toward its target.
    if (Math.abs(z) > 0.0001 && Number.isFinite(current.scale) && current.scale > 0)
      update.scale = Math.max(1e-5, current.scale * Math.exp(-z * dt));
    if (!update.position && !update.scale) return;
    viewOperation = "3D setCamera";
    await eda.pcb_3DPreview.setCamera(update);
    if (running && revision === tabRevision) lastViewResult = "3D setCamera 已调用";
  }

  async function updateView() {
    const revision = tabRevision;
    if (busyRevision === revision || !freshAxes()?.some((value) => Math.abs(value) > 0.0001)) return;
    busyRevision = revision;
    const now = performance.now();
    const dt = Math.min(Math.max((now-lastTime)/1000, 0), 0.05);
    lastTime = now;
    try {
      viewOperation = "getCurrentDocumentInfo";
      // The switch event identifies the selected tab even while document focus
      // still points at the previous editor.
      const doc = activeTab ?? await eda.dmt_SelectControl.getCurrentDocumentInfo();
      if (!running || revision !== tabRevision) return;
      setCurrentDocument(doc);
      const axis = freshAxes();
      if (!axis?.some((value) => Math.abs(value) > 0.0001)) return;
      if ([1, 3, 4].includes(doc?.documentType))
        await update2D(doc, axis, dt);
      else if (doc?.documentType === 15)
        await update3D(dt, revision);
      else lastViewResult = `当前标签类型暂不支持: ${doc?.documentType ?? "unknown"}`;
    } catch (error) {
      if (!running || revision !== tabRevision) return;
      lastViewResult = `视图 API 错误 (${viewOperation}): ${String(error)}`;
      eda.sys_Log.log(`[Orbi] View update failed: ${String(error)}`);
    } finally {
      if (busyRevision === revision) busyRevision = -1;
    }
  }

  function connectBridge() {
    const generation = ++socketGeneration;
    lastConnectAttempt = performance.now();
    latestState = null;
    bridgeConnected = false;
    closeBridge();
    try {
      eda.sys_WebSocket.register(
        SOCKET_ID,
        "ws://127.0.0.1:29470/eda",
        async (event) => {
          try {
            let data = event.data;
            if (data instanceof Blob) data = await data.text();
            else if (data instanceof ArrayBuffer) data = new TextDecoder().decode(data);
            const state = typeof data === "string" ? JSON.parse(data) : data;
            if (!Array.isArray(state?.axis) || state.axis.length !== 6 || !state.axis.every(Number.isFinite))
              throw new Error("Expected six finite axis values");
            if (!running || generation !== socketGeneration) return;
            latestState = state;
            bridgeConnected = true;
            receiveCount += 1;
            lastReceiveTime = performance.now();
            receiveError = "";
          } catch (error) {
            if (running && generation === socketGeneration) receiveError = String(error);
          }
        },
        () => { if (running && generation === socketGeneration) bridgeConnected = true; },
      );
    } catch (error) {
      receiveError = String(error);
    }
  }

  function closeBridge() {
    try { eda.sys_WebSocket.close(SOCKET_ID); } catch { /* The host may have disposed the socket. */ }
  }

  function tick() {
    if (!running) return;
    const now = performance.now();
    if (now - Math.max(lastConnectAttempt, lastReceiveTime) >= RECONNECT_MS) connectBridge();
    void updateView();
  }

  function start() {
    if (running) {
      tick();
      return;
    }
    running = true;
    lastTime = performance.now();
    eda.dmt_Event.addEditorTabEventListener(TAB_LISTENER_ID, "all", (event, tab) => {
      const { tabId } = tab;
      if (event === "open" || event === "close") viewports2D.delete(tabId);
      if (event === "toggle") {
        ++tabRevision;
        activeTab = tab;
        setCurrentDocument(tab);
      } else if (event === "close" && currentDocument?.tabId === tabId) {
        ++tabRevision;
        activeTab = null;
        setCurrentDocument(null);
      }
    });
    connectBridge();
    eda.sys_Timer.setIntervalTimer(TIMER_ID, 16, tick);
  }

  function stop() {
    running = false;
    ++tabRevision;
    activeTab = null;
    setCurrentDocument(null);
    eda.dmt_Event.removeEventListener(TAB_LISTENER_ID);
    viewports2D.clear();
    eda.sys_Timer.clearIntervalTimer(TIMER_ID);
    ++socketGeneration;
    closeBridge();
    latestState = null;
    bridgeConnected = false;
  }

  function activate(event, permission) {
    if (event === "onChangeAllowExternalInteractions" && permission === "off") {
      stop();
      return;
    }
    start();
    if (!event)
      eda.sys_Dialog.showInformationMessage("已启动 Orbi 导航。可在「连接状态」中查看设备。", "Orbi 3D Mouse");
  }
  function deactivate() { stop(); }
  function showStatus() {
    start();
    setTimeout(() => {
      const axes = latestState?.axis?.map((value) => Number(value).toFixed(2)).join(", ") ?? "无数据";
      const age = lastReceiveTime ? `${((performance.now()-lastReceiveTime)/1000).toFixed(1)}s` : "从未收到";
      const dataTimedOut = lastReceiveTime && performance.now() - lastReceiveTime >= INPUT_TIMEOUT_MS;
      const deviceStatus = !latestState || dataTimedOut
        ? "等待 Orbi Studio 数据"
        : latestState.connected ? "设备已连接" : "设备未连接";
      const viewStatus = currentDocument?.documentType === 15
        ? "当前视图：PCB 3D"
        : [1, 3, 4].includes(currentDocument?.documentType)
          ? "当前视图：2D"
          : "等待打开可导航的视图";
      const details = [
        !bridgeConnected ? "Orbi Studio 桥接未连接" : "",
        !latestState ? receiveError : "",
        dataTimedOut ? "轴数据超时，导航已暂停" : "",
        lastViewResult.startsWith("视图 API 错误") ? lastViewResult : "",
      ].filter(Boolean);
      const status = [deviceStatus, viewStatus, ...details].join("\n");
      eda.sys_Dialog.showInformationMessage(status, "Orbi 3D Mouse");
    }, 600);
  }

  return { version: EXTENSION_VERSION, activate, deactivate, showStatus };
}
