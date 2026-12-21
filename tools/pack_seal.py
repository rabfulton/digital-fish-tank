"""Pack the harbour seal (default) or green turtle (--turtle) rest skin. Requires Pillow and NumPy."""
import argparse
import io
import json
import math
from collections import defaultdict
from pathlib import Path
import struct

import numpy as np
from PIL import Image

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--turtle", action="store_true")
parser.add_argument("--voyage", action="store_true", help="pack the textured Open Voyage turtle")
parser.add_argument("--4k", action="store_true", dest="full_size")
options = parser.parse_args()
turtle = options.turtle or options.voyage
species = "green_turtle" if turtle else "harbour_seal"
source = Path("research/creatures") / species / "v001/export/rest.glb"
with source.open("rb") as f:
    magic, version, _, size, kind = struct.unpack("<4sIII4s", f.read(20))
    assert (magic, version, kind) == (b"glTF", 2, b"JSON")
    doc = json.loads(f.read(size))
    size, kind = struct.unpack("<I4s", f.read(8))
    assert kind == b"BIN\0"
    blob = f.read(size)


def view(i):
    v = doc["bufferViews"][i]
    start = v.get("byteOffset", 0)
    return blob[start:start + v["byteLength"]]


def read(i, fmt):
    a = doc["accessors"][i]
    assert not a.get("byteOffset") and "byteStride" not in doc["bufferViews"][a["bufferView"]]
    values = list(struct.iter_unpack("<" + fmt, view(a["bufferView"])))
    assert len(values) == a["count"]
    return values


skin = doc["skins"][0]
names = [doc["nodes"][n]["name"] for n in skin["joints"]]
if turtle:
    expected = ["root", "shell", "neck", "head", "rudder.L", "rudder.R",
                "shoulder.L", "paddle.L", "tip.L", "shoulder.R", "paddle.R", "tip.R"]
else:
    expected = ["root", "chest", "fore.L", "fore_tip.L", "fore.R", "fore_tip.R",
                "neck", "head", "spine01", "spine02", "spine03", "spine04", "hips",
                "hind.L", "hind_tip.L", "hind.R", "hind_tip.R"]
assert names == expected
prim = doc["meshes"][0]["primitives"][0]
attr = prim["attributes"]
tex = doc["materials"][prim["material"]]["pbrMetallicRoughness"]["baseColorTexture"]["index"]
image = doc["images"][doc["textures"][tex]["source"]]
coat = Image.open(io.BytesIO(view(image["bufferView"]))).convert("RGB" if turtle else "L")
if turtle and not options.voyage:
    # Filter subpixel scales and shell markings before baking them onto the mesh.
    coat = coat.resize((512, 512), Image.Resampling.BOX)
points = read(attr["POSITION"], "3f")
uv = read(attr["TEXCOORD_0"], "2f")
joints = read(attr["JOINTS_0"], "4B")
weights = read(attr["WEIGHTS_0"], "4f")
indices = read(prim["indices"], "H")
# The source reverses part of the skull and neck. Walk across UV seams
# by position to orient each connected surface, then rebuild smooth normals.
tri = np.array(indices).reshape(-1, 3)
xyz = np.array(points)
if turtle:
    from pack_voyage_creature import pack, repair_turtle, round_plastron
    xyz, uv, tri, joints, weights = repair_turtle(xyz, uv, tri, joints, weights)
    xyz, uv, tri, joints, weights = round_plastron(xyz, uv, tri, joints, weights)
_, weld = np.unique(xyz, axis=0, return_inverse=True)
edges = defaultdict(list)
for i, (a, b, c) in enumerate(weld[tri]):
    for u, v in ((a, b), (b, c), (c, a)):
        edges[min(u, v), max(u, v)].append((i, u < v))
adj = defaultdict(list)
for pair in edges.values():
    if len(pair) != 2:
        continue
    (a, u), (b, v) = pair
    adj[a].append((b, u == v))
    adj[b].append((a, u == v))
