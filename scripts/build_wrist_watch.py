import math
import os
import subprocess
import sys

import bmesh
import bpy
import io_export_i3d_10_0_2.i3d_export as exporter

FACE_WIDTH = 0.040
FACE_HEIGHT = 0.034
FACE_THICKNESS = 0.0005
BEZEL = 0.002
CASE_TOP = 0.041
CASE_BOTTOM = 0.029
STRAP_INNER_ACROSS = 0.039
STRAP_INNER_DEPTH = 0.0305
STRAP_THICKNESS = 0.0025
STRAP_WIDTH = 0.020
STRAP_SEGMENTS = 48
TEXT_LIFT = 0.0003
TEXT_LINE_PITCH = 0.010
TEXT_LINE_NAMES = ("textLine1", "textLine2", "textLine3")

ROOT_NAME = "wristWatch"
FILE_NAME = "WristWatch"

output_dir = os.path.abspath(sys.argv[sys.argv.index("--") + 1])
os.makedirs(output_dir, exist_ok=True)

dcc = exporter.dcc
dcc.isNodeVisible = lambda name: not bpy.data.objects[name].hide_get() and not bpy.data.objects[name].hide_viewport


def to_blender(point):
    x, y, z = point
    return (x, -z, y)


def to_file(vector):
    return (vector.x, vector.z, -vector.y)


def clear_scene():
    for obj in list(bpy.data.objects):
        bpy.data.objects.remove(obj, do_unlink=True)
    for mesh in list(bpy.data.meshes):
        bpy.data.meshes.remove(mesh)
    for material in list(bpy.data.materials):
        bpy.data.materials.remove(material)


def make_material(name, grey):
    material = bpy.data.materials.new(name)
    material.diffuse_color = (grey, grey, grey, 1.0)
    material.use_nodes = True
    principled = material.node_tree.nodes.get("Principled BSDF")
    if principled is not None:
        principled.inputs["Base Color"].default_value = (grey, grey, grey, 1.0)
        principled.inputs["Roughness"].default_value = 0.6
        principled.inputs["Emission Color"].default_value = (0.0, 0.0, 0.0, 1.0)
    return material


def make_object(name, vertices, faces, material, parent):
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata([to_blender(v) for v in vertices], [], faces)
    work = bmesh.new()
    work.from_mesh(mesh)
    bmesh.ops.recalc_face_normals(work, faces=work.faces)
    work.to_mesh(mesh)
    work.free()
    mesh.materials.append(material)
    mesh.update()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    obj.parent = parent
    return obj


def box(x0, x1, y0, y1, z0, z1):
    vertices = [(x, y, z) for x in (x0, x1) for y in (y0, y1) for z in (z0, z1)]
    faces = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]
    return vertices, faces


def strap():
    half = STRAP_WIDTH / 2
    vertices = []
    for i in range(STRAP_SEGMENTS):
        angle = 2 * math.pi * i / STRAP_SEGMENTS
        for across, depth in ((STRAP_INNER_ACROSS, STRAP_INNER_DEPTH),
                              (STRAP_INNER_ACROSS + STRAP_THICKNESS, STRAP_INNER_DEPTH + STRAP_THICKNESS)):
            y = across * math.cos(angle)
            z = depth * math.sin(angle)
            vertices.append((-half, y, z))
            vertices.append((half, y, z))
    faces = []
    for i in range(STRAP_SEGMENTS):
        a = 4 * i
        b = 4 * ((i + 1) % STRAP_SEGMENTS)
        faces.append((a, b, b + 1, a + 1))
        faces.append((a + 2, a + 3, b + 3, b + 2))
        faces.append((a, a + 2, b + 2, b))
        faces.append((a + 1, b + 1, b + 3, a + 3))
    return vertices, faces


def build():
    clear_scene()
    root = bpy.data.objects.new(ROOT_NAME, None)
    bpy.context.scene.collection.objects.link(root)

    case_material = make_material("watchCase", 0.06)
    face_material = make_material("watchFace", 0.01)
    strap_material = make_material("watchStrap", 0.02)

    case_x = FACE_WIDTH / 2 + BEZEL
    case_y = FACE_HEIGHT / 2 + BEZEL
    make_object("case", *box(-case_x, case_x, -case_y, case_y, CASE_BOTTOM, CASE_TOP), case_material, root)
    make_object("face", *box(-FACE_WIDTH / 2, FACE_WIDTH / 2, -FACE_HEIGHT / 2, FACE_HEIGHT / 2,
                             CASE_TOP, CASE_TOP + FACE_THICKNESS), face_material, root)
    make_object("strap", *strap(), strap_material, root)

    surface = CASE_TOP + FACE_THICKNESS
    for index, name in enumerate(TEXT_LINE_NAMES):
        line = bpy.data.objects.new(name, None)
        bpy.context.scene.collection.objects.link(line)
        line.parent = root
        line.location = to_blender((0.0, (1 - index) * TEXT_LINE_PITCH, surface + TEXT_LIFT))

    bpy.context.view_layer.update()
    return root


def bounds(objects):
    points = [to_file(obj.matrix_world @ v.co) for obj in objects for v in obj.data.vertices]
    low = [min(p[axis] for p in points) for axis in range(3)]
    high = [max(p[axis] for p in points) for axis in range(3)]
    return low, high


def record_size(root):
    face = bpy.data.objects["face"]
    shapes = [bpy.data.objects[name] for name in ("case", "face", "strap")]
    face_low, face_high = bounds([face])
    low, high = bounds(shapes)
    sizes = {
        "faceWidth": face_high[0] - face_low[0],
        "faceHeight": face_high[1] - face_low[1],
        "faceSurface": face_high[2],
        "sizeX": high[0] - low[0],
        "sizeY": high[1] - low[1],
        "sizeZ": high[2] - low[2],
    }
    for name, value in sizes.items():
        root["userAttribute_float_" + name] = round(value, 5)
        print("%s %.5f m" % (name, value))


def export():
    settings = bpy.context.scene.I3D_UIexportSettings
    settings.i3D_exportUseSoftwareFileName = False
    settings.i3D_binaryFiles = False
    i3d_path = os.path.join(output_dir, FILE_NAME + ".i3d")
    settings.i3D_exportFileLocation = i3d_path
    exporter.I3DExport(False)

    with open(i3d_path, "r", encoding="iso-8859-1") as handle:
        text = handle.read()
    text = text.replace('castsShadows="true"', 'castsShadows="false"')
    with open(i3d_path, "w", encoding="iso-8859-1", newline="") as handle:
        handle.write(text)

    converter = os.path.join(os.path.dirname(exporter.__file__), "util", "i3dConverter.exe")
    subprocess.run([converter, "-in", i3d_path, "-out", i3d_path], check=True, stdin=subprocess.DEVNULL)
    return i3d_path


watch = build()
record_size(watch)
print("Wrist Watch exported to", export())
