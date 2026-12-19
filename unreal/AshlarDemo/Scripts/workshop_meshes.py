"""Mesh data for the workshop, written as plain vertex/normal/uv/triangle lists (Unreal units, cm,
Z up). Everything is generated here: rounded boxes with real bevels, lathed shapes (a vessel, a
ring, a sphere). No Unreal dependency, so the shapes can be checked on their own.
"""
import math


class MeshData:
    def __init__(self):
        self.vertices = []
        self.normals = []
        self.uvs = []
        self.triangles = []

    def add(self, other):
        base = len(self.vertices)
        self.vertices += other.vertices
        self.normals += other.normals
        self.uvs += other.uvs
        self.triangles += [(a + base, b + base, c + base) for a, b, c in other.triangles]
        return self

    def translated(self, dx, dy, dz):
        out = MeshData()
        out.vertices = [(x + dx, y + dy, z + dz) for x, y, z in self.vertices]
        out.normals = list(self.normals)
        out.uvs = list(self.uvs)
        out.triangles = list(self.triangles)
        return out


def _normalize(v):
    length = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) or 1.0
    return (v[0] / length, v[1] / length, v[2] / length)


def _cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def _axis_coords(half, radius, steps):
    """Grid positions along one axis of a face: the flat part plus `steps` rows in each half bevel."""
    inner = half - radius
    if radius <= 0.0:
        return [-half, half]
    ring = [inner + radius * math.tan(math.radians(45.0 * i / steps)) for i in range(steps + 1)]
    return [-c for c in reversed(ring)] + ring


def rounded_box(sx, sy, sz, radius, steps=3, uv_scale=100.0):
    """A box of full size (sx, sy, sz) centred on the origin whose edges and corners are rounded
    with `radius` (a cube-sphere per face: each face carries half of every bevel)."""
    hx, hy, hz = sx / 2.0, sy / 2.0, sz / 2.0
    radius = min(radius, hx, hy, hz)
    inner = (hx - radius, hy - radius, hz - radius)
    half = (hx, hy, hz)
    mesh = MeshData()
    # (normal axis, sign, u axis, v axis)
    faces = [(0, 1, 1, 2), (0, -1, 2, 1), (1, 1, 2, 0), (1, -1, 0, 2), (2, 1, 0, 1), (2, -1, 1, 0)]
    for axis, sign, ua, va in faces:
        us = _axis_coords(half[ua], radius, steps)
        vs = _axis_coords(half[va], radius, steps)
        base = len(mesh.vertices)
        for v in vs:
            for u in us:
                p = [0.0, 0.0, 0.0]
                p[axis] = sign * half[axis]
                p[ua] = u
                p[va] = v
                clamped = [max(-inner[i], min(inner[i], p[i])) for i in range(3)]
                d = [p[i] - clamped[i] for i in range(3)]
                n = _normalize(d) if any(abs(c) > 1e-9 for c in d) else tuple(float(sign if i == axis else 0) for i in range(3))
                pos = tuple(clamped[i] + n[i] * radius for i in range(3)) if radius > 0 else tuple(p)
                mesh.vertices.append(pos)
                mesh.normals.append(n)
                mesh.uvs.append((pos[ua] / uv_scale, pos[va] / uv_scale))
        cols = len(us)
        for j in range(len(vs) - 1):
            for i in range(cols - 1):
                a = base + j * cols + i
                b = a + 1
                c = a + cols + 1
                d = a + cols
                mesh.triangles.append((a, b, c))
                mesh.triangles.append((a, c, d))
    _orient_outward(mesh)
    return mesh


def lathe(profile, segments=64, uv_scale=100.0):
    """Revolves a profile [(radius, z, nr, nz), ...] (bottom to top) around Z."""
    mesh = MeshData()
    for s in range(segments + 1):
        a = 2.0 * math.pi * s / segments
        ca, sa = math.cos(a), math.sin(a)
        for k, (r, z, nr, nz) in enumerate(profile):
            mesh.vertices.append((r * ca, r * sa, z))
            mesh.normals.append(_normalize((nr * ca, nr * sa, nz)))
            mesh.uvs.append((s / segments, z / uv_scale))
    rows = len(profile)
    for s in range(segments):
        for k in range(rows - 1):
            a = s * rows + k
            b = (s + 1) * rows + k
            mesh.triangles.append((a, b, b + 1))
            mesh.triangles.append((a, b + 1, a + 1))
    _orient_outward(mesh)
    return mesh


