"""用 Blender 渲染界面里的立体素材，存到 src/ui/art/（docs/system/design-system.md「立体素材」）。

四类：电脑（检查器大图、列表小图）、子午环（大图和菜单头后面的玻璃环，来自品牌图标）、釉面图标块（导航、设置、控制中心）、
玻璃球（「控制中心」按钮上的那颗）。图标的线条取自 src/ui/base/icons.js，不另画一套。
只在改素材时跑，产物进仓库：编译和打包都不需要 Blender。底是透明的，深浅色界面共用一份。

用法：blender -b --factory-startup -P tools/art/render.py -- [--draft] [--out 文件夹] [名字 ...]
名字：device state fx ring gem icon，或某一个文件名（如 desktop、desktop-controlled、icon-quality）；不写就全部。
state 是远程进行中的电脑（控制中：屏幕里浮着另一台电脑的画面；被控制中：屏幕四周一圈彩光），每种两张、只有光的颜色错开半圈，
界面让它们来回淡入淡出，光就流动起来。fx 是在子午环上跑的那道光（DeviceHero.qml 让它转）。图里不写字：状态标签上写着。
"""
import math
import re
import sys
import tempfile
from pathlib import Path

import addon_utils
import bpy

ROOT = Path(__file__).resolve().parents[2]
ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
DRAFT = "--draft" in ARGS
OUT = Path(ARGS[ARGS.index("--out") + 1]).resolve() if "--out" in ARGS else ROOT / "src/ui/art"
WANT = [a for i, a in enumerate(ARGS) if not a.startswith("--") and (i == 0 or ARGS[i - 1] != "--out")]

# 图标块：文件名 → (icons.js 里的线条, 釉色)。颜色按用途分：蓝 = 画面和设备，绿 = 人和文件，紫 = 显示，灰 = 窗口和系统，红 = 断开，橙 = 网络
BLUE, GREEN, PURPLE, GRAY, RED, ORANGE = "#0A6CFF", "#12A150", "#7A3FF2", "#5B6475", "#E0352B", "#F07A00"
ICONS = {
    "devices": ("navDevices", BLUE), "shares": ("navShares", GREEN), "settings": ("navSettings", GRAY),
    "moon": ("moon", PURPLE), "link": ("link", BLUE), "download": ("download", GREEN),
    "privacy": ("privacy", PURPLE), "wireless": ("wireless", ORANGE), "fallback": ("fallback", GRAY),
    "quality": ("quality", BLUE), "display": ("display", PURPLE), "nextDisplay": ("nextDisplay", PURPLE),
    "transfer": ("transfer", GREEN), "minimize": ("minimize", GRAY), "fullscreen": ("fullscreen", GRAY),
    "restore": ("restore", GRAY), "power": ("power", RED), "phone": ("phone", GRAY), "check": ("check", GREEN), "alert": ("alert", ORANGE),
}


def rgb(hex_: str) -> tuple:
    """#RRGGBB 换成 Blender 用的线性颜色。"""
    c = [int(hex_[i:i + 2], 16) / 255 for i in (1, 3, 5)]
    return tuple(x / 12.92 if x <= 0.04045 else ((x + 0.055) / 1.055) ** 2.4 for x in c) + (1,)


