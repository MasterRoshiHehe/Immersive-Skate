"""Adds ramps from .glb files to the park editor: an add-on model for the game and a row with its collision in ramp_models.bin.

    python -I tools/ramps/add_glb_ramps.py --glb DIR --bin ramp_models.bin --donor-zdr F --donor-virtual N --donor-typ F
        --out DIR [--only kicker,...]

Written for the "Skate Park" pack by vinish.dev (https://vinish.dev/free-3d-models/, CC BY 4.0: keep the credit line,
CREDITS.txt and LICENSE.txt with anything made from it, and say that the models were changed). What is changed: metres,
Y up -> Z up, the origin moved to the middle of the footprint, all of it the game's own plywood (PLYWOOD), the entry
smoothed (PIECES; the
pack's textures are left out: the game keeps textures in global stores).

The game model is written as prepare-park-pieces.py's add-on route does (VISE's stream_prop on the stock camera prop):
<name>.zdr + <name>.ztyp for mods\\stream\\addon, without a GTA bound, so on foot she walks through it; Skate collides
with the row's triangles. --bin is read, never changed: the new one is written to --out. The donor files are the
user's own game data (vicerpf cat): never commit or share them or what is made from them.
"""
import argparse
import importlib.util
import json
import math
import os
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
SK3 = os.path.join(HERE, '..', 'skate3')
sys.path[:0] = [os.path.join(SK3, 'vise_stream_prop'), SK3]
spec = importlib.util.spec_from_file_location('ppp', os.path.join(SK3, 'prepare-park-pieces.py'))
ppp = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ppp)
import drawable_write  # noqa: E402
import map_types  # noqa: E402
import stream_prop as sp  # noqa: E402
import zdr  # noqa: E402
from mesh import Mesh  # noqa: E402

# id, shown name, file, kind (0 ramp, 1 ledge, 2 rail), the way it is ridden in game axes (axis, sign), profile: the riding
# surface from the front edge (low y) up, (metres in, height), of the model itself, and how many of these points in from the
# front the entry is smoothed. The pack's ramps start with an upright edge of 3-5 cm, as high as a wheel, then a flat piece:
# the board lost speed at it. Skate gets one plain wedge along that line, not the model's planks and bolts.
PIECES = [
    ('kicker', 'Kicker ramp', 'skate-kicker-ramp.glb', 0, (1, 1), (
        [(0.32, .03), (.416, .032), (.511, .037), (.606, .046), (.701, .058), (.796, .074), (.89, .093), (.982, .116), (1.075, .142),
         (1.166, .171), (1.255, .204), (1.344, .24), (1.431, .279), (1.517, .322), (1.601, .368), (1.684, .416), (1.764, .468),
         (1.843, .523), (1.919, .58), (1.999, .58)], 11)),
]
# The looks: the game's own plywood sheet, from its plywood stack (prop_am_plywood_stack_01a in am_construction.rpf). Its
# picture has the face in v 0 - 0.8 and the glued layers of the edge below. Before (ramp-test-1) each part was one spot of the
# donor's 5 x 5 colour chart: a spot gives the game nothing to choose a picture size by, and the chart's small sizes are grey.
# slot -> (check value, key); the tint table goes with the colour the stack's own corners have.
PLYWOOD = {0xC8E8C282: (0x27620640, 0x40E0665F11E75A46), 0xC6F46E79: (0x8CA7CC92, 0xFEDD070D990A4D12),
           0x1E77BF4C: (0x46D71847, 0x984614F3CA6C6FD5), 0x2C8D7182: (0x61410642, 0xBB21E86E00B05DE6)}
CORNER = bytes((0xFF, 0xFF, 0x05, 0xFF))  # the third is the row of the tint table
SHEET, FACE, EDGE = 2.4, (.02, .78), (.83, .97)  # metres along the picture; v of the face and of the edge
ENTRY = .05  # slope at the front edge; the wedge goes on that way under the ground for FOOT metres, so uneven ground leaves no step
FOOT = .5
CATEGORY = ('ramps', 'Ramps')  # the palette's own, empty until now
TYPES = {5121: 'B', 5123: 'H', 5125: 'I', 5126: 'f'}
WIDE = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}


