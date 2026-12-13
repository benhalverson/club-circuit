"""Studio photographs of the editable B74.2. The source file is never saved.

blender -b Art/B74/B74.blend -P Art/B74/studio.py -- Custom
Repeat with Stock, BodyOff or Rear. Outputs go to Docs/B74.
"""

import math
from pathlib import Path
import sys

import bpy
from mathutils import Matrix, Vector
import numpy as np


# Azimuth from +X, camera elevation, focal length, maximum frame coverage.
SHOTS = {
    "Custom": (-55, 23, 78, .89),
    "Stock": (50, 29, 82, .88),
    "BodyOff": (-68, 56, 85, .89),
    "Rear": (136, 20, 80, .88),
}
FOCUS = Vector((0, 0, 4.6))
UP = Vector((0, 0, 1))
ROOT = Path(__file__).resolve().parents[2]


def cycles(scene):
    scene.render.engine = 'CYCLES'
    scene.cycles.device = 'CPU'
    scene.cycles.samples = 72
    scene.cycles.use_adaptive_sampling = True
    scene.cycles.adaptive_threshold = .015
    scene.cycles.use_denoising = True
    scene.cycles.max_bounces = 7
    scene.cycles.diffuse_bounces = 3
    scene.cycles.glossy_bounces = 4
    scene.cycles.sample_clamp_indirect = 4.
    scene.render.resolution_x = 1920
    scene.render.resolution_y = 1280
    scene.render.resolution_percentage = 100
    scene.render.pixel_aspect_x = scene.render.pixel_aspect_y = 1.
    scene.render.use_border = False
    scene.render.film_transparent = False
    scene.render.image_settings.file_format = 'PNG'
    scene.render.image_settings.color_mode = 'RGB'
    scene.render.image_settings.color_depth = '8'
    scene.view_settings.view_transform = 'AgX'
    scene.view_settings.look = 'AgX - Medium High Contrast'
    scene.view_settings.exposure = .20
    scene.view_settings.gamma = 1.
    prefs = bpy.context.preferences.addons['cycles'].preferences
    for api in ('OPTIX', 'CUDA', 'HIP', 'METAL', 'ONEAPI'):
        try:
            prefs.compute_device_type = api
            prefs.refresh_devices()
            devices = [d for d in prefs.devices if d.type == api]
            if devices:
                for device in prefs.devices:
                    device.use = device.type == api
                scene.cycles.device = 'GPU'
                print("B74 studio:", api, [d.name for d in devices])
                break
        except (TypeError, RuntimeError, ValueError):
            continue


def setup_buggy(scene, variant):
    buggy = bpy.data.collections["Buggy"]
    for obj in scene.objects:
        if obj.type == 'LIGHT' or (obj.type == 'MESH' and obj.name not in buggy.all_objects):
            obj.hide_render = True
    for package in ('Stock', 'Custom'):
        for part in ('Wing', 'Shell'):
            kit = buggy.children[part + package]
            selected = (package == 'Stock') == (variant == 'Stock')
            hidden = not selected or (variant == 'BodyOff' and part == 'Shell')
            kit.hide_viewport = kit.hide_render = hidden
    bpy.context.view_layer.update()
    # Frame the silhouette of the fitted package, excluding the hidden shell
    # and wing. Geometry can have a common origin but separate object transforms.
    points = []
    for group in buggy.children:
        if group.hide_render:
            continue
        for obj in group.all_objects:
            if obj.type != 'MESH' or obj.hide_render or not obj.data.vertices:
                continue
            xyz = np.empty(3 * len(obj.data.vertices), dtype=np.float32)
            obj.data.vertices.foreach_get("co", xyz)
            transform = np.asarray(obj.matrix_world)
            points.append(xyz.reshape(-1, 3) @ transform[:3, :3].T + transform[:3, 3])
    return np.vstack(points)


def link(scene, name, data):
    obj = bpy.data.objects.new(name, data)
    scene.collection.objects.link(obj)
    return obj


