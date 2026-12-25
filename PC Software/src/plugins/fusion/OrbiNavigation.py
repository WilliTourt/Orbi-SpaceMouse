import math
import os
import threading
import time
import urllib.request
import uuid

import adsk.core


POLL_INTERVAL = 0.033
MAX_DT = 0.075
BRIDGE_URL = "http://localhost:29470/fusion"
AXIS_DEADZONE = 0.035

_app = None
_ui = None
_timer = None
_worker = None
_lock = threading.Lock()
_running = False
_latest_state = None
_settings = {"reverse": [False] * 6, "speed": [1.0] * 6, "deadzone": AXIS_DEADZONE}
_last_time = 0.0
_handlers = []
_event_id = ""
_diagnostic = {"state": "启动中", "updates": 0, "error": ""}
_bridge_opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
_last_event_time = 0.0
_event_pending = False


def _log(message):
    try:
        path = os.path.join(os.environ.get("APPDATA", os.path.expanduser("~")),
                            "Orbi", "fusion-plugin.log")
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "a", encoding="utf-8") as output:
            output.write("{} {}\n".format(time.strftime("%Y-%m-%d %H:%M:%S"), message))
    except OSError:
        pass


def _settings_path():
    return os.path.join(os.environ.get("APPDATA", os.path.expanduser("~")),
                        "Orbi", "fusion.json")


def _load_settings():
    import json
    try:
        with open(_settings_path(), "r", encoding="utf-8") as source:
            saved = json.load(source)
        for index, item in enumerate(saved.get("axes", [])[:6]):
            _settings["reverse"][index] = bool(item.get("reverse", False))
            _settings["speed"][index] = max(0.05, min(5.0, float(item.get("speed", 1.0))))
        _settings["deadzone"] = max(0.0, min(0.5, float(saved.get("deadzone", AXIS_DEADZONE))))
    except (OSError, ValueError, TypeError):
        pass


def _fetch_state():
    global _latest_state, _last_event_time, _event_pending
    while _running:
        try:
            with _bridge_opener.open(BRIDGE_URL, timeout=0.4) as response:
                import json
                state = json.loads(response.read(2048).decode("utf-8"))
            with _lock:
                _latest_state = state
            _diagnostic["state"] = "桥接已连接"
            now = time.monotonic()
            if now - _last_event_time >= POLL_INTERVAL:
                _last_event_time = now
                with _lock:
                    if not _event_pending:
                        _event_pending = True
                        if not _app.fireCustomEvent(_event_id):
                            _event_pending = False
        except Exception as error:
            _diagnostic["state"] = "桥接请求失败"
            _diagnostic["error"] = repr(error)
            _log("poll: " + repr(error))
            with _lock:
                _latest_state = None
        time.sleep(POLL_INTERVAL)


def _axis(value, index):
    if not math.isfinite(value) or abs(value) <= _settings["deadzone"]:
        return 0.0
    magnitude = (abs(value) - _settings["deadzone"]) / (1.0 - _settings["deadzone"])
    sign = -1.0 if _settings["reverse"][index] else 1.0
    return math.copysign(magnitude, value) * sign * _settings["speed"][index]


def _update_camera(state, dt):
    if not state or not state.get("connected") or not state.get("active"):
        return
    raw_axes = state.get("axis", [])
    if len(raw_axes) != 6:
        return
    axes = [_axis(float(value), index) for index, value in enumerate(raw_axes)]
    if not any(axes):
        return

    viewport = _app.activeViewport
    if not viewport or not viewport.isValid:
        return
    camera = viewport.camera
    eye = camera.eye.copy()
    target = camera.target.copy()
    up = camera.upVector.copy()
    forward = eye.vectorTo(target)
    distance = forward.length
    if distance <= 1e-8:
        return
    forward.normalize()
    right = forward.crossProduct(up)
    if right.length <= 1e-8:
        return
    right.normalize()
    camera_up = right.crossProduct(forward)
    camera_up.normalize()

    pan = right.copy()
    pan.scaleBy(axes[0] * distance * 1.8 * dt)
    vertical = camera_up.copy()
    vertical.scaleBy(axes[1] * distance * 1.8 * dt)
    pan.add(vertical)
    eye.translateBy(pan)
    target.translateBy(pan)

    zoom = math.exp(max(-2.0, min(2.0, axes[2] * 2.4 * dt)))
    to_eye = target.vectorTo(eye)
    to_eye.scaleBy(max(0.01, min(1e7, to_eye.length / zoom)) / to_eye.length)
    eye = target.copy()
    eye = adsk.core.Point3D.create(
        target.x + to_eye.x,
        target.y + to_eye.y,
        target.z + to_eye.z)

    yaw = axes[4] * 1.8 * dt
    pitch = axes[3] * 1.8 * dt
    roll = axes[5] * 1.8 * dt
    if yaw:
        rotation = adsk.core.Matrix3D.create()
        rotation.setToRotation(yaw, camera_up, target)
        eye.transformBy(rotation)
        up.transformBy(rotation)
    forward = eye.vectorTo(target)
    right = forward.crossProduct(up)
    if right.length > 1e-8 and pitch:
        right.normalize()
        rotation = adsk.core.Matrix3D.create()
        rotation.setToRotation(pitch, right, target)
        eye.transformBy(rotation)
        up.transformBy(rotation)
    forward = eye.vectorTo(target)
    if forward.length > 1e-8 and roll:
        forward.normalize()
        rotation = adsk.core.Matrix3D.create()
        rotation.setToRotation(roll, forward, target)
        up.transformBy(rotation)

    camera.eye = eye
    camera.target = target
    camera.upVector = up
    camera.isSmoothTransition = False
    viewport.camera = camera
    viewport.refresh()
    _diagnostic["updates"] += 1
    _diagnostic["state"] = "相机已更新"