def read_glb(path):
    """[(material name, positions, normals, triangles)] of a .glb without node transforms, in its own axes (Y up)."""
    b = open(path, 'rb').read()
    if b[:4] != b'glTF':
        raise SystemExit(f'{path}: not a .glb')
    n = struct.unpack_from('<I', b, 12)[0]
    j, body = json.loads(b[20:20 + n]), b[28 + n:]
    if any(set(x) & {'matrix', 'rotation', 'translation', 'scale', 'skin'} for x in j['nodes']):
        raise SystemExit(f'{path}: a node is moved: not handled')

    def acc(i):
        a = j['accessors'][i]
        v = j['bufferViews'][a['bufferView']]
        t = '<' + str(WIDE[a['type']]) + TYPES[a['componentType']]
        step = v.get('byteStride') or struct.calcsize(t)
        at = v.get('byteOffset', 0) + a.get('byteOffset', 0)
        return [struct.unpack_from(t, body, at + k * step) for k in range(a['count'])]

    out = []
    for m in j['meshes']:
        for p in m['primitives']:
            if p.get('mode', 4) != 4:
                raise SystemExit(f'{path}: a part is not made of triangles')
            idx = [x[0] for x in acc(p['indices'])]
            out.append((j['materials'][p['material']]['name'], acc(p['attributes']['POSITION']), acc(p['attributes']['NORMAL']),
                        [tuple(idx[k:k + 3]) for k in range(0, len(idx), 3)]))
    return out


def riding_line(profile, smooth):
    """The height at any distance in: smooth from nothing at the front edge to point `smooth` of the model's own line."""
    x1, z1 = profile[smooth]
    m1 = (profile[smooth + 1][1] - profile[smooth - 1][1]) / (profile[smooth + 1][0] - profile[smooth - 1][0])

    def model(x):
        for (a, u), (b, v) in zip(profile, profile[1:]):
            if x <= b:
                return u + (v - u) * max(0.0, x - a) / (b - a)
        return profile[-1][1]

    def line(x):
        if x >= x1:
            return model(x)
        if x <= 0:
            return ENTRY * x
        t = x / x1
        return (t ** 3 - 2 * t * t + t) * x1 * ENTRY + (3 * t * t - 2 * t ** 3) * z1 + (t ** 3 - t * t) * x1 * m1
    return line, model


def wedge(line, profile, lo, hi):
    """What Skate rides on: the line as wide as the ramp, closed at the sides and the back, all faces outward."""
    xs = [-FOOT] + [k * .06 for k in range(int(profile[-1][0] / .06)) if k * .06 < profile[11][0] - .03]
    xs += [x for x, _ in profile[11:-1]] + [hi[1] - lo[1]]
    a, b, low = lo[0], hi[0], ENTRY * -FOOT - .01
    out = []

    def quad(p, q, r, s):
        out.extend([[p, q, r], [p, r, s]])
    for u, v in zip(xs, xs[1:]):
        y, w, h, k = u + lo[1], v + lo[1], line(u), line(v)
        quad((a, y, h), (b, y, h), (b, w, k), (a, w, k))
        quad((b, y, low), (b, w, low), (b, w, k), (b, y, h))
        quad((a, w, low), (a, y, low), (a, y, h), (a, w, k))
    y, h = xs[-1] + lo[1], line(xs[-1])
    quad((b, y, low), (a, y, low), (a, y, h), (b, y, h))
    return out


def look(z, body):
    """The written drawable with its shader `body` drawing PLYWOOD."""
    size = struct.unpack_from('<I', z, 8)[0] & 0x7FFFFFF0
    r = zdr.Resource(z[16:], size)
    recs = drawable_write.texture_records(r, r.sp(r.sp(zdr.Drawable(r).group + 16) + body * 8))
    for slot, (check, key) in PLYWOOD.items():
        t = recs[slot]
        if t is None or zdr.u32(r.sys, t - 16) != 6:
            raise SystemExit(f'the donor shader has no texture slot {slot:08X}')
        struct.pack_into('<I', r.sys, t - 8, check)
        struct.pack_into('<Q', r.sys, t + 8, key)
    return bytes(z[:16]) + bytes(r.sys) + bytes(r.gfx)


