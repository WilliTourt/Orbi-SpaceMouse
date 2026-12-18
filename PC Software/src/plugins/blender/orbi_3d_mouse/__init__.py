bl_info = {
    "name": "Orbi 3D Mouse",
    "author": "Orbi",
    "version": (0, 1, 4),
    "blender": (4, 5, 0),
    "location": "3D View > Sidebar > Orbi",
    "description": "Navigate using processed axes from Orbi Studio on Windows",
    "category": "3D View",
}

import ctypes
import math
import os
import struct
import time

import bpy
import gpu
from bpy.app.handlers import persistent
from bpy.props import BoolProperty, EnumProperty
from gpu_extras.batch import batch_for_shader
from mathutils import Quaternion, Vector


class Runtime:
    def __init__(self):
        self.handle = None
        self.view = None
        self.sequence = None
        self.changed = 0.0
        self.previous = time.monotonic()
        self.retry_at = 0.0
        self.bindings = []
        self.draw_handle = None
        self.status = "Waiting for Orbi Studio"
        self.kernel = None
        self.user = None
        if os.name == "nt":
            self.kernel = ctypes.WinDLL("kernel32", use_last_error=True)
            self.kernel.OpenFileMappingW.argtypes = [ctypes.c_uint32, ctypes.c_int, ctypes.c_wchar_p]
            self.kernel.OpenFileMappingW.restype = ctypes.c_void_p
            self.kernel.MapViewOfFile.argtypes = [
                ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32,
                ctypes.c_uint32, ctypes.c_size_t,
            ]
            self.kernel.MapViewOfFile.restype = ctypes.c_void_p
            self.kernel.UnmapViewOfFile.argtypes = [ctypes.c_void_p]
            self.kernel.CloseHandle.argtypes = [ctypes.c_void_p]
            self.user = ctypes.WinDLL("user32")
            self.user.GetForegroundWindow.restype = ctypes.c_void_p
            self.user.GetWindowThreadProcessId.argtypes = [
                ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint32),
            ]

    def close(self):
        if self.view:
            self.kernel.UnmapViewOfFile(self.view)
        if self.handle:
            self.kernel.CloseHandle(self.handle)
        self.handle = self.view = self.sequence = None

    def read(self, now):
        if not self.kernel:
            self.status = "Windows is required"
            return None
        if not self.view:
            if now < self.retry_at:
                return None
            self.retry_at = now + 1.0
            # Open the producer's mapping. Never create an empty mapping.
            self.handle = self.kernel.OpenFileMappingW(4, False, "Local\\OrbiRuntime")
            if self.handle:
                self.view = self.kernel.MapViewOfFile(self.handle, 4, 0, 0, 116)
            if not self.view:
                self.close()
                self.status = "Waiting for Orbi Studio"
                return None
        first = ctypes.string_at(self.view, 116)
        second = ctypes.string_at(self.view, 116)
        if first != second:
            return None
        magic, version, sequence, flags = struct.unpack_from("<4I", second)
        if magic != 0x4F524249 or version != 1:
            self.status = "Unsupported Orbi runtime protocol"
            self.close()
            return None
        if sequence != self.sequence:
            self.sequence = sequence
            self.changed = now
        elif now - self.changed > 0.25:
            self.status = "Orbi Studio input timed out"
            self.close()
            return None
        if not flags & 1:
            self.status = "Device disconnected"
            return None
        axes = struct.unpack_from("<6f", second, 16)
        if not all(math.isfinite(value) for value in axes):
            return None
        self.status = "Connected to Orbi Studio"
        return axes

    def foreground(self):
        if not self.user:
            return False
        process = ctypes.c_uint32()
        self.user.GetWindowThreadProcessId(self.user.GetForegroundWindow(), ctypes.byref(process))
        return process.value == os.getpid()

    def take_over(self):
        configs = bpy.context.window_manager.keyconfigs
        if not configs.user or not configs.addon or self.bindings:
            return
        targets = [
            (keymap.name, keymap.space_type, keymap.region_type)
            for keymap in configs.user.keymaps
            if not keymap.is_modal
            and any(item.type == "NDOF_MOTION" for item in keymap.keymap_items)
        ]
        for name, space, region in targets:
            keymap = configs.addon.keymaps.new(name=name, space_type=space, region_type=region)
            item = keymap.keymap_items.new(
                "orbi.block_native_motion", "NDOF_MOTION", "ANY", any=True, head=True,
            )
            self.bindings.append((keymap, item))
        if targets:
            configs.update()

    def restore_bindings(self):
        for keymap, item in self.bindings:
            try:
                keymap.keymap_items.remove(item)
            except ReferenceError:
                pass
        self.bindings.clear()