def _arc(cx, cz, radius, start_deg, end_deg, steps):
    """Points of a rounded profile corner: (r, z, nr, nz)."""
    out = []
    for i in range(steps + 1):
        t = math.radians(start_deg + (end_deg - start_deg) * i / steps)
        nr, nz = math.cos(t), math.sin(t)
        out.append((cx + radius * nr, cz + radius * nz, nr, nz))
    return out


def rounded_cylinder(radius, height, edge, segments=72, steps=5):
    """A solid cylinder standing on z=0 with rounded top and bottom edges."""
    profile = [(0.0, 0.0, 0.0, -1.0)]
    profile += _arc(radius - edge, edge, edge, -90.0, 0.0, steps)
    profile += _arc(radius - edge, height - edge, edge, 0.0, 90.0, steps)
    profile += [(0.0, height, 0.0, 1.0)]
    return lathe(profile, segments)


def vessel(radius, height, wall, edge, segments=72, steps=5):
    """An open cylindrical vessel: outer wall, rounded lip, inner wall and floor."""
    inner = radius - wall
    profile = [(0.0, 0.0, 0.0, -1.0)]
    profile += _arc(radius - edge, edge, edge, -90.0, 0.0, steps)
    profile += _arc(radius - wall / 2.0, height - wall / 2.0, wall / 2.0, 0.0, 180.0, steps * 2)
    profile += [(inner, wall * 1.5, -1.0, 0.0), (0.0, wall * 1.5, 0.0, 1.0)]
    return lathe(profile, segments)


def ring(outer, inner, thickness, segments=96):
    """A flat ring lying on z=0 (a mark inlaid in a surface)."""
    profile = [(inner, 0.0, 0.0, -1.0), (outer, 0.0, 0.0, -1.0), (outer, 0.0, 1.0, 0.0), (outer, thickness, 1.0, 0.0),
               (outer, thickness, 0.0, 1.0), (inner, thickness, 0.0, 1.0), (inner, thickness, -1.0, 0.0), (inner, 0.0, -1.0, 0.0)]
    mesh = MeshData()
    for k in range(0, len(profile), 2):
        mesh.add(lathe(profile[k:k + 2], segments))
    return mesh


def sphere(radius, rings=48, segments=96):
    profile = []
    for i in range(rings + 1):
        t = math.radians(-90.0 + 180.0 * i / rings)
        profile.append((radius * math.cos(t), radius + radius * math.sin(t), math.cos(t), math.sin(t)))
    return lathe(profile, segments)


def plane(sx, sy, uv_scale=100.0):
    """A quad facing +Z, centred on the origin."""
    mesh = MeshData()
    hx, hy = sx / 2.0, sy / 2.0
    mesh.vertices = [(-hx, -hy, 0.0), (hx, -hy, 0.0), (hx, hy, 0.0), (-hx, hy, 0.0)]
    mesh.normals = [(0.0, 0.0, 1.0)] * 4
    mesh.uvs = [(v[0] / uv_scale, v[1] / uv_scale) for v in mesh.vertices]
    mesh.triangles = [(0, 1, 2), (0, 2, 3)]
    _orient_outward(mesh)
    return mesh


# Every triangle is wound so it faces the way its vertex normals point. Unreal's DynamicMesh
# (left-handed) shows a triangle from the side opposite to cross(b - a, c - a), hence the flip.
FLIP_WINDING = True


def _orient_outward(mesh):
    fixed = []
    for a, b, c in mesh.triangles:
        pa, pb, pc = mesh.vertices[a], mesh.vertices[b], mesh.vertices[c]
        face = _cross((pb[0] - pa[0], pb[1] - pa[1], pb[2] - pa[2]), (pc[0] - pa[0], pc[1] - pa[1], pc[2] - pa[2]))
        n = mesh.normals[a]
        n = (n[0] + mesh.normals[b][0] + mesh.normals[c][0], n[1] + mesh.normals[b][1] + mesh.normals[c][1], n[2] + mesh.normals[b][2] + mesh.normals[c][2])
        dot = face[0] * n[0] + face[1] * n[1] + face[2] * n[2]
        if abs(face[0]) + abs(face[1]) + abs(face[2]) < 1e-12:
            continue  # degenerate (a lathe pole)
        outward = dot >= 0.0
        if outward != (not FLIP_WINDING):
            fixed.append((a, c, b))
        else:
            fixed.append((a, b, c))
    mesh.triangles = fixed