def measures(z, body, mesh):
    """The written drawable with what it says about its geometries set to `mesh` where shader `body` draws it. The table at
    +0xB0 has, per geometry, how much surface one whole picture covers (square metres, one number per set of texture
    coordinates) and its box (corner, corner, three axes). The game picks the size of the pictures it loads by them; the
    donor is a camera of 8 cm, so with its numbers the ramp got the plywood's smallest picture, one flat grey-brown."""
    size = struct.unpack_from('<I', z, 8)[0] & 0x7FFFFFF0
    r = zdr.Resource(z[16:], size)
    table = r.sp(0xB0)
    cover, boxes_of, boxes = (r.sp(table + 16 * k) for k in (0, 3, 4))
    shares = []
    for t in mesh.tris:
        (p, q, s), (a, b, c) = ([w[i] for i in t] for w in (mesh.pos, mesh.uv))
        e, f = ([v[k] - p[k] for k in range(3)] for v in (q, s))
        area = math.hypot(e[1] * f[2] - e[2] * f[1], e[2] * f[0] - e[0] * f[2], e[0] * f[1] - e[1] * f[0])
        flat = abs((b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]))
        if flat > 1e-9:
            shares.append((area / flat, area))
    shares.sort()
    left = .9 * sum(a for _, a in shares)  # as the game's own models: nearly the most stretched part counts
    for one, area in shares:
        left -= area
        if left <= 0:
            break
    lo, hi = mesh.bounds()
    at = 0
    for lod in zdr.Drawable(r).lods:
        for model in lod or []:
            for shader in model.shaders:
                first, end = struct.unpack_from('<2H', r.sys, boxes_of + 4 * at)
                if shader == body:
                    if end != first + 1:
                        raise SystemExit('the donor geometry has more than one box')
                    struct.pack_into('<f', r.sys, cover + 16 * at, one)
                    struct.pack_into('<20f', r.sys, boxes + 80 * first, *lo, 0, *hi, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0)
                at += 1
    if at * 4 != struct.unpack_from('<H', r.sys, table + 8)[0]:
        raise SystemExit('the table at +0xB0 does not fit the geometries')
    return bytes(z[:16]) + bytes(r.sys) + bytes(r.gfx)


def sheet_uv(p, n, m, model, lo, hi):
    """Where a corner lies on the plywood: planks cut from sheets, their sides show the layers."""
    along, side, up = p[1] - lo[1], (p[0] - lo[0]) / (hi[0] - lo[0]), p[2] / (hi[0] - lo[0])
    if m == 'Ramp_Surface' and max(abs(n[0]), abs(n[1]) if abs(n[2]) < .3 else 0) > .8:
        k = min(1.0, max(0.0, (model(along) - p[2]) / .03))
        return ((along if abs(n[0]) > .8 else p[0]) / SHEET, EDGE[0] + (EDGE[1] - EDGE[0]) * k)
    if abs(n[1]) > .8:
        return ((p[0] - lo[0]) / SHEET, FACE[0] + (FACE[1] - FACE[0]) * up)
    return (along / SHEET, FACE[0] + (FACE[1] - FACE[0]) * (up if abs(n[0]) > .8 else side))