def reset(w: int, h: int, samples: int):
    """空场景：Cycles、透明底、显卡渲染（没有就用处理器）。"""
    bpy.ops.wm.read_factory_settings(use_empty=True)
    addon_utils.enable("cycles")
    s = bpy.context.scene
    s.render.engine = "CYCLES"
    prefs = bpy.context.preferences.addons["cycles"].preferences
    for kind in ("OPTIX", "METAL", "CUDA"):
        try:
            prefs.compute_device_type = kind
            prefs.get_devices()
        except TypeError:  # 这个平台没有这一种
            continue
        for d in prefs.devices:
            d.use = d.type == kind
        s.cycles.device = "GPU"
        break
    s.cycles.samples = max(24, samples // 8) if DRAFT else samples
    s.cycles.use_denoising = True
    s.cycles.max_bounces = 10
    s.cycles.film_transparent_glass = True
    s.render.film_transparent = True
    s.render.resolution_x, s.render.resolution_y = w, h
    s.render.image_settings.file_format = "PNG"
    s.render.image_settings.color_mode = "RGBA"
    s.view_settings.view_transform = "Khronos PBR Neutral"  # 颜色要和界面令牌对得上，不要电影感的压色
    world = bpy.data.worlds.new("w")
    s.world = world
    world.use_nodes = True
    nt = world.node_tree  # 上亮下暗的影棚：金属和釉面靠它才有明暗过渡，只打灯会发平
    co, sep, ramp = (nt.nodes.new(f"ShaderNode{n}") for n in ("TexCoord", "SeparateXYZ", "ValToRGB"))
    nt.links.new(co.outputs["Generated"], sep.inputs[0])
    nt.links.new(sep.outputs["Z"], ramp.inputs[0])
    nt.links.new(ramp.outputs[0], nt.nodes["Background"].inputs[0])
    for stop, c in zip((ramp.color_ramp.elements[0], ramp.color_ramp.elements[1]), ((0.05, 0.06, 0.08, 1), (0.95, 0.97, 1, 1))):
        stop.color = c
    ramp.color_ramp.elements[0].position, ramp.color_ramp.elements[1].position = 0.0, 0.85  # 向上的分量，朝下全是 0
    nt.nodes["Background"].inputs[1].default_value = 0.8
    return s


def material(name: str, color: str, rough=0.3, metal=0.0, coat=0.0, glass=0.0, glow=0.0, alpha=1.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"].inputs
    b["Base Color"].default_value = rgb(color)
    b["Roughness"].default_value = rough
    b["Metallic"].default_value = metal
    b["Coat Weight"].default_value = coat
    b["Coat Roughness"].default_value = 0.06
    b["Transmission Weight"].default_value = glass
    b["IOR"].default_value = 1.46
    b["Alpha"].default_value = alpha
    if glow:
        b["Emission Color"].default_value = rgb(color)
        b["Emission Strength"].default_value = glow
    return m


def light(loc, size, power, color="#FFFFFF", target=(0, 0, 0), size_y=None):
    """一块柔光板，朝着 target。"""
    d = bpy.data.lights.new("l", "AREA")
    d.energy, d.color, d.size = power, rgb(color)[:3], size
    if size_y:
        d.shape, d.size_y = "RECTANGLE", size_y
    o = bpy.data.objects.new("l", d)
    bpy.context.collection.objects.link(o)
    o.location = loc
    aim(o, target)
    return o


def aim(o, target):
    from mathutils import Vector
    o.rotation_euler = (Vector(target) - Vector(o.location)).to_track_quat("-Z", "Y").to_euler()


def camera(loc, target, ortho=None, lens=70):
    d = bpy.data.cameras.new("c")
    if ortho:
        d.type, d.ortho_scale = "ORTHO", ortho
    d.lens = lens
    o = bpy.data.objects.new("c", d)
    bpy.context.collection.objects.link(o)
    o.location = loc
    aim(o, target)
    bpy.context.scene.camera = o


def slab(w, d, h, r, mat, loc=(0, 0, 0), rot=(0, 0, 0), bevel=0.02, power=2.0):
    """圆角板：在 XY 平面上 w × d、圆角 r、厚 h，棱倒圆。power 大于 2 时圆角是苹果图标那种连续曲率。"""
    pts, n = [], 24
    for cx, cy, a0 in ((w / 2 - r, d / 2 - r, 0), (-w / 2 + r, d / 2 - r, 90), (-w / 2 + r, -d / 2 + r, 180), (w / 2 - r, -d / 2 + r, 270)):
        for i in range(n + 1):
            a = math.radians(i * 90 / n)
            x, y = abs(math.cos(a)) ** (2 / power) * r, abs(math.sin(a)) ** (2 / power) * r
            for _ in range(a0 // 90):
                x, y = -y, x
            pts.append((cx + x, cy + y))
    me = bpy.data.meshes.new("slab")
    k = len(pts)
    me.from_pydata([(x, y, -h / 2) for x, y in pts] + [(x, y, h / 2) for x, y in pts], [],
                   [tuple(range(k))[::-1], tuple(range(k, 2 * k))] + [(i, (i + 1) % k, k + (i + 1) % k, k + i) for i in range(k)])
    o = bpy.data.objects.new("slab", me)
    bpy.context.collection.objects.link(o)
    o.location, o.rotation_euler = loc, rot
    me.materials.append(mat)
    if bevel:
        b = o.modifiers.new("b", "BEVEL")
        b.width, b.segments, b.limit_method, b.angle_limit = bevel, 6, "ANGLE", math.radians(40)
        b.harden_normals = True
    me.polygons.foreach_set("use_smooth", [True] * len(me.polygons))
    return o


def ring(radius, thick, mat, rot, loc=(0, 0, 0), sx=1.0):
    """一圈细环；sx 压扁成子午线那样的椭圆。"""
    bpy.ops.mesh.primitive_torus_add(major_radius=radius, minor_radius=thick, major_segments=192, minor_segments=24, rotation=rot, location=loc)
    o = bpy.context.object
    o.scale = (sx, 1, 1)
    o.data.materials.append(mat)
    bpy.ops.object.shade_smooth()
    return o


def ball(radius, mat, loc):
    bpy.ops.mesh.primitive_uv_sphere_add(radius=radius, segments=64, ring_count=32, location=loc)
    o = bpy.context.object
    o.data.materials.append(mat)
    bpy.ops.object.shade_smooth()
    return o


STATES = ("controlling", "controlled")
# 屏幕的四个颜色：天、光带上段、光带下段、带边的亮光（0～1，界面里看到的值）。蓝是平时和“我在动它”，紫是“别人在动这台”
SILK = {"": ((0.93, 0.96, 1), (0.30, 0.60, 1), (0.10, 0.36, 0.98), (0.55, 0.78, 1)),
        "controlling": ((0.80, 0.93, 1), (0.10, 0.55, 1), (0.02, 0.28, 0.95), (0.30, 0.85, 1)),
        "controlled": ((0.93, 0.92, 1), (0.50, 0.46, 1), (0.28, 0.22, 0.92), (0.80, 0.66, 1)),
        "remote": ((1, 0.97, 0.94), (0.62, 0.90, 1), (0.16, 0.62, 0.98), (1, 1, 1))}  # 控制中时浮出来的那台的桌面
# 屏幕四周的光，绕一圈依次是这几个颜色
EDGE = {"controlling": ((0.10, 0.85, 1), (0.55, 0.95, 1), (0.25, 0.45, 1)),
        "controlled": ((1, 0.36, 0.66), (1, 0.66, 0.30), (0.62, 0.32, 1), (0.30, 0.62, 1))}


def edge_light(u, v, asp, state: str, phase: float):
    """屏幕四周往里淡的一圈光：返回强度和颜色。phase 是颜色沿着边错开几圈。"""
    import numpy as np
    d = np.minimum(np.minimum(u, 1 - u) * asp, np.minimum(v, 1 - v))
    turn = (np.arctan2(v - 0.5, u - 0.5) / (2 * math.pi) + phase) % 1
    stops = np.array(EDGE[state])
    n = len(stops)
    at = turn * n
    i = at.astype(int) % n
    f = (at - at.astype(int))[..., None]
    f = f * f * (3 - 2 * f)
    color = stops[i] * (1 - f) + stops[(i + 1) % n] * f
    wide = 0.10 + 0.05 * np.sin(4 * math.pi * turn + 1)  # 粗细也跟着流动
    glow = 0.75 * np.exp(-d / wide) + 0.55 * np.exp(-d / 0.014)
    return np.clip(glow, 0, 1)[..., None], color


def wallpaper(w: int, h: int, state="", phase=0.0, shade=None):
    """屏幕里的画面：几条丝绸一样叠着的光带，浅底（用户 2026-12-30 嫌星球那版土，从三种草图里挑的这种；要亮，不要深色）。
    shade 是浮在前面的窗口（左、下、右、上，0～1），在它底下画一团影子：屏幕是自己发光的，渲染不出影子。"""
    import numpy as np
    y, x = np.mgrid[0:h, 0:w].astype(np.float32)
    u, v = x / w, y / h
    sky, top, low, edge = (np.array(c) for c in SILK[state])
    out = sky * (1 - 0.18 * (1 - v))[..., None]
    for i in range(7):  # 从后往前叠：每条上沿清楚，往下慢慢融进自己的颜色
        t = i / 6
        depth = 0.86 - 0.17 * i + 0.20 * np.sin(2.1 * u * np.pi * (0.75 + 0.05 * i) + 0.55 * i + 0.4) * (1 - 0.35 * t) - v
        inside = (1 / (1 + np.exp(-np.clip(depth * 260, -60, 60))))[..., None]
        lit = 0.75 * np.exp(-np.clip(depth, 0, None) * (5 + i * 0.6))[..., None]
        out = out * (1 - inside) + ((top * (1 - t) + low * t) * (1 - lit) + (edge * (1 - 0.4 * t) + 0.15 * t) * lit) * inside
    if shade:
        x0, y0, x1, y1 = shade
        away = np.hypot(np.maximum(np.maximum(x0 - u, u - x1), 0) * w / h, np.maximum(np.maximum(y0 - v, v - y1), 0))
        out = out * (1 - 0.42 * np.exp(-(away / 0.07) ** 1.5))[..., None]
    if state in EDGE:
        glow, color = edge_light(u, v, w / h, state, phase)
        out = out * (1 - glow) + color * glow
    out = np.clip(out, 0, 1) ** 2.2
    img = bpy.data.images.new("wall", w, h, float_buffer=True)
    img.pixels.foreach_set(np.concatenate([out, np.ones((h, w, 1), np.float32)], 2).astype(np.float32).ravel())
    m = bpy.data.materials.new("screen")
    m.use_nodes = True
    nt = m.node_tree
    tex = nt.nodes.new("ShaderNodeTexImage")
    tex.image = img
    co = nt.nodes.new("ShaderNodeTexCoord")
    nt.links.new(co.outputs["Generated"], tex.inputs["Vector"])
    p = nt.nodes["Principled BSDF"].inputs
    p["Base Color"].default_value = (0, 0, 0, 1)
    p["Specular IOR Level"].default_value = 0  # 不反光：灯板映在屏幕上像贴了几块白纸
    p["Emission Strength"].default_value = 1.0
    nt.links.new(tex.outputs[0], p["Emission Color"])
    return m


def screen(w, h, r, loc, tilt, state="", phase=0.0):
    """屏幕：一块贴着壁纸的薄板，立起来、往后仰 tilt 度。控制中时前面浮一块小的：另一台电脑的画面。"""
    a, shade = math.radians(tilt), None
    if state == "controlling":
        pw, ph, dx, dz = w * 0.56, h * 0.56, w * 0.03, h * 0.02
        for grow, depth, off, mat in ((0.035, 0.03, 0.20, material("rim", "#FFFFFF", 0.2, coat=1, glow=0.5)),
                                      (0, 0.004, 0.221, wallpaper(900, int(900 * ph / pw), "remote"))):
            slab(pw + grow, ph + grow, depth, r * 0.9 + grow / 2, mat,
                 (loc[0] + dx, loc[1] - off * math.cos(a) + dz * math.sin(a), loc[2] + off * math.sin(a) + dz * math.cos(a)),
                 (math.radians(90 - tilt), 0, 0), 0 if depth < 0.01 else 0.008)
        shade = (0.5 - 0.27 + 0.03, 0.5 - 0.27 - 0.05, 0.5 + 0.27 + 0.03, 0.5 + 0.27 - 0.03)
    return slab(w, h, 0.004, r, wallpaper(1200, int(1200 * h / w), state, phase, shade), loc, (math.radians(90 - tilt), 0, 0), bevel=0)


def catcher(z=0.0):
    """只接影子的地面：影子留在透明底里，放在深色浅色上都成立。"""
    bpy.ops.mesh.primitive_plane_add(size=30, location=(0, 0, z))
    bpy.context.object.name = "floor"
    bpy.context.object.is_shadow_catcher = True


def device(kind: str, state="", phase=0.0):
    reset(780, 520, 512)
    alu = material("alu", "#D9DDE3", 0.28, 1.0)
    dark = material("dark", "#07080A", 0.2, coat=0.8)
    up = math.radians(90)
    catcher()
    if kind == "desktop":
        slab(3.42, 2.04, 0.035, 0.11, dark, (0, 0, 1.66), (up, 0, 0), 0.012)
        slab(3.44, 2.06, 0.035, 0.12, alu, (0, 0.03, 1.66), (up, 0, 0), 0.014)
        screen(3.34, 1.96, 0.075, (0, -0.02, 1.66), 0, state, phase)
        slab(0.42, 1.1, 0.035, 0.03, alu, (0, 0.22, 0.58), (math.radians(80), 0, 0), 0.012)
        slab(1.05, 0.80, 0.028, 0.10, alu, (0, 0.10, 0.014), bevel=0.012)
    elif kind == "imac":
        slab(3.3, 2.28, 0.05, 0.13, alu, (0, 0, 1.76), (up, 0, 0), 0.018)
        slab(3.24, 1.90, 0.008, 0.10, material("bezel", "#F4F6FA", 0.35, coat=0.6), (0, -0.026, 1.92), (up, 0, 0), 0.003)
        screen(3.10, 1.76, 0.05, (0, -0.033, 1.92), 0, state, phase)
        slab(0.86, 0.95, 0.04, 0.04, alu, (0, 0.18, 0.42), (math.radians(80), 0, 0), 0.012)
        slab(1.05, 0.82, 0.032, 0.08, alu, (0, 0.06, 0.016), bevel=0.013)
    elif kind == "laptop":
        slab(3.5, 2.3, 0.07, 0.15, alu, (0, -0.55, 0.05), bevel=0.026)
        slab(2.95, 0.98, 0.012, 0.05, material("keys", "#15171B", 0.55), (0, -0.12, 0.083), bevel=0.004)
        key = material("key", "#2A2D33", 0.5)
        for r in range(5):
            for c in range(13):
                slab(0.195, 0.155, 0.014, 0.028, key, (-1.32 + c * 0.22, 0.26 - r * 0.187, 0.095), bevel=0.006)
        slab(1.25, 0.66, 0.006, 0.05, material("pad", "#CDD2DA", 0.35, 0.9), (0, -1.12, 0.087), bevel=0.003)
        slab(3.5, 2.2, 0.04, 0.13, alu, (0, 0.86, 1.13), (math.radians(76), 0, 0), 0.016)
        slab(3.45, 2.15, 0.008, 0.11, dark, (0, 0.836, 1.136), (math.radians(76), 0, 0), 0.003)
        screen(3.37, 2.05, 0.075, (0, 0.827, 1.148), 14, state, phase)
    else:  # mini
        slab(2.1, 2.1, 0.78, 0.46, alu, (0, 0, 0.45), bevel=0.07, power=2.6)
        slab(1.8, 1.8, 0.08, 0.4, dark, (0, 0, 0.04), bevel=0.02, power=2.6)
        ball(0.022, material("led", "#EAF6FF", glow=8), (0.78, -1.045, 0.3))
        for x in (-0.72, -0.44):
            slab(0.17, 0.062, 0.02, 0.03, dark, (x, -1.047, 0.32), (up, 0, 0), 0.004)
        ring(0.30, 0.012, material("logo", "#8A9099", 0.2, 1.0), (0, 0, 0), (0, 0, 0.842))
        ring(0.30, 0.012, material("logo2", "#8A9099", 0.2, 1.0), (0, 0, 0.35), (0, 0, 0.842), sx=0.42)
        if state:  # 没有屏幕：前面立一小块屏
            slab(1.98, 0.86, 0.03, 0.12, dark, (0, -1.28, 0.60), (math.radians(78), 0, 0), 0.012)
            screen(1.92, 0.80, 0.09, (0, -1.302, 0.602), 12, state, phase)
    c = {"desktop": 1.3, "imac": 1.45, "laptop": 0.98, "mini": 0.5}[kind]
    light((-3.5, -4, 6), 3, 330, "#FFFFFF", (0, 0, c))
    light((4.5, -1.5, 4), 1.6, 130, "#E4ECFF", (0, 0, c))
    light((0, 4.5, 4.5), 4, 260, "#DCE7FF", (0, 0, c))  # 从背后勾边
    light((0, -5, 1.2), 5, 480 if kind == "mini" else 90, "#FFFFFF", (0, 0, c), 0.5)
    dist = 7.6 if kind == "mini" else 10.4
    camera((dist * 0.16, -dist, c + dist * (0.42 if kind == "mini" else 0.3 if kind == "laptop" else 0.13)), (0, 0, c - 0.03), lens=70)


def comet(state: str):
    """在子午环外圈上跑的一道光：亮头、细尾，和 rings() 同一个镜头、同一个半径，叠上去正好压在环上。"""
    reset(640, 640, 256)
    stops, n = EDGE[state], 220
    for i in range(n):  # 从尾到头一节节变粗变亮
        t = (i + 1) / n
        c = [stops[0][k] * t + stops[-1][k] * (1 - t) for k in range(3)]
        a = math.radians(-100 * (1 - t))
        m = material(f"c{i}", "#" + "".join(f"{int(x * 255):02X}" for x in c), 0.3, glow=1.0 + 1.2 * t, alpha=t ** 1.6)
        ball(0.010 + 0.034 * t ** 2, m, (1.62 * math.cos(a), -0.05, 1.62 * math.sin(a)))
    camera((0, -10, 0), (0, 0, 0), ortho=3.5)


def rings():
    """子午环：品牌图标的圆和经线，做成三圈玻璃环，一颗蓝珠停在环上（白的在浅色界面上像断口）。电脑立在它前面。"""
    reset(640, 640, 512)
    glass = material("glass", "#5BA4FF", 0.05, 0.15, coat=1, glass=0.55, glow=0.10, alpha=0.75)
    thin = material("thin", "#8E7BFF", 0.08, 0.3, coat=1, glass=0.4, glow=0.12, alpha=0.6)
    up = math.radians(90)
    ring(1.62, 0.026, glass, (up, 0, 0))
    ring(1.62, 0.020, thin, (up, 0, math.radians(58)))
    ring(1.62, 0.014, thin, (up, 0, math.radians(-38)))
    ring(1.62, 0.014, glass, (math.radians(12), math.radians(8), 0))
    ball(0.075, material("star", "#2E8BFF", coat=1, glow=1.6), (1.62 * math.cos(math.radians(38)), -0.02, 1.62 * math.sin(math.radians(38))))
    light((-4, -4, 5), 3, 500)
    light((4, 2, 3), 3, 500, "#A78BFF")
    camera((0, -10, 1.7), (0, 0, 0), ortho=3.5)


def gem():
    """「控制中心」按钮上的玻璃球：同一个标志缩到一颗珠子大小，所以线要粗、亮点要大。"""
    reset(96, 96, 1024)
    ball(1.0, material("core", "#3E8BFF", 0.08, 0.1, coat=1, glow=0.6), (0, 0, 0))
    white = material("w", "#FFFFFF", 0.25, coat=1, glow=0.7)
    ring(1.0, 0.075, white, (math.radians(90), 0, 0))
    ring(1.0, 0.075, white, (math.radians(90), 0, math.radians(62)))
    ball(0.2, material("star", "#FFFFFF", glow=3), (0.52, -0.92, 0.25))
    light((-2.5, -3.5, 4.5), 1.6, 380)
    light((3, -1, -2.5), 2.5, 160, "#9A7BFF")
    camera((0, -9, 0), (0, 0, 0), ortho=2.3)


def fade(name, a, b, rough=0.28, coat=1.0, axis=(0.45, 0.55), glow=0.0):
    """两种颜色斜着过渡的釉面：左上 a，右下 b。"""
    m = material(name, a, rough, coat=coat)
    nt = m.node_tree
    co, sep = nt.nodes.new("ShaderNodeTexCoord"), nt.nodes.new("ShaderNodeSeparateXYZ")
    mix, ramp = nt.nodes.new("ShaderNodeMath"), nt.nodes.new("ShaderNodeValToRGB")
    nt.links.new(co.outputs["Generated"], sep.inputs[0])
    dot = nt.nodes.new("ShaderNodeVectorMath")
    dot.operation = "DOT_PRODUCT"
    dot.inputs[1].default_value = (axis[0], -axis[1], 0)
    nt.links.new(co.outputs["Generated"], dot.inputs[0])
    mix.operation = "ADD"
    mix.inputs[1].default_value = axis[1]
    nt.links.new(dot.outputs["Value"], mix.inputs[0])
    nt.links.new(mix.outputs[0], ramp.inputs[0])
    ramp.color_ramp.elements[0].color, ramp.color_ramp.elements[1].color = rgb(a), rgb(b)
    p = nt.nodes["Principled BSDF"].inputs
    nt.links.new(ramp.outputs[0], p["Base Color"])
    if glow:
        nt.links.new(ramp.outputs[0], p["Emission Color"])
        p["Emission Strength"].default_value = glow
    return m


def logo():
    """软件图标：珐琅底板上嵌一颗玻璃地球，白瓷的圈和一道子午线立在上面，一颗亮珠停在线上（就是“正在连的那台电脑”）。"""
    reset(1024, 1024, 384)
    slab(2.0, 2.0, 0.3, 0.56, fade("enamel", "#5CCBFF", "#3B2CF0", 0.4, coat=0.5, glow=0.42), (0, 0, -0.15), bevel=0.07, power=2.5)
    globe = ball(0.66, fade("globe", "#3F98FF", "#1530D8", 0.12, glow=0.38), (0, 0, 0))
    globe.scale.z = 0.62
    white = material("ceramic", "#FFFFFF", 0.22, coat=1, glow=0.22)
    ring(0.66, 0.076, white, (0, 0, 0), (0, 0, 0.05))
    # 子午线贴着球面走：过球心的大圆，绕竖轴转开、再往右倾
    n, tilt, turn = 96, math.radians(24), math.radians(24)
    cu = bpy.data.curves.new("meridian", "CURVE")
    cu.dimensions, cu.bevel_depth, cu.bevel_resolution, cu.use_fill_caps = "3D", 0.064, 12, True
    sp = cu.splines.new("POLY")
    sp.points.add(n)

    def on(t):
        x, y, z = -0.66 * math.cos(t) * math.sin(turn), 0.66 * math.sin(t), 0.66 * math.cos(t) * math.cos(turn)
        return x * math.cos(tilt) + y * math.sin(tilt), -x * math.sin(tilt) + y * math.cos(tilt), z * 0.62 + 0.05  # 两头收进圈的正中，看着是从圈上长出来的
    for i in range(n + 1):
        sp.points[i].co = (*on(math.pi * (i / n - 0.5)), 1)
    o = bpy.data.objects.new("meridian", cu)
    bpy.context.collection.objects.link(o)
    cu.materials.append(white)
    ball(0.13, material("star", "#F2FBFF", 0.1, coat=1, glow=2.2), (0.33, 0.17, 0.40))
    bpy.data.worlds["w"].node_tree.nodes["Background"].inputs[1].default_value = 0.4  # 影棚光压低：釉面把白光全反上来，蓝会发灰
    for loc, size, power, color in (((-2.0, 2.6, 3.6), 1.5, 190, "#FFFFFF"), ((3.4, -3.0, 1.4), 2.5, 60, "#8FA8FF"), ((0, 4, 1.0), 3, 50, "#DDF0FF")):
        light(loc, size, power, color).data.shape = "DISK"  # 圆灯：方灯映在球上像贴了块纸
    camera((0, 0, 9), (0, 0, 0), ortho=2.0)


def glyph(path: str, mat):
    """把 16×16 的线条图标导进来，变成立在块面上的白色圆条。"""
    svg = Path(tempfile.mkdtemp()) / "g.svg"
    svg.write_text(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 16 16" width="16" height="16"><path fill="none" stroke="#000" d="{path}"/></svg>', encoding="utf-8")
    before = set(bpy.data.objects)
    bpy.ops.import_curve.svg(filepath=str(svg))
    new = [o for o in bpy.data.objects if o not in before]
    pts = [p.co for o in new for s in o.data.splines for p in s.bezier_points]
    xs, ys = [p.x for p in pts], [p.y for p in pts]
    cx, cy, k = (min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2, 16 / SVG_SPAN * 0.0735  # 16 格铺满块面的七成
    for o in new:
        o.data.dimensions, o.data.fill_mode = "3D", "FULL"
        o.data.bevel_depth, o.data.bevel_resolution, o.data.resolution_u = STROKE / k, 8, 24
        o.data.materials.clear()
        o.data.materials.append(mat)
        o.scale = (k, k, k)
        o.location = (-cx * k, -cy * k, GLYPH_Z)
        for s in o.data.splines:
            if not s.use_cyclic_u:  # 圆头：线条两端各补一颗同样粗的球
                for p in (s.bezier_points[0].co, s.bezier_points[-1].co):
                    ball(STROKE, mat, ((p.x - cx) * k, (p.y - cy) * k, GLYPH_Z))


SVG_SPAN = 16 * 0.0254 / 90  # 导入后 16 个单位有多长（米）
STROKE, GLYPH_Z = 0.06, 0.2  # 线条的半径、立在块面多高


def icon(name: str):
    reset(128, 128, 1024)
    line, color = ICONS[name]
    slab(1.62, 1.62, 0.34, 0.44, material("enamel", color, 0.32, coat=1), bevel=0.085, power=2.5)
    glyph(LINES[line], material("glyph", "#FFFFFF", 0.35, coat=0.6, glow=0.25))
    catcher(-0.17)
    light((-1.6, 3.2, 4.2), 2.2, 190)
    light((2.5, -2.5, 3), 3, 45, "#DCE8FF")
    # 从下方斜着看一点：露出块的下沿，才有厚度
    camera((0, -2.9, 9), (0, -0.05, 0), ortho=1.98)


def lines() -> dict:
    text = (ROOT / "src/ui/base/icons.js").read_text(encoding="utf-8")
    return {m[1]: m[2] for m in re.finditer(r'^var (\w+) = "([^"]+)"', text, re.M)}


LINES = lines()
JOBS = {k: ("device", lambda k=k: device(k)) for k in ("desktop", "laptop", "mini", "imac")}
JOBS |= {f"{k}-{st}{n}": ("state", lambda k=k, st=st, ph=ph: device(k, st, ph))
         for k in ("desktop", "laptop", "mini", "imac") for st in STATES for n, ph in (("", 0.0), ("-2", 0.5))}
JOBS |= {f"fx-{st}": ("fx", lambda st=st: comet(st)) for st in STATES}
JOBS |= {"rings": ("ring", rings), "gem": ("gem", gem), "logo": ("logo", logo)}
JOBS |= {f"icon-{n}": ("icon", lambda n=n: icon(n)) for n in ICONS}


def shoot(path: Path):
    """出图。有地面时拍两遍（没有地面、有地面），把影子往外淡掉再合起来：影子直接铺到图的边上，放进界面就是一个方框。"""
    import numpy as np
    s = bpy.context.scene

    def take(p: Path):
        s.render.filepath = str(p)
        bpy.ops.render.render(write_still=True)
        img = bpy.data.images.load(str(p))
        a = np.empty(len(img.pixels), np.float32)
        img.pixels.foreach_get(a)
        return img, a.reshape(img.size[1], img.size[0], 4)

    floor = bpy.data.objects.get("floor")
    if not floor:
        take(path)
        return
    tmp = Path(tempfile.mkdtemp())
    _, both = take(tmp / "b.png")
    floor.hide_render = True
    img, only = take(tmp / "o.png")
    h, w = only.shape[:2]
    y, x = np.mgrid[0:h, 0:w].astype(np.float32)
    ys, xs = np.nonzero(only[..., 3] > 0.5)
    # 影子的中心在物体脚下；淡出的范围到图边为止
    cx, cy = (xs.min() + xs.max()) / 2, ys.min() + (ys.max() - ys.min()) * (0.12 if w != h else 0.5)
    rx, ry = min(cx, w - cx), (min(cy, h - cy) if w == h else max(cy, h * 0.16))
    d = np.sqrt(((x - cx) / rx) ** 2 + ((y - cy) / ry) ** 2)
    fade = np.clip((1 - d) / 0.55, 0, 1) if w != h else np.clip((1 - np.maximum(np.abs(x - cx) / rx, np.abs(y - cy) / ry)) / 0.2, 0, 1)
    fade = fade * fade * (3 - 2 * fade)
    a = only[..., 3]
    alpha = a + np.clip(both[..., 3] - a, 0, 1) * fade * (0.55 if w == h else 1)  # 图标小，影子重了显脏
    out = np.dstack([only[..., :3] * (a / np.maximum(alpha, 1e-4))[..., None], alpha])
    img.pixels.foreach_set(out.astype(np.float32).ravel())
    img.filepath_raw, img.file_format = str(path), "PNG"
    img.save()


OUT.mkdir(parents=True, exist_ok=True)
for name, (group, build) in JOBS.items():
    if WANT and name not in WANT and group not in WANT:
        continue
    build()
    shoot(OUT / f"{name}.png")
    print("ART", name, flush=True)
