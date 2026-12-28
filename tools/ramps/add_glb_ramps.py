"""Adds ramps from .glb files to the park editor: an add-on model for the game and a row with its collision in ramp_models.bin.

    python -I tools/ramps/add_glb_ramps.py --glb DIR --bin ramp_models.bin --donor-zdr F --donor-virtual N --donor-typ F
        --out DIR [--only kicker,...]

Written for the "Skate Park" pack by vinish.dev (https://vinish.dev/free-3d-models/, CC BY 4.0: keep the credit line,
CREDITS.txt and LICENSE.txt with anything made from it, and say that the models were changed). What is changed: metres,
Y up -> Z up, the origin moved to the middle of the footprint, each material one flat colour of the donor's chart, the entry
edge thinned out (PIECES; the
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
from mesh import Mesh  # noqa: E402

# id, shown name, file, kind (0 ramp, 1 ledge, 2 rail), the way it is ridden in game axes (axis, sign), toes: the ends a
# board rolls on at (-1 = low y, 1 = high y) and how many metres in they are thinned out to nothing. The pack's ramps
# start with an upright edge of 3-5 cm, as high as a wheel: a board would stop dead at it.
PIECES = [
    ('kicker', 'Kicker ramp', 'skate-kicker-ramp.glb', 0, (1, 1), ((-1,), 0.26)),
]
# material -> (column, row) of the donor's 5 x 5 colour chart (VISE docs/custom-props.md)
COLOUR = {'Ramp_Surface': (2, 0), 'Ply': (3, 0), 'Concrete': (0, 0), 'Concrete_Dark': (1, 1), 'Steel': (1, 2),
          'Steel_Dark': (0, 3), 'Skate_Black': (4, 1), 'Skate_Red': (4, 4), 'Skate_Blue': (2, 3), 'Skate_Green': (2, 1),
          'Skate_Orange': (3, 0), 'Skate_Purple': (3, 3), 'Rail_Yellow': (0, 4), 'Rail_Red': (4, 4)}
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
    pid, shown, file, kind, (axis, sign), (toes, reach) = piece
    parts = read_glb(os.path.join(a.glb, file))
    parts = [(m, [ppp.to_gta(p) for p in P], [ppp.to_gta(x) for x in N], T) for m, P, N, T in parts]
    every = [p for _, P, _, _ in parts for p in P]
    lo, hi = ([f(p[k] for p in every) for k in range(3)] for f in (min, max))
    off = ((lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, 0.0)
    mv = lambda v: tuple(round(v[k] - off[k], 4) + 0.0 for k in range(3))
    lo, hi = mv(lo), mv(hi)

    def thin(v):
        k = min([1.0] + [max(0.0, (v[1] - lo[1] if t < 0 else hi[1] - v[1]) / reach) for t in toes])
        return (v[0], v[1], round(v[2] * k, 4) + 0.0)

    mesh, tris = Mesh(), []
    for m, P, N, T in parts:
        c, r = COLOUR[m]
        uv = ((c + 0.5) / sp.PALETTE_SIDE, (r + 0.5) / sp.PALETTE_SIDE)
        ids = [mesh.vert(thin(mv(p)), n, uv) for p, n in zip(P, N)]
        for t in T:
            q = [thin(mv(P[i])) for i in t]
            e, f = ([q[k][i] - q[0][i] for i in range(3)] for k in (1, 2))
            if math.hypot(e[1] * f[2] - e[2] * f[1], e[2] * f[0] - e[0] * f[2], e[0] * f[1] - e[1] * f[0]) < 1e-7:
                continue  # no area
            mesh.tris.append(tuple(ids[i] for i in t))
            tris.append(q)
    name = 'vise_s3_vinish_' + pid
    dr, virt = donor
    body = sp.body_shader(dr, virt)
    z = drawable_write.transplant(dr, virt | 0xB, (len(dr) - virt) | 0x1, [[(body, mesh)]], body, [30.0, 60.0, 120.0, 9998.0])
    z = ppp.strip_bound(drawable_write.share_textures(z, sp.PALETTE_SHADER, body, [drawable_write.DIFFUSE_TEX, drawable_write.SPECULAR_TEX]))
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