class Bin:
    """ramp_models.bin (layout: gen_skate_ramp_models.py, src/skate_data.cpp), kept byte for byte where nothing is added."""

    def __init__(self, data):
        self.head = data[:32]
        magic, ver, hs, self.img, self.time, n, size, crc, _ = struct.unpack('<4sHHIIIIII', self.head)
        self.p, self.at = data[32:], 0
        if (magic, hs, size, crc) != (b'SKRM', 32, len(self.p), zlib.crc32(self.p)):
            raise SystemExit('not a whole ramp_models.bin')
        self.ver = ver
        self.cats = [(self.str(), self.str()) for _ in range(self.get('<I'))]
        nt = self.get('<I')
        self.tris = self.take(nt * 36)
        self.rows = [self.row() for _ in range(n)]
        self.rails = self.p[self.at:]  # none, or u32 count + records

    def take(self, n):
        self.at += n
        return self.p[self.at - n:self.at]

    def get(self, f):
        return struct.unpack(f, self.take(struct.calcsize(f)))[0]

    def str(self):
        return self.take(self.get('<H')).decode()

    def row(self):
        return [self.str() for _ in range(4)] + list(struct.unpack('<QBBBb12fIIBf', self.take(12 + 48 + 8 + 5)))

    def add(self, row, tris):
        if row[0] in [r[0] for r in self.rows]:
            raise SystemExit(f'{row[0]} is in the file already')
        row[-4], row[-3] = len(self.tris) // 36, len(tris)
        self.tris += b''.join(struct.pack('<9f', *(c for v in t for c in v)) for t in tris)
        self.rows.append(row)

    def write(self):
        s = lambda t: struct.pack('<H', len(t.encode())) + t.encode()
        p = struct.pack('<I', len(self.cats)) + b''.join(s(a) + s(b) for a, b in self.cats)
        p += struct.pack('<I', len(self.tris) // 36) + self.tris
        p += b''.join(b''.join(map(s, r[:4])) + struct.pack('<QBBBb12fIIBf', *r[4:]) for r in self.rows) + self.rails
        return struct.pack('<4sHHIIIIII', b'SKRM', self.ver, 32, self.img, self.time, len(self.rows), len(p), zlib.crc32(p), 0) + p


def convert(piece, a, donor, typ):
    pid, shown, file, kind, (axis, sign), (profile, smooth) = piece
    parts = read_glb(os.path.join(a.glb, file))
    parts = [(m, [ppp.to_gta(p) for p in P], [ppp.to_gta(x) for x in N], T) for m, P, N, T in parts]
    every = [p for _, P, _, _ in parts for p in P]
    lo, hi = ([f(p[k] for p in every) for k in range(3)] for f in (min, max))
    off = ((lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, 0.0)
    mv = lambda v: tuple(round(v[k] - off[k], 4) + 0.0 for k in range(3))
    lo, hi = mv(lo), mv(hi)

    line, model = riding_line(profile, smooth)

    def thin(v):  # the model's heights go down with the line; what lies on the entry plate stays on it
        x = v[1] - lo[1]
        k = max(0.0, line(x)) / model(x)
        return (v[0], v[1], round(v[2] * k, 4) + 0.0)

    mesh, tris = Mesh(), wedge(line, profile, lo, hi)
    for m, P, N, T in parts:
        ids = [mesh.vert(thin(mv(p)), n, sheet_uv(mv(p), n, m, model, lo, hi)) for p, n in zip(P, N)]
        for t in T:
            q = [thin(mv(P[i])) for i in t]
            e, f = ([q[k][i] - q[0][i] for i in range(3)] for k in (1, 2))
            if math.hypot(e[1] * f[2] - e[2] * f[1], e[2] * f[0] - e[0] * f[2], e[0] * f[1] - e[1] * f[0]) < 1e-7:
                continue  # no area
            mesh.tris.append(tuple(ids[i] for i in t))
    name = 'vise_s3_vinish_' + pid
    dr, virt = donor
    body = sp.body_shader(dr, virt)
    written = drawable_write.vertex_buffer
    drawable_write.vertex_buffer = lambda b, slots, me, colours: written(b, slots, me, {**colours, 24: CORNER})
    z = drawable_write.transplant(dr, virt | 0xB, (len(dr) - virt) | 0x1, [[(body, mesh)]], body, [30.0, 60.0, 120.0, 9998.0])
    z = ppp.strip_bound(measures(look(z, body), body, mesh))
    drawable_write.vertex_buffer = written
    d = os.path.join(a.out, 'addon')
    os.makedirs(d, exist_ok=True)
    open(os.path.join(d, name + '.zdr'), 'wb').write(z)
    open(os.path.join(d, name + '.ztyp'), 'wb').write(ppp.archetype(typ, name, lo, hi))
    print(f'{name}: {len(mesh.pos)} vertices, {len(tris)} triangles, box {lo} {hi}, .zdr {len(z)} bytes')
    return ['s3_vinish_' + pid, shown, 'ramps', name, map_types.mm3_64(name), kind, a.material, axis, sign,
            *lo, *hi, *lo, *hi, 0, 0, None, 0.0], tris


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for x in ('glb', 'bin', 'donor-zdr', 'donor-typ', 'out'):
        ap.add_argument('--' + x, required=True)
    ap.add_argument('--donor-virtual', type=int, required=True, help='its "virtual" size in `vicerpf ls -l --json`')
    ap.add_argument('--material', type=int, default=1, help='the collision material of the rows')
    ap.add_argument('--only', default='')
    a = ap.parse_args()
    b = Bin(open(a.bin, 'rb').read())
    if b.write() != open(a.bin, 'rb').read():
        raise SystemExit('ramp_models.bin does not come back the same: another layout')
    if CATEGORY not in b.cats:
        b.cats.append(CATEGORY)
    donor = (open(a.donor_zdr, 'rb').read(), a.donor_virtual)
    typ = open(a.donor_typ, 'rb').read()
    only = set(filter(None, a.only.split(',')))
    for p in PIECES:
        if not only or p[0] in only:
            row, tris = convert(p, a, donor, typ)
            row[-2] = b.cats.index(CATEGORY)
            b.add(row, tris)
    open(os.path.join(a.out, 'ramp_models.bin'), 'wb').write(b.write())


if __name__ == '__main__':
    main()
