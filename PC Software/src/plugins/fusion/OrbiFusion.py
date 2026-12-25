import math
import os
import threading
import time
import urllib.error
import urllib.request

import adsk.core


POLL_INTERVAL = 0.012
MAX_DT = 0.05
BRIDGE_URL = "http://localhost:29470/fusion"
AXIS_DEADZONE = 0.035

_app = None
_ui = None
_timer = None
_worker = None
_lock = threading.Lock()
_running = False
_latest_state = None
_settings = {"reverse": [False, False, False, False, False, False],
             "speed": [1.0, 1.0, 1.0, 1.0, 1.0, 1.0],
             "deadzone": AXIS_DEADZONE}
_last_time = 0.0
_last_update = 0.0
_last_error = ""


def _settings_path():
    return os.path.join(os.environ.get("APPDATA", os.path.expanduser("~")),
                        "Orbi", "fusion.json")


def _load_settings():
    global _settings
    try:
        import json
        with open(_settings_path(), "r", encoding="utf-8") as source:
            value = json.load(source)
        for index, item in enumerate(value.get("axes", [])[:6]):
            _settings["reverse"][index] = bool(item.get("reverse", False))
            _settings["speed"][index] = max(0.05, min(5.0, float(item.get("speed", 1.0))))
        _settings["deadzone"] = max(0.0, min(0.5, float(value.get("deadzone", AXIS_DEADZONE))))
    except (OSError, ValueError, TypeError):
        pass


def _fetch_state():
    global _latest_state
    while _running:
        try:
            with urllib.request.urlopen(BRIDGE_URL, timeout=0.35) as response:
                state = response.read(2048).decode("utf-8")
            import json
            parsed = json.loads(state)
            with _lock:
                _latest_state = parsed
            try:
                _app.fireCustomEvent("orbiFusionNavigationTick")
            except Exception:
                pass
        except (OSError, ValueError):
            with _lock:
                _latest_state = None
        time.sleep(POLL_INTERVAL)


def _axis_value(value, index):
    if not math.isfinite(value) or abs(value) <= _settings["deadzone"]:
        return 0.0
    amount = (abs(value) - _settings["deadzone"]) / (1.0 - _settings["deadzone"])
    direction = -1.0 if _settings["reverse"][index] else 1.0
    return math.copysign(amount, value) * direction * _settings["speed"][index]


def _set_camera(viewport, camera, eye, target, up):
    camera.eye = eye
    camera.target = target
    camera.upVector = up
    camera.isSmoothTransition = False
    viewport.camera = camera


def _apply_motion(state, dt):
    global _last_error, _last_update
    if not state or not state.get("connected") or not state.get("active"):
        return
    axes = state.get("axis", [])
    if len(axes) != 6:
        return
    values = [_axis_value(float(value), index) for index, value in enumerate(axes)]
    if not any(values):
        return

    viewport = _app.activeViewport
    if not viewport or not viewport.isValid:
        return

    camera = viewport.camera
    eye = camera.eye.copy()
    target = camera.target.copy()
    up = camera.upVector.copy()
    forward = target.copy()
    forward.subtract(eye)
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
    pan_distance = max(distance * 1.8 * dt, 0.002)
    pan = right.copy()
    pan.scaleBy(values[0] * pan_distance)
    vertical = camera_up.copy()
    vertical.scaleBy(values[1] * pan_distance)
    pan.add(vertical)
    eye.add(pan)
    target.add(pan)

    zoom = math.exp(max(-2.0, min(2.0, values[2] * 2.4 * dt)))
    distance_after_zoom = max(0.01, min(1e7, distance / zoom))
    forward.scaleBy(distance_after_zoom)
    eye = target.copy()
    eye.subtract(forward)

    yaw = values[4] * 1.8 * dt
    pitch = values[3] * 1.8 * dt
    roll = values[5] * 1.8 * dt
    if yaw or pitch or roll:
        yaw_rotation = adsk.core.Matrix3D.create()
        yaw_rotation.setToRotation(yaw, camera_up, target)
        eye.transformBy(yaw_rotation)
        up.transformBy(yaw_rotation)
        forward = target.copy()
        forward.subtract(eye)
        right = forward.crossProduct(up)
        if right.length > 1e-8 and pitch:
            right.normalize()
            pitch_rotation = adsk.core.Matrix3D.create()
            pitch_rotation.setToRotation(pitch, right, target)
            eye.transformBy(pitch_rotation)
            up.transformBy(pitch_rotation)
        forward = target.copy()
        forward.subtract(eye)
        if forward.length > 1e-8 and roll:
            forward.normalize()
            roll_rotation = adsk.core.Matrix3D.create()
            roll_rotation.setToRotation(roll, forward, target)
            up.transformBy(roll_rotation)

    _set_camera(viewport, camera, eye, target, up)
    _last_update = time.monotonic()
    _last_error = ""