runtime = Runtime()


def preferences():
    addon = bpy.context.preferences.addons.get(__package__)
    return addon.preferences if addon else None


def redraw_views(self=None, context=None):
    for window in bpy.context.window_manager.windows:
        for area in window.screen.areas:
            if area.type == "VIEW_3D":
                area.tag_redraw()


def draw_focus():
    prefs = preferences()
    context = bpy.context
    region = context.region
    view = context.region_data
    if not prefs or not prefs.enabled or not prefs.show_focus or not region or not view:
        return
    if view.view_perspective == "CAMERA":
        return
    # This is the world-space pivot held fixed by navigate() during rotation.
    center = view.view_location.copy()
    scale = context.preferences.system.ui_scale
    radius = max(view.view_distance, 0.001) * 0.012
    points = []
    # Three world-aligned rings give the marker volume and orientation.
    for first, second in ((0, 1), (1, 2), (2, 0)):
        for index in range(40):
            for angle in (index * math.tau / 40, (index + 1) * math.tau / 40):
                point = center.copy()
                point[first] += math.cos(angle) * radius
                point[second] += math.sin(angle) * radius
                points.append(point)
    shader = gpu.shader.from_builtin("POLYLINE_UNIFORM_COLOR")
    batch = batch_for_shader(shader, "LINES", {"pos": points})
    previous_blend = gpu.state.blend_get()
    previous_depth = gpu.state.depth_test_get()
    previous_mask = gpu.state.depth_mask_get()
    try:
        gpu.state.blend_set("ALPHA")
        gpu.state.depth_mask_set(False)
        shader.bind()
        shader.uniform_float("viewportSize", gpu.state.viewport_get()[2:])
        for depth, width, color in (
            ("NONE", 1.0 * scale, (0.45, 0.9, 0.8, 0.16)),
            ("LESS_EQUAL", 1.8 * scale, (0.45, 0.9, 0.8, 0.95)),
        ):
            gpu.state.depth_test_set(depth)
            shader.uniform_float("lineWidth", width)
            shader.uniform_float("color", color)
            batch.draw(shader)
    finally:
        gpu.state.depth_mask_set(previous_mask)
        gpu.state.depth_test_set(previous_depth)
        gpu.state.blend_set(previous_blend)


def update_enabled(self, context):
    runtime.restore_bindings()
    runtime.close()
    if self.enabled:
        runtime.take_over()
    redraw_views()


def navigate(region, axes, dt, prefs):
    x, y, z, rx, ry, rz = axes
    # Match the device directions to Blender view-local navigation axes.
    movement = Vector((x, -y, z))
    rotation = Vector((rx, -ry, -rz))
    orientation = region.view_rotation.copy()
    distance = max(region.view_distance, 0.001)
    if not region.lock_rotation:
        if prefs.rotation == "TURNTABLE":
            normal = orientation @ Vector((0, 0, 1))
            yaw = math.atan2(normal.x, -normal.y) + rotation.y * dt * 1.5
            pitch = math.acos(max(-1.0, min(1.0, normal.z))) + rotation.x * dt * 1.5
            pitch = max(0.001, min(math.pi - 0.001, pitch))
            orientation = Quaternion((0, 0, 1), yaw) @ Quaternion((1, 0, 0), pitch)
        elif rotation.length > 0.000001:
            orientation = orientation @ Quaternion(rotation.normalized(), rotation.length * dt * 1.5)
        orientation.normalize()
        region.view_rotation = orientation
    pan = Vector((movement.x, movement.y, 0)) * (distance * dt)
    if prefs.navigation == "FREE":
        pan.z = movement.z * distance * dt
    else:
        region.view_distance = max(0.001, min(1.0e8, distance * math.exp(-movement.z * dt * 1.5)))
    region.view_location += orientation @ pan