def camera(scene, points, variant):
    azimuth, pitch, lens, coverage = SHOTS[variant]
    az, el = map(math.radians, (azimuth, pitch))
    toward = Vector((math.cos(az), math.sin(az), 0))
    right = UP.cross(toward)
    back = toward * math.cos(el) + UP * math.sin(el)
    basis = Matrix((right, back.cross(right), back)).transposed()
    cam = link(scene, "Studio", bpy.data.cameras.new("Studio lens"))
    scene.camera = cam
    cam.rotation_euler = basis.to_euler()
    cam.data.sensor_fit = 'HORIZONTAL'
    cam.data.sensor_width = 36.
    cam.data.lens = lens
    # Perspective-aware fit. Blender expresses both lens shifts in sensor widths.
    xyz = (points - np.asarray(FOCUS)) @ np.asarray(basis)
    x, y, z = xyz.T
    near, far = z.max() + 1, 250.
    for _ in range(20):
        distance = (near + far) * .5
        scale = lens / (36. * (distance - z))
        u, v = x * scale, y * scale
        if max(np.ptp(u), np.ptp(v) * 1.5) > coverage:
            near = distance
        else:
            far = distance
    cam.location = FOCUS + back * distance
    cam.data.shift_x = float((u.max() + u.min()) * .5)
    cam.data.shift_y = float((v.max() + v.min()) * .5)
    return toward, right


def seamless(scene):
    # Large dark sweep. The lowest camera angle remains above the horizon.
    mesh = bpy.data.meshes.new("Sweep")
    mesh.from_pydata([(-2000, -2000, 0), (2000, -2000, 0),
                      (2000, 2000, 0), (-2000, 2000, 0)], [], [(0, 1, 2, 3)])
    floor = link(scene, "Sweep", mesh)
    material = bpy.data.materials.new("Cool graphite paper")
    material.use_nodes = True
    nodes, links = material.node_tree.nodes, material.node_tree.links
    shader = nodes["Principled BSDF"]
    shader.inputs["Base Color"].default_value = (.045, .054, .069, 1.)
    shader.inputs["Roughness"].default_value = .60
    tex = nodes.new("ShaderNodeTexCoord")
    noise = nodes.new("ShaderNodeTexNoise")
    noise.inputs["Scale"].default_value = 14.
    noise.inputs["Detail"].default_value = 2.
    bump = nodes.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = .18
    bump.inputs["Distance"].default_value = .008
    links.new(tex.outputs["Object"], noise.inputs["Vector"])
    links.new(noise.outputs["Fac"], bump.inputs["Height"])
    links.new(bump.outputs["Normal"], shader.inputs["Normal"])
    floor.data.materials.append(material)


def lighting(scene, toward, right):
    world = bpy.data.worlds.new("Neutral surround")
    world.use_nodes = True
    world.node_tree.nodes["Background"].inputs["Color"].default_value = (.76, .82, .90, 1.)
    world.node_tree.nodes["Background"].inputs["Strength"].default_value = .17
    scene.world = world

    def softbox(name, position, size, energy, color, axis):
        data = bpy.data.lights.new(name, 'AREA')
        data.shape = 'RECTANGLE'
        data.size, data.size_y = size
        data.energy = energy
        data.color = color
        lamp = link(scene, name, data)
        lamp.location = position
        z = (position - FOCUS).normalized()
        y = z.cross(axis).normalized()
        lamp.rotation_euler = Matrix((y.cross(z), y, z)).transposed().to_euler()

    # Light the face of the nearest wheel without flattening the pin pattern.
    softbox("Silk", -34*right + 16*toward + 48*UP, (46, 25),
            23700, (1., .97, .92), right)
    softbox("Wheel fill", 36*right + 25*toward + 18*UP, (26, 10),
            4700, (.87, .94, 1.), UP)
    # Two narrow, unobstructed highlight bands trace the shell and rear lip.
    softbox("Cove strip", 16*right - 33*toward + 29*UP, (52, 7),
            13600, (.77, .89, 1.), right)
    softbox("Roof strip", -5*toward + 46*UP, (55, 6),
            6900, (1., 1., 1.), Vector((1, 0, 0)))


def main(variant):
    scene = bpy.context.scene
    cycles(scene)
    points = setup_buggy(scene, variant)
    toward, right = camera(scene, points, variant)
    seamless(scene)
    lighting(scene, toward, right)
    path = ROOT / "Docs" / "B74" / (variant + ".png")
    path.parent.mkdir(parents=True, exist_ok=True)
    scene.render.filepath = str(path)
    try:
        bpy.ops.render.render(write_still=True)
    except RuntimeError as error:
        if scene.cycles.device != 'GPU':
            raise
        print("B74 studio: retrying on CPU after", error)
        scene.cycles.device = 'CPU'
        bpy.ops.render.render(write_still=True)


if __name__ == "__main__":
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    main(args[0] if args else "Custom")
