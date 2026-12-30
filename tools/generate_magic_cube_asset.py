#!/usr/bin/env python3
"""Render a transparent, editable crystal-cube asset with the installed Blender."""

import math
import sys
from pathlib import Path

import bpy
from mathutils import Vector


def emission_material(name, color, strength):
    material = bpy.data.materials.new(name)
    material.diffuse_color = (*color, 1.0)
    material.use_nodes = True
    nodes = material.node_tree.nodes
    nodes.clear()
    output = nodes.new("ShaderNodeOutputMaterial")
    shader = nodes.new("ShaderNodeEmission")
    shader.inputs["Color"].default_value = (*color, 1.0)
    shader.inputs["Strength"].default_value = strength
    material.node_tree.links.new(shader.outputs[0], output.inputs["Surface"])
    return material


def set_input(shader, candidates, value):
    for name in candidates:
        socket = shader.inputs.get(name)
        if socket is not None:
            socket.default_value = value
            return


def glass_material():
    material = bpy.data.materials.new("Prism | deep blue crystal")
    material.diffuse_color = (0.035, 0.075, 0.28, 0.82)
    material.use_nodes = True
    shader = material.node_tree.nodes.get("Principled BSDF")
    set_input(shader, ["Base Color"], (0.035, 0.075, 0.28, 1.0))
    set_input(shader, ["Metallic"], 0.42)
    set_input(shader, ["Roughness"], 0.16)
    set_input(shader, ["Transmission Weight", "Transmission"], 0.22)
    set_input(shader, ["Coat Weight", "Clearcoat"], 0.72)
    set_input(shader, ["Coat Roughness", "Clearcoat Roughness"], 0.12)
    set_input(shader, ["Emission Color", "Emission"], (0.025, 0.12, 0.75, 1.0))
    set_input(shader, ["Emission Strength"], 0.22)
    return material


def aim_at(obj, point):
    obj.rotation_euler = (Vector(point) - obj.location).to_track_quat("-Z", "Y").to_euler()


def add_area(name, location, color, power, size):
    data = bpy.data.lights.new(name, "AREA")
    data.energy = power
    data.color = color
    data.shape = "DISK"
    data.size = size
    light = bpy.data.objects.new(name, data)
    bpy.context.collection.objects.link(light)
    light.location = location
    aim_at(light, (0, 0, 0))


def main():
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    if len(args) != 2:
        raise SystemExit("usage: blender --background --python tools/generate_magic_cube_asset.py -- OUTPUT.png SCENE.blend")
    render_path, blend_path = map(lambda value: str(Path(value).expanduser().resolve()), args)

    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.samples = 48
    scene.cycles.use_denoising = True
    scene.render.resolution_x = 1536
    scene.render.resolution_y = 1536
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGBA"
    scene.render.image_settings.color_depth = "8"
    scene.render.film_transparent = True
    scene.render.filepath = render_path
    scene.view_settings.view_transform = "AgX"
    scene.render.threads_mode = "FIXED"
    scene.render.threads = 8

    world = bpy.data.worlds.new("Transparent studio")
    scene.world = world
    world.use_nodes = True
    world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.11, 0.18, 0.42, 1)
    world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.24
    world.color = (0.0, 0.0, 0.0)

    cyan = emission_material("Prism | cyan edge light", (0.10, 0.78, 1.0), 5.5)
    violet = emission_material("Prism | violet edge light", (0.60, 0.24, 1.0), 4.0)
    white = emission_material("Prism | glyph", (0.76, 0.96, 1.0), 3.2)
    core_light = emission_material("Prism | inner energy", (0.12, 0.35, 1.0), 2.3)

    bpy.ops.mesh.primitive_cube_add(size=2.0, location=(0, 0, 0))
    cube = bpy.context.object
    cube.name = "Editable beveled glass cube"
    cube.data.materials.append(glass_material())
    bevel = cube.modifiers.new("Soft crystal bevels", "BEVEL")
    bevel.width = 0.105
    bevel.segments = 8
    cube.modifiers.new("Weighted crystal normals", "WEIGHTED_NORMAL")

    bpy.ops.mesh.primitive_cube_add(size=2.04, location=(0, 0, 0))
    edges = bpy.context.object
    edges.name = "Separate emissive cube edge cage"
    wire = edges.modifiers.new("Fine luminous edges", "WIREFRAME")
    wire.thickness = 0.025
    edges.modifiers.new("Rounded edge glints", "BEVEL").width = 0.012
    edges.data.materials.append(cyan)

    bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=1, radius=0.40, location=(0, 0, 0))
    core = bpy.context.object
    core.name = "Floating inner prism"
    core.data.materials.append(core_light)
    core.modifiers.new("Facet normals", "WEIGHTED_NORMAL")

    # A restrained terminal glyph preserves the product's software-management identity.
    bpy.ops.object.text_add(location=(-0.02, -1.034, -0.015))
    glyph = bpy.context.object
    glyph.name = "Front face terminal glyph"
    glyph.data.body = ">_"
    glyph.data.align_x = "CENTER"
    glyph.data.align_y = "CENTER"
    glyph.data.size = 0.43
    glyph.data.extrude = 0.003
    glyph.rotation_euler = (math.radians(90), 0, 0)
    glyph.data.materials.append(white)

    # Small facets sit outside the silhouette so the QML orbit shader can overlap them.
    for index, (location, scale) in enumerate([
        ((-1.18, -0.06, 0.77), 0.075), ((1.16, 0.02, -0.72), 0.06),
        ((0.72, -0.52, 1.14), 0.05), ((-0.78, 0.43, -1.12), 0.045),
    ]):
        bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=1, radius=scale, location=location)
        shard = bpy.context.object
        shard.name = f"Floating facet {index + 1}"
        shard.rotation_euler = (0.4 + index, 0.7 - index * 0.2, 0.3 * index)
        shard.data.materials.append(violet if index % 2 else cyan)

    add_area("Cool key light", (3.8, -4.8, 5.2), (0.36, 0.78, 1.0), 760, 3.2)
    add_area("Magenta rim light", (-4.0, 0.6, 2.6), (0.76, 0.25, 1.0), 640, 2.8)
    add_area("Blue fill light", (0.4, 4.0, 1.2), (0.15, 0.42, 1.0), 520, 3.0)

    camera_data = bpy.data.cameras.new("Prism orthographic camera")
    camera = bpy.data.objects.new("Prism orthographic camera", camera_data)
    bpy.context.collection.objects.link(camera)
    camera.location = (4.0, -7.0, 4.1)
    aim_at(camera, (0, 0, 0))
    camera_data.type = "ORTHO"
    camera_data.ortho_scale = 4.25
    scene.camera = camera

    scene.use_nodes = True
    nodes = scene.node_tree.nodes
    links = scene.node_tree.links
    render_layers = nodes.get("Render Layers")
    composite = nodes.get("Composite")
    glare = nodes.new("CompositorNodeGlare")
    glare.glare_type = "FOG_GLOW"
    glare.quality = "HIGH"
    glare.threshold = 1.1
    glare.size = 7
    links.new(render_layers.outputs["Image"], glare.inputs["Image"])
    links.new(glare.outputs["Image"], composite.inputs["Image"])

    Path(render_path).parent.mkdir(parents=True, exist_ok=True)
    Path(blend_path).parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=blend_path)
    bpy.ops.render.render(write_still=True)
    print(f"RENDER={render_path}")
    print(f"SCENE={blend_path}")


if __name__ == "__main__":
    main()