def tick():
    prefs = preferences()
    if not prefs:
        return None
    now = time.monotonic()
    dt = min(max(now - runtime.previous, 0.0), 0.05)
    runtime.previous = now
    if not prefs.enabled:
        runtime.status = "Orbi control is disabled"
        return 0.1
    # Include bindings introduced by a keymap change while the add-on is active.
    runtime.take_over()
    axes = runtime.read(now)
    if not axes or not runtime.foreground() or max(map(abs, axes)) < 0.00001:
        return 0.012
    window = bpy.context.window
    if not window:
        return 0.012
    area = bpy.context.area
    if not area or area.type != "VIEW_3D":
        area = next((item for item in window.screen.areas if item.type == "VIEW_3D"), None)
    if area:
        region = area.spaces.active.region_3d
        if region and region.view_perspective != "CAMERA":
            navigate(region, axes, dt, prefs)
            area.tag_redraw()
    return 0.012


@persistent
def after_load(_):
    runtime.restore_bindings()
    runtime.close()


class ORBI_OT_BlockNativeMotion(bpy.types.Operator):
    bl_idname = "orbi.block_native_motion"
    bl_label = "Orbi native motion filter"
    bl_options = {"INTERNAL"}

    @classmethod
    def poll(cls, context):
        prefs = preferences()
        return prefs is not None and prefs.enabled

    def execute(self, context):
        return {"FINISHED"}


class ORBI_Preferences(bpy.types.AddonPreferences):
    bl_idname = __package__
    enabled: BoolProperty(name="Enable Orbi control", default=True, update=update_enabled)
    show_focus: BoolProperty(
        name="Show orbit center", default=True, update=redraw_views,
        description="Mark the current view pivot used for Orbi navigation",
    )
    navigation: EnumProperty(
        name="Navigation",
        items=[("ORBIT", "Orbit", "Pan and zoom around the view center"),
               ("FREE", "Free", "Translate and rotate in view-local space")],
        default="ORBIT",
    )
    rotation: EnumProperty(
        name="Rotation",
        items=[("TRACKBALL", "Trackball", "Allow all three rotation axes"),
               ("TURNTABLE", "Turntable", "Keep the horizon level; roll is ignored")],
        default="TRACKBALL",
    )

    def draw(self, context):
        draw_controls(self.layout, self)


def draw_controls(layout, prefs):
    layout.prop(prefs, "enabled")
    layout.label(text=runtime.status)
    column = layout.column()
    column.enabled = prefs.enabled
    column.prop(prefs, "navigation")
    column.prop(prefs, "rotation")
    column.prop(prefs, "show_focus")
    layout.label(text="Configure axes in Orbi Studio > Blender")


class ORBI_PT_Control(bpy.types.Panel):
    bl_label = "Orbi 3D Mouse"
    bl_space_type = "VIEW_3D"
    bl_region_type = "UI"
    bl_category = "Orbi"

    def draw(self, context):
        prefs = preferences()
        if prefs:
            draw_controls(self.layout, prefs)


classes = (ORBI_Preferences, ORBI_OT_BlockNativeMotion, ORBI_PT_Control)


def register():
    for cls in classes:
        bpy.utils.register_class(cls)
    bpy.app.handlers.load_post.append(after_load)
    bpy.app.timers.register(tick, first_interval=0.1, persistent=True)
    runtime.draw_handle = bpy.types.SpaceView3D.draw_handler_add(
        draw_focus, (), "WINDOW", "POST_VIEW",
    )
    redraw_views()


def unregister():
    if runtime.draw_handle is not None:
        bpy.types.SpaceView3D.draw_handler_remove(runtime.draw_handle, "WINDOW")
        runtime.draw_handle = None
    if bpy.app.timers.is_registered(tick):
        bpy.app.timers.unregister(tick)
    for handlers, callback in ((bpy.app.handlers.load_post, after_load),):
        if callback in handlers:
            handlers.remove(callback)
    runtime.restore_bindings()
    runtime.close()
    for cls in reversed(classes):
        bpy.utils.unregister_class(cls)
    redraw_views()