class _TickHandler(adsk.core.CustomEventHandler):
    def notify(self, args):
        global _last_time, _event_pending
        with _lock:
            _event_pending = False
            state = _latest_state
        now = time.monotonic()
        dt = min(MAX_DT, max(0.001, now - _last_time)) if _last_time else POLL_INTERVAL
        _last_time = now
        try:
            _update_camera(state, dt)
        except Exception as error:
            _diagnostic["state"] = "相机更新失败"
            _diagnostic["error"] = repr(error)
            _log("camera: " + repr(error))


class _SettingsCreated(adsk.core.CommandCreatedEventHandler):
    def notify(self, args):
        command = args.command
        inputs = command.commandInputs
        for index, label in enumerate(("X", "Y", "Z", "Rx", "Ry", "Rz")):
            inputs.addBoolValueInput("reverse" + str(index), "反向 " + label, True,
                                     "", _settings["reverse"][index])
            inputs.addValueInput("speed" + str(index), label + " 灵敏度", "",
                                 adsk.core.ValueInput.createByReal(_settings["speed"][index]))
        inputs.addValueInput("deadzone", "死区", "",
                             adsk.core.ValueInput.createByReal(_settings["deadzone"]))
        handler = _SettingsExecute()
        command.execute.add(handler)
        _handlers.append(handler)


class _SettingsExecute(adsk.core.CommandEventHandler):
    def notify(self, args):
        import json
        inputs = args.command.commandInputs
        for index in range(6):
            _settings["reverse"][index] = inputs.itemById("reverse" + str(index)).value
            _settings["speed"][index] = inputs.itemById("speed" + str(index)).value
        _settings["deadzone"] = inputs.itemById("deadzone").value
        folder = os.path.dirname(_settings_path())
        os.makedirs(folder, exist_ok=True)
        with open(_settings_path(), "w", encoding="utf-8") as destination:
            json.dump({"deadzone": _settings["deadzone"], "axes": [
                {"reverse": _settings["reverse"][index], "speed": _settings["speed"][index]}
                for index in range(6)]}, destination, indent=2)
        _ui.messageBox("Orbi Fusion 设置已保存。状态：{}，相机更新：{}\n{}".format(
            _diagnostic["state"], _diagnostic["updates"], _diagnostic["error"]))


def run(context):
    global _app, _ui, _timer, _worker, _running, _event_id
    _log("run entered")
    _app = adsk.core.Application.get()
    _ui = _app.userInterface
    _load_settings()
    _log("application initialized")
    _log("before custom event")
    _event_id = "orbiFusionNavigationTick_" + uuid.uuid4().hex
    _timer = _app.registerCustomEvent(_event_id)
    if not _timer:
        _log("custom event registration returned null")
        return
    _log("custom event registered")
    tick = _TickHandler()
    _timer.add(tick)
    _handlers.append(tick)
    try:
        definition = _ui.commandDefinitions.itemById("orbiFusionSettings")
        if not definition:
            definition = _ui.commandDefinitions.addButtonDefinition(
                "orbiFusionSettings", "Orbi Navigation Settings",
                "Configure Orbi Fusion axis directions, sensitivity and deadzone.")
        created = _SettingsCreated()
        definition.commandCreated.add(created)
        _handlers.append(created)
        panel = _ui.allToolbarPanels.itemById("SolidScriptsAddinsPanel")
        if panel and not panel.controls.itemById("orbiFusionSettings"):
            panel.controls.addCommand(definition).isPromoted = True
        _log("settings command registered")
    except Exception as error:
        _log("settings command failed: " + repr(error))
    _running = True
    _log("add-in started")
    _worker = threading.Thread(target=_fetch_state, daemon=True)
    _worker.start()
    _log("worker started")


def stop(context):
    global _running, _timer
    _running = False
    if _timer:
        _ui.unregisterCustomEvent("orbiFusionNavigationTick")
        _timer = None
    definition = _ui.commandDefinitions.itemById("orbiFusionSettings") if _ui else None
    if definition:
        definition.deleteMe()
    _handlers.clear()