class _NavigationCommandCreated(adsk.core.CommandCreatedEventHandler):
    def notify(self, args):
        command = args.command
        inputs = command.commandInputs
        for index, name in enumerate(("X", "Y", "Z", "Rx", "Ry", "Rz")):
            inputs.addBoolValueInput("reverse" + str(index), "反向 " + name, True,
                                     "", _settings["reverse"][index])
            inputs.addValueInput("speed" + str(index), name + " 灵敏度", "",
                                 adsk.core.ValueInput.createByReal(_settings["speed"][index]))
        inputs.addValueInput("deadzone", "死区", "",
                             adsk.core.ValueInput.createByReal(_settings["deadzone"]))
        handler = _NavigationCommandExecute()
        command.execute.add(handler)
        _handlers.append(handler)


class _NavigationCommandExecute(adsk.core.CommandEventHandler):
    def notify(self, args):
        global _settings
        inputs = args.command.commandInputs
        for index in range(6):
            _settings["reverse"][index] = inputs.itemById("reverse" + str(index)).value
            _settings["speed"][index] = inputs.itemById("speed" + str(index)).value
        _settings["deadzone"] = inputs.itemById("deadzone").value
        try:
            import json
            folder = os.path.dirname(_settings_path())
            os.makedirs(folder, exist_ok=True)
            with open(_settings_path(), "w", encoding="utf-8") as destination:
                json.dump({"deadzone": _settings["deadzone"], "axes": [
                    {"reverse": _settings["reverse"][index], "speed": _settings["speed"][index]}
                    for index in range(6)]}, destination, indent=2)
            _ui.messageBox("Fusion 六轴设置已保存。")
        except OSError as error:
            _ui.messageBox("无法保存 Fusion 设置：{}".format(error))


class _TimerEventHandler(adsk.core.CustomEventHandler):
    def notify(self, args):
        global _last_time, _last_error
        with _lock:
            state = _latest_state
        now = time.monotonic()
        dt = min(MAX_DT, max(0.001, now - _last_time)) if _last_time else POLL_INTERVAL
        _last_time = now
        try:
            _apply_motion(state, dt)
        except Exception as error:
            _last_error = str(error)


_handlers = []


def run(context):
    global _app, _ui, _timer, _worker, _running
    _app = adsk.core.Application.get()
    _ui = _app.userInterface
    _load_settings()
    command_definition = _ui.commandDefinitions.itemById("orbiFusionSettings")
    if not command_definition:
        command_definition = _ui.commandDefinitions.addButtonDefinition(
            "orbiFusionSettings", "Orbi Navigation Settings",
            "Configure Orbi Fusion axis directions, sensitivity and deadzone.")
    created_handler = _NavigationCommandCreated()
    command_definition.commandCreated.add(created_handler)
    _handlers.append(created_handler)
    panel = _ui.allToolbarPanels.itemById("SolidScriptsAddinsPanel")
    if panel and not panel.controls.itemById("orbiFusionSettings"):
        control = panel.controls.addCommand(command_definition)
        control.isPromoted = True

    _timer = _ui.registerCustomEvent("orbiFusionNavigationTick")
    timer_handler = _TimerEventHandler()
    _timer.add(timer_handler)
    _handlers.append(timer_handler)
    _running = True
    _worker = threading.Thread(target=_fetch_state, daemon=True)
    _worker.start()


def stop(context):
    global _running, _timer
    _running = False
    if _timer:
        try:
            _ui.unregisterCustomEvent("orbiFusionNavigationTick")
        except Exception:
            pass
        _timer = None
    if _ui:
        definition = _ui.commandDefinitions.itemById("orbiFusionSettings")
        if definition:
            definition.deleteMe()
    _handlers.clear()
