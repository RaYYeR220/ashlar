"""Writes the lantern test model (a small textured GLB) used by the Unreal tests and demos.

The model is built here from boxes, a pyramid and a ring, with a 64x64 base color texture
(PNG, embedded) and two materials, under a node with a translation and a scale, so a loader
has to handle buffers, accessors, images, samplers, materials and node transforms.

    python tools/models/make_lantern.py [output.glb]
"""
import json
import math
import struct
import sys
import zlib
from pathlib import Path

OUT = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[2] / "unreal/Plugins/Ashlar/Resources/Models/lantern.glb"


def png(width, height, pixel):
    """An RGBA8 PNG from pixel(x, y) -> (r, g, b, a)."""
    rows = bytearray()
    for y in range(height):
        rows.append(0)
        for x in range(width):
            rows.extend(pixel(x, y))
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    header = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(bytes(rows), 9)) + chunk(b"IEND", b"")


def texture(x, y):
    # Left half: brass with horizontal bands. Right half: warm glass glow with a soft centre.
    if x < 32:
        band = 18 if (y // 8) % 2 else 0
        return (196 - band, 148 - band, 62 - band // 2, 255)
    cx, cy = 48, 32
    d = math.hypot(x - cx, y - cy) / 22.0
    glow = max(0.0, 1.0 - d)
    return (int(255 * (0.85 + 0.15 * glow)), int(200 + 50 * glow), int(110 + 90 * glow), 255)


class Mesh:
    def __init__(self):
        self.positions, self.normals, self.uvs, self.indices = [], [], [], []

    def quad(self, a, b, c, d, n, uv0, uv1):
        base = len(self.positions)
        self.positions += [a, b, c, d]
        self.normals += [n] * 4
        (u0, v0), (u1, v1) = uv0, uv1
        self.uvs += [(u0, v1), (u1, v1), (u1, v0), (u0, v0)]
        self.indices += [base, base + 1, base + 2, base, base + 2, base + 3]

    def tri(self, a, b, c, uv):
        base = len(self.positions)
        ux = [b[i] - a[i] for i in range(3)]
        vx = [c[i] - a[i] for i in range(3)]
        n = (ux[1] * vx[2] - ux[2] * vx[1], ux[2] * vx[0] - ux[0] * vx[2], ux[0] * vx[1] - ux[1] * vx[0])
        length = math.sqrt(sum(v * v for v in n)) or 1.0
        n = tuple(v / length for v in n)
        self.positions += [a, b, c]
        self.normals += [n] * 3
        self.uvs += uv
        self.indices += [base, base + 1, base + 2]

    def box(self, x0, y0, z0, x1, y1, z1, uv0, uv1):
        # Counter-clockwise faces seen from outside (glTF front faces).
        self.quad((x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1), (0, 0, 1), uv0, uv1)
        self.quad((x1, y0, z0), (x0, y0, z0), (x0, y1, z0), (x1, y1, z0), (0, 0, -1), uv0, uv1)
        self.quad((x1, y0, z1), (x1, y0, z0), (x1, y1, z0), (x1, y1, z1), (1, 0, 0), uv0, uv1)
        self.quad((x0, y0, z0), (x0, y0, z1), (x0, y1, z1), (x0, y1, z0), (-1, 0, 0), uv0, uv1)
        self.quad((x0, y1, z1), (x1, y1, z1), (x1, y1, z0), (x0, y1, z0), (0, 1, 0), uv0, uv1)
        self.quad((x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1), (0, -1, 0), uv0, uv1)


brass = ((0.02, 0.02), (0.48, 0.98))
glass = ((0.55, 0.1), (0.95, 0.9))

metal = Mesh()
metal.box(-0.32, 0.0, -0.32, 0.32, 0.08, 0.32, *brass)        # base plate
metal.box(-0.26, 0.08, -0.26, 0.26, 0.12, 0.26, *brass)       # foot
for sx in (-1, 1):                                             # corner posts
    for sz in (-1, 1):
        metal.box(sx * 0.25 - 0.03, 0.12, sz * 0.25 - 0.03, sx * 0.25 + 0.03, 0.78, sz * 0.25 + 0.03, *brass)
metal.box(-0.3, 0.78, -0.3, 0.3, 0.84, 0.3, *brass)           # top plate
apex = (0.0, 1.12, 0.0)                                        # roof pyramid
corners = [(-0.3, 0.84, 0.3), (0.3, 0.84, 0.3), (0.3, 0.84, -0.3), (-0.3, 0.84, -0.3)]
for i in range(4):
    metal.tri(corners[i], corners[(i + 1) % 4], apex, [(0.05, 0.95), (0.45, 0.95), (0.25, 0.1)])
segments = 12                                                  # handle ring (a flat torus band)
for i in range(segments):
    a0 = math.pi * i / segments
    a1 = math.pi * (i + 1) / segments
    p = lambda a, r, z: (math.cos(a) * r, 1.12 + math.sin(a) * r, z)
    metal.quad(p(a1, 0.16, 0.02), p(a0, 0.16, 0.02), p(a0, 0.2, 0.02), p(a1, 0.2, 0.02), (0, 0, 1), *brass)
    metal.quad(p(a0, 0.16, -0.02), p(a1, 0.16, -0.02), p(a1, 0.2, -0.02), p(a0, 0.2, -0.02), (0, 0, -1), *brass)

light = Mesh()
light.box(-0.21, 0.12, -0.21, 0.21, 0.78, 0.21, *glass)         # glowing glass body

buffer = bytearray()
views, accessors = [], []


def add_view(data, target):
    while len(buffer) % 4:
        buffer.append(0)
    views.append({"buffer": 0, "byteOffset": len(buffer), "byteLength": len(data), **({"target": target} if target else {})})
    buffer.extend(data)
    return len(views) - 1


def add_accessor(values, kind, component=5126):
    flat = [c for v in values for c in (v if isinstance(v, tuple) else (v,))]
    fmt = "<%d%s" % (len(flat), "f" if component == 5126 else "H")
    view = add_view(struct.pack(fmt, *flat), 34963 if component == 5123 else 34962)
    acc = {"bufferView": view, "componentType": component, "count": len(values), "type": kind}
    if kind == "VEC3" and component == 5126:
        acc["min"] = [min(v[i] for v in values) for i in range(3)]
        acc["max"] = [max(v[i] for v in values) for i in range(3)]
    accessors.append(acc)
    return len(accessors) - 1


def primitive(mesh, material):
    return {
        "attributes": {
            "POSITION": add_accessor(mesh.positions, "VEC3"),
            "NORMAL": add_accessor(mesh.normals, "VEC3"),
            "TEXCOORD_0": add_accessor(mesh.uvs, "VEC2"),
        },
        "indices": add_accessor(mesh.indices, "SCALAR", 5123),
        "material": material,
    }


primitives = [primitive(metal, 0), primitive(light, 1)]
image_view = add_view(png(64, 64, texture), None)

gltf = {
    "asset": {"version": "2.0", "generator": "ashlar tools/models/make_lantern.py"},
    "scene": 0,
    "scenes": [{"nodes": [0]}],
    "nodes": [{"name": "Lantern", "mesh": 0, "translation": [0.0, 0.0, 0.0], "scale": [1.0, 1.0, 1.0]}],
    "meshes": [{"name": "Lantern", "primitives": primitives}],
    "materials": [
        {"name": "Brass", "pbrMetallicRoughness": {"baseColorTexture": {"index": 0}, "metallicFactor": 0.85, "roughnessFactor": 0.35}},
        {"name": "Glow", "pbrMetallicRoughness": {"baseColorTexture": {"index": 0}, "metallicFactor": 0.0, "roughnessFactor": 0.2},
         "emissiveFactor": [1.0, 0.62, 0.25]},
    ],
    "textures": [{"source": 0, "sampler": 0}],
    "samplers": [{"magFilter": 9729, "minFilter": 9987}],
    "images": [{"bufferView": image_view, "mimeType": "image/png", "name": "lantern"}],
    "buffers": [{"byteLength": 0}],
    "bufferViews": views,
    "accessors": accessors,
}
while len(buffer) % 4:
    buffer.append(0)
gltf["buffers"][0]["byteLength"] = len(buffer)

json_bytes = json.dumps(gltf, separators=(",", ":")).encode()
json_bytes += b" " * ((4 - len(json_bytes) % 4) % 4)
glb = struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(json_bytes) + 8 + len(buffer))
glb += struct.pack("<II", len(json_bytes), 0x4E4F534A) + json_bytes
glb += struct.pack("<II", len(buffer), 0x004E4942) + bytes(buffer)
OUT.parent.mkdir(parents=True, exist_ok=True)
OUT.write_bytes(glb)
print(f"{OUT}: {len(glb)} bytes, {len(metal.positions) + len(light.positions)} vertices, "
      f"{(len(metal.indices) + len(light.indices)) // 3} triangles")