seen = set()
for start in range(len(tri)):
    if start in seen:
        continue
    component = [start]
    seen.add(start)
    reverse = {start: False}
    for i in component:
        for j, flip in adj[i]:
            if j not in seen:
                reverse[j] = reverse[i] ^ flip
                component.append(j)
                seen.add(j)
            elif options.voyage:
                assert reverse[j] == (reverse[i] ^ flip), "inconsistent turtle seam winding"
    flipped = [i for i in component if reverse[i]]
    tri[flipped] = tri[flipped, ::-1]
    if np.linalg.det(xyz[tri[component]]).sum() < 0:
        tri[component] = tri[component, ::-1]
a, b, c = xyz[tri].transpose(1, 0, 2)
sums = np.zeros_like(xyz)
np.add.at(sums, weld[tri], np.cross(b-a, c-a)[:, None])
normals = (sums / np.maximum(1e-12, np.linalg.norm(sums, axis=1, keepdims=True)))[weld].tolist()

if options.voyage:
    assert all(len(pair) == 2 for pair in edges.values()), "open or non-manifold turtle seam"

    def texture(info):
        image = doc["images"][doc["textures"][info["index"]]["source"]]
        return Image.open(io.BytesIO(view(image["bufferView"]))).convert("RGB")

    material = doc["materials"][prim["material"]]
    pack(xyz, normals, uv, tri, joints, weights, read(skin["inverseBindMatrices"], "16f"), coat,
         texture(material["normalTexture"]), texture(material["pbrMetallicRoughness"]["metallicRoughnessTexture"]),
         4096 if options.full_size else 2048)
    raise SystemExit

if turtle:
    points = xyz.tolist()
    uv = uv.tolist()
    joints = joints.tolist()
    weights = weights.tolist()

# Several overlapping faces below the seal’s chin have inconsistent winding.
# Light both sides with the same outward normal.
for i, (x, y, z) in enumerate(points):
    if not turtle and .34 < x < .395 and y < .041:
        chin = np.array([x-.345, y-.078, z])
        normals[i] = chin / np.linalg.norm(chin)

# Long edges on the back miss most coat markings. Bisect them in bind
# space and interpolate the skin influences before sampling the texture.
splits = {}
indices = []


def midpoint(i, j):
    edge = min(i, j), max(i, j)
    if edge not in splits:
        splits[edge] = len(points)
        for values in (points, normals, uv):
            values.append(tuple((a+b)/2 for a, b in zip(values[i], values[j])))
        blend = defaultdict(float)
        for k in (i, j):
            for bone, w in zip(joints[k], weights[k]):
                blend[bone] += w
        top = sorted(blend, key=blend.get, reverse=True)[:4]
        total = sum(blend[k] for k in top)
        joints.append(top + [0]*(4-len(top)))
        weights.append([blend[k]/total for k in top] + [0.]*(4-len(top)))
    return splits[edge]


def split(i, j, k):
    d, a, b, c = max((math.dist(points[a], points[b]), a, b, c)
                     for a, b, c in ((i, j, k), (j, k, i), (k, i, j)))
    if d < .016:
        indices.extend((i, j, k))
        return
    m = midpoint(a, b)
    split(a, m, c)
    split(m, b, c)


for face in tri.tolist():
    split(*face)
assert len(points) < 65536 and len(indices) % 3 == 0
out = "data/turtle.mesh" if turtle else "data/seal.mesh"
vertex = struct.Struct("<3h3b3B4B4B" if turtle else "<3h3bB4B4B")
with Path(out).open("wb") as f:
    f.write(struct.pack("<4sII", b"TUR1" if turtle else b"SEL1", len(points), len(indices)))
    for m in read(skin["inverseBindMatrices"], "16f"):
        # The inverse binds are rigid transforms. Recover each pivot in mesh space.
        pivot = [-sum(m[4*j+k] * m[12+k] for k in range(3)) for j in range(3)]
        f.write(struct.pack("<3f", *pivot))
    for p, n, (u, v), j, w in zip(points, normals, uv, joints, weights, strict=True):
        color = coat.getpixel((int(u * coat.width) % coat.width, int(v * coat.height) % coat.height))
        # Quantize cumulative weights so each vertex sums to exactly 255.
        edges = [round(255 * sum(w[:i])) for i in range(5)]
        assert edges[-1] == 255
        f.write(vertex.pack(*(round(x*32767) for x in p), *(round(x*127) for x in n),
                            *(color if turtle else (color,)), *j, *(b-a for a, b in zip(edges, edges[1:]))))
    for i in indices:
        f.write(struct.pack("<H", i))
