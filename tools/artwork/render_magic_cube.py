"""Render the production UI's central prism with Blender in background mode."""

from pathlib import Path
import math

import bpy
from mathutils import Vector


PROJECT_ROOT = Path(__file__).resolve().parents[2]
ASSET_DIR = PROJECT_ROOT / "src" / "qtquick" / "assets"
OUTPUT = ASSET_DIR / "magic-cube.png"
BLEND_FILE = ASSET_DIR / "central-magic-cube.blend"


def emission_material(name: str, color: tuple[float, float, float, float], strength: float):
    material = bpy.data.materials.new(name)
    material.diffuse_color = color
    material.use_nodes = True
    nodes = material.node_tree.nodes
    nodes.clear()
    output = nodes.new("ShaderNodeOutputMaterial")
    emission = nodes.new("ShaderNodeEmission")
    emission.inputs["Color"].default_value = color
    emission.inputs["Strength"].default_value = strength
    material.node_tree.links.new(emission.outputs["Emission"], output.inputs["Surface"])
    return material


def add_edge(a: Vector, b: Vector, material, name: str):
    curve = bpy.data.curves.new(name, "CURVE")
    curve.dimensions = "3D"
    curve.resolution_u = 1
    curve.bevel_depth = 0.018
    curve.bevel_resolution = 4
    spline = curve.splines.new("POLY")
    spline.points.add(1)
    for point, value in zip(spline.points, (a, b)):
        point.co = (value.x, value.y, value.z, 1)
    obj = bpy.data.objects.new(name, curve)
    bpy.context.collection.objects.link(obj)
    obj.data.materials.append(material)


def main():
    ASSET_DIR.mkdir(parents=True, exist_ok=True)
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.delete(use_global=False)

    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.samples = 32
    scene.cycles.use_denoising = True
    scene.render.resolution_x = 768
    scene.render.resolution_y = 768
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGBA"
    scene.render.film_transparent = True
    scene.render.filepath = str(OUTPUT)
    scene.view_settings.view_transform = "Standard"
    scene.view_settings.look = "Medium High Contrast"
    scene.view_settings.exposure = 0
    scene.view_settings.gamma = 1

    world = bpy.data.worlds.new("Transparent UI asset world")
    world.use_nodes = True
    world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.2, 0.25, 0.5, 1)
    world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.18
    scene.world = world

    bpy.ops.mesh.primitive_cube_add(size=1.72, location=(0, 0, 0))
    cube = bpy.context.object
    cube.name = "Prismatic terminal cube"
    bevel = cube.modifiers.new("Soft optical corners", "BEVEL")
    bevel.width = 0.075
    bevel.segments = 5
    cube.modifiers.new("Weighted face normals", "WEIGHTED_NORMAL")

    glass = bpy.data.materials.new("Blue violet tinted crystal")
    glass.diffuse_color = (0.23, 0.27, 0.83, 1)
    glass.use_nodes = True
    principled = glass.node_tree.nodes.get("Principled BSDF")
    principled.inputs["Base Color"].default_value = (0.14, 0.2, 0.72, 1)
    principled.inputs["Metallic"].default_value = 0.24
    principled.inputs["Roughness"].default_value = 0.19
    principled.inputs["Transmission Weight"].default_value = 0.34
    principled.inputs["IOR"].default_value = 1.34
    principled.inputs["Coat Weight"].default_value = 0.45
    cube.data.materials.append(glass)

    cyan = emission_material("Cyan edge light", (0.24, 0.82, 1, 1), 3.2)
    violet = emission_material("Violet edge light", (0.72, 0.34, 1, 1), 3.8)
    white = emission_material("Terminal glyph", (0.78, 0.95, 1, 1), 3.5)
    face = emission_material("Deep terminal glass", (0.025, 0.045, 0.21, 1), 0.4)

    edge_extent = 0.88
    vertices = [Vector((x * edge_extent, y * edge_extent, z * edge_extent))
                for x in (-1, 1) for y in (-1, 1) for z in (-1, 1)]
    for i, a in enumerate(vertices):
        for b in vertices[i + 1:]:
            if sum(abs(x - y) > 0.01 for x, y in zip(a, b)) == 1:
                add_edge(a, b, cyan if (i % 3) else violet, "Neon cube edge")

    bpy.ops.mesh.primitive_plane_add(size=1.12, location=(0, -0.884, 0.02))
    panel = bpy.context.object
    panel.name = "Terminal face inset"
    panel.rotation_euler[0] = math.radians(90)
    panel.data.materials.append(face)

    bpy.ops.object.text_add(location=(-0.39, -0.905, -0.17))
    terminal = bpy.context.object
    terminal.name = "Terminal prompt glyph"
    terminal.data.body = ">_"
    terminal.data.align_x = "CENTER"
    terminal.data.align_y = "CENTER"
    terminal.data.size = 0.68
    terminal.data.extrude = 0.004
    terminal.rotation_euler = (math.radians(90), 0, 0)
    terminal.data.materials.append(white)

    for name, location, color, energy, size in (
        ("Cool key", (3, -4, 4), (0.32, 0.68, 1), 480, 4),
        ("Violet rim", (-4, -1, 1), (0.58, 0.25, 1), 360, 3),
        ("Pink backlight", (1, 3, 2), (1, 0.28, 0.74), 520, 3),
    ):
        bpy.ops.object.light_add(type="AREA", location=location)
        light = bpy.context.object
        light.name = name
        light.data.energy = energy
        light.data.shape = "DISK"
        light.data.size = size
        light.data.color = color
        light.rotation_euler = (Vector((0, 0, 0)) - light.location).to_track_quat("-Z", "Y").to_euler()

    bpy.ops.object.camera_add(location=(3.8, -5.8, 3.2))
    camera = bpy.context.object
    camera.name = "UI asset camera"
    camera.data.type = "ORTHO"
    camera.data.ortho_scale = 3.55
    camera.rotation_euler = (Vector((0, 0, 0)) - camera.location).to_track_quat("-Z", "Y").to_euler()
    scene.camera = camera

    scene.render.image_settings.compression = 18
    bpy.ops.wm.save_as_mainfile(filepath=str(BLEND_FILE))
    bpy.ops.render.render(write_still=True)
    print(f"Rendered {OUTPUT}")


if __name__ == "__main__":
    main()
