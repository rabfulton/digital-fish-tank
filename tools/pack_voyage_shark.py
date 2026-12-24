"""Pack the rigged Blacktip Reef Shark (v001) into data/voyage_shark.vmesh.

Uses the same VMSH v1 binary layout as data/voyage_turtle.vmesh (11 joints).
Requires Pillow and NumPy.
"""
import argparse
from collections import defaultdict
import io
import json
from pathlib import Path
import struct

import numpy as np
from PIL import Image


def tangents(points, normals, uv, triangles):
    a, b, c = points[triangles].transpose(1, 0, 2)
    s, t, u = uv[triangles].transpose(1, 0, 2)
    x, y = t - s, u - s
    det = x[:, 0] * y[:, 1] - x[:, 1] * y[:, 0]
    scale = np.divide(1.0, det, out=np.zeros_like(det), where=np.abs(det) > 1e-12)

    def derivative(axis):
        out = np.zeros_like(points)
        d = (b - a) * y[:, axis, None] - (c - a) * x[:, axis, None]
        np.add.at(out, triangles, (d * scale[:, None])[:, None])
        return out

    tangent = derivative(1)
    tangent -= normals * (tangent * normals).sum(axis=1, keepdims=True)
    missing = np.linalg.norm(tangent, axis=1) < 1e-9
    if np.any(missing):
        n = normals[missing]
        tangent[missing] = np.cross(n, np.eye(3)[np.argmin(np.abs(n), axis=1)])
    tangent /= np.maximum(1e-12, np.linalg.norm(tangent, axis=1, keepdims=True))
    handed = (np.cross(normals, tangent) * -derivative(0)).sum(axis=1)
    return np.column_stack((tangent, np.where(handed < 0, -1.0, 1.0)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--2k", action="store_true", dest="two_k",
                        help="pack 2048 albedo / 1024 material (default 1024 / 512)")
    opts = parser.parse_args()
    size = 2048 if opts.two_k else 1024

    source = Path("research/creatures/reef_shark/v001/export/rest.glb")
    with source.open("rb") as f:
        magic, version, _, chunk_size, kind = struct.unpack("<4sIII4s", f.read(20))
        assert (magic, version, kind) == (b"glTF", 2, b"JSON")
        doc = json.loads(f.read(chunk_size))
        bin_size, kind = struct.unpack("<I4s", f.read(8))
        assert kind == b"BIN\0"
        blob = f.read(bin_size)

    def view(i):
        v = doc["bufferViews"][i]
        start = v.get("byteOffset", 0)
        return blob[start:start + v["byteLength"]]

    def read(i, fmt):
        a = doc["accessors"][i]
        assert not a.get("byteOffset") and "byteStride" not in doc["bufferViews"][a["bufferView"]]
        vals = list(struct.iter_unpack("<" + fmt, view(a["bufferView"])))
        assert len(vals) == a["count"]
        return vals

    skin = doc["skins"][0]
    names = [doc["nodes"][n]["name"] for n in skin["joints"]]
    expected = ["root", "chest", "head", "pec.L", "pec.R",
                "spine01", "spine02", "spine03", "spine04", "peduncle", "tail"]
    assert names == expected, f"Unexpected shark joints: {names}"

    prim = doc["meshes"][0]["primitives"][0]
    attr = prim["attributes"]
    points = np.array(read(attr["POSITION"], "3f"), dtype=np.float32)
    orig_normals = np.array(read(attr["NORMAL"], "3f"), dtype=np.float32)
    uv = np.array(read(attr["TEXCOORD_0"], "2f"), dtype=np.float32)
    joints = np.array(read(attr["JOINTS_0"], "4B"), dtype=np.uint8)
    weights = np.array(read(attr["WEIGHTS_0"], "4f"), dtype=np.float32)
    indices = np.array(read(prim["indices"], "H"), dtype=np.uint32).reshape(-1, 3)

    # The Blender-exported reef_shark GLB has verified outward vertex normals overall,
    # except ~92 scattered flipped triangles (on mouth lip, pectoral/pelvic roots, dorsal/tail)
    # and a few tiny crumpled spikes along the lower jaw crease.
    # 1) Fix every triangle whose geometric winding opposes the authored GLB vertex normals.
    a, b, c = points[indices].transpose(1, 0, 2)
    fn = np.cross(b - a, c - a)
    fn_len = np.linalg.norm(fn, axis=1, keepdims=True)
    fn_norm = fn / np.maximum(1e-12, fn_len)
    vn_avg = orig_normals[indices].mean(axis=1)
    vn_avg /= np.maximum(1e-12, np.linalg.norm(vn_avg, axis=1, keepdims=True))
    flip_mask = (fn_norm * vn_avg).sum(axis=1) < 0.0
    if np.any(flip_mask):
        indices[flip_mask] = indices[flip_mask, ::-1]
    print(f"Fixed {int(flip_mask.sum())} flipped shark triangles")

    # 2) Gently smooth crumpled jagged spikes along the lower-jaw / mouth crease (welded by 3D position
    #    so UV seams stay watertight), then recompute smooth normals on those smoothed mouth vertices.
    q = np.round(points * 10000).astype(np.int64)
    qmap = {}
    qidx = np.zeros(len(points), dtype=np.int32)
    for vi in range(len(points)):
        k = (int(q[vi, 0]), int(q[vi, 1]), int(q[vi, 2]))
        if k not in qmap:
            qmap[k] = len(qmap)
        qidx[vi] = qmap[k]
    n_unique = len(qmap)
    q_pos = np.zeros((n_unique, 3), dtype=np.float32)
    q_cnt = np.zeros(n_unique, dtype=np.int32)
    np.add.at(q_pos, qidx, points)
    np.add.at(q_cnt, qidx, 1)
    q_pos /= np.maximum(1, q_cnt[:, None])

    q_adj = [set() for _ in range(n_unique)]
    for tri in indices:
        qa, qb, qc = int(qidx[tri[0]]), int(qidx[tri[1]]), int(qidx[tri[2]])
        if qa != qb:
            q_adj[qa].add(qb); q_adj[qb].add(qa)
        if qb != qc:
            q_adj[qb].add(qc); q_adj[qc].add(qb)
        if qc != qa:
            q_adj[qc].add(qa); q_adj[qa].add(qc)

    mouth_vert = ((q_pos[:, 0] > 0.255) & (q_pos[:, 0] < 0.380) &
                  (q_pos[:, 1] > -0.056) & (q_pos[:, 1] < -0.014) &
                  (np.abs(q_pos[:, 2]) < 0.052))
    for _ in range(4):
        nxt = q_pos.copy()
        for u in np.where(mouth_vert)[0]:
            nbrs = list(q_adj[u])
            if not nbrs:
                continue
            avg = q_pos[nbrs].mean(axis=0)
            nxt[u] = q_pos[u] * 0.65 + avg * 0.35
        q_pos = nxt
    points = q_pos[qidx].copy()

    # Re-check winding after mouth smoothing and compute clean welded normals for the smoothed jaw.
    a, b, c = points[indices].transpose(1, 0, 2)
    fn = np.cross(b - a, c - a)
    fn_norm = fn / np.maximum(1e-12, np.linalg.norm(fn, axis=1, keepdims=True))
    vn_avg = orig_normals[indices].mean(axis=1)
    vn_avg /= np.maximum(1e-12, np.linalg.norm(vn_avg, axis=1, keepdims=True))
    flip2 = (fn_norm * vn_avg).sum(axis=1) < 0.0
    if np.any(flip2):
        indices[flip2] = indices[flip2, ::-1]
        a, b, c = points[indices].transpose(1, 0, 2)
        fn = np.cross(b - a, c - a)

    # 3) Catch any remaining inside-out triangles whose GLB vertex normals were ALSO inverted
    #    (such as single pinched triangles on the pectoral/pelvic fins) using exact ray-parity
    #    against the mesh along +fn: an outward triangle hits an EVEN number of triangles, while
    #    an inward triangle shoots straight through the interior and hits an ODD number.
    a, b, c = points[indices].transpose(1, 0, 2)
    e1, e2 = b - a, c - a
    fn = np.cross(e1, e2)
    fn_len = np.linalg.norm(fn, axis=1, keepdims=True)
    fn_norm = fn / np.maximum(1e-12, fn_len)
    fc = (a + b + c) / 3.0
    # Vectorized raycast only for candidate triangles near thin fins/mouth/eyes where pinches happen
    # OR where geometric normal disagrees with local welded neighbor normals!
    q_nrm = np.zeros((n_unique, 3), dtype=np.float64)
    for tri, fvec in zip(indices, fn):
        for vi in tri:
            q_nrm[qidx[vi]] += fvec
    q_nrm /= np.maximum(1e-12, np.linalg.norm(q_nrm, axis=1, keepdims=True))
    nb_avg = q_nrm[qidx[indices]].mean(axis=1)
    nb_avg /= np.maximum(1e-12, np.linalg.norm(nb_avg, axis=1, keepdims=True))
    suspect = ((fn_norm * nb_avg).sum(axis=1) < 0.65) & (fn_len[:, 0] > 1e-10)
    ray_flips = np.zeros(len(indices), dtype=bool)
    for fi in np.where(suspect)[0]:
        ro = fc[fi] + fn_norm[fi] * 2e-5
        rd = fn_norm[fi]
        h = np.cross(rd, e2)
        det = np.einsum("ij,ij->i", e1, h)
        valid = np.abs(det) > 1e-9
        inv_d = np.where(valid, 1.0 / np.where(valid, det, 1.0), 0.0)
        s = ro - a
        u = inv_d * np.einsum("ij,ij->i", s, h)
        valid &= (u >= 0.0) & (u <= 1.0)
        qv = np.cross(s, e1)
        v = inv_d * (qv @ rd)
        valid &= (v >= 0.0) & (u + v <= 1.0)
        t = inv_d * np.einsum("ij,ij->i", e2, qv)
        valid &= (t > 1e-5)
        valid[fi] = False
        if int(valid.sum()) % 2 == 1:
            ray_flips[fi] = True
    if np.any(ray_flips):
        indices[ray_flips] = indices[ray_flips, ::-1]
        a, b, c = points[indices].transpose(1, 0, 2)
        fn = np.cross(b - a, c - a)
    print(f"Ray-parity fixed {int(ray_flips.sum())} additional inverted triangles (suspect={int(suspect.sum())})")

    q_nrm = np.zeros((n_unique, 3), dtype=np.float64)
    for tri, fvec in zip(indices, fn):
        for vi in tri:
            q_nrm[qidx[vi]] += fvec
    q_nrm /= np.maximum(1e-12, np.linalg.norm(q_nrm, axis=1, keepdims=True))
    normals = (orig_normals / np.maximum(1e-12, np.linalg.norm(orig_normals, axis=1, keepdims=True))).astype(np.float32)
    # Use clean welded area-weighted normals across the smoothed mouth region AND any vertex
    # touching a flipped face so there are zero hard creases or inverted shading spots.
    touched = mouth_vert[qidx].copy()
    if np.any(flip_mask):
        touched[indices[flip_mask].ravel()] = True
    if np.any(ray_flips):
        touched[indices[ray_flips].ravel()] = True
    normals[touched] = q_nrm[qidx[touched]].astype(np.float32)
    tangent = tangents(points, normals, uv, indices).astype(np.float32)

    ibm = np.array(read(skin["inverseBindMatrices"], "16f"), dtype=np.float32).reshape(-1, 4, 4)
    pivots = np.linalg.inv(ibm)[:, 3, :3].astype(np.float32)
    assert np.isclose(np.ptp(points[:, 0]), 1.0, atol=1e-3) and len(pivots) == 11

    def texture(info):
        img = doc["images"][doc["textures"][info["index"]]["source"]]
        return Image.open(io.BytesIO(view(img["bufferView"]))).convert("RGB")

    mat = doc["materials"][prim["material"]]
    albedo = texture(mat["pbrMetallicRoughness"]["baseColorTexture"])
    normal = texture(mat["normalTexture"])
    orm = texture(mat["pbrMetallicRoughness"]["metallicRoughnessTexture"])

    # Clean material artifacts in the AI-generated GLB textures:
    # A) Zero erroneous metallic splotches everywhere outside the eye spheres.
    # B) Darken recessed mouth-slit interior texels so the jaw crease reads as a shadowed
    #    organic mouth instead of a bright white metallic gash.
    from PIL import ImageDraw, ImageFilter
    alb_s = albedo.resize((size, size), Image.Resampling.LANCZOS)
    nrm_s = normal.resize((size // 2, size // 2), Image.Resampling.LANCZOS)
    orm_s = orm.resize((size // 2, size // 2), Image.Resampling.LANCZOS)

    # Identify recessed mouth-slit triangles (inside jaw crease with upward/inward normal).
    slit_v = ((points[:, 0] > 0.262) & (points[:, 0] < 0.376) &
              (points[:, 1] > -0.054) & (points[:, 1] < -0.013) &
              (np.abs(points[:, 2]) < 0.044) &
              ((normals[:, 1] > 0.05) | (normals[:, 0] < -0.18)))
    slit_tris = slit_v[indices].sum(axis=1) >= 2
    slit_mask = Image.new("L", (size, size), 0)
    draw = ImageDraw.Draw(slit_mask)
    for tri in indices[slit_tris]:
        poly = [(float(uv[vi, 0] * size), float(uv[vi, 1] * size)) for vi in tri]
        draw.polygon(poly, fill=255)
    slit_mask = slit_mask.filter(ImageFilter.GaussianBlur(radius=max(2, size // 256)))
    sm = np.array(slit_mask, dtype=np.float32)[:, :, None] / 255.0
    alb_arr = np.array(alb_s, dtype=np.float32)
    dark_oral = np.array([34.0, 22.0, 22.0], dtype=np.float32)
    alb_arr = alb_arr * (1.0 - sm * 0.84) + dark_oral * (sm * 0.84)
    albedo = Image.fromarray(np.clip(alb_arr, 0, 255).astype(np.uint8), "RGB")

    # Strip metallic outside eyes (exact eye centers: (0.3254, -0.0041, +/-0.0400)) & raise mouth roughness.
    eye_v = np.linalg.norm(
        np.column_stack((points[:, 0] - 0.3254, points[:, 1] + 0.0041, np.abs(points[:, 2]) - 0.0400)),
        axis=1) < 0.016
    eye_tris = eye_v[indices].all(axis=1)
    ms = size // 2
    eye_mask = Image.new("L", (ms, ms), 0)
    edraw = ImageDraw.Draw(eye_mask)
    for tri in indices[eye_tris]:
        poly = [(float(uv[vi, 0] * ms), float(uv[vi, 1] * ms)) for vi in tri]
        edraw.polygon(poly, fill=255)
    em = np.array(eye_mask, dtype=np.float32) / 255.0
    sm_m = np.array(slit_mask.resize((ms, ms), Image.Resampling.BILINEAR), dtype=np.float32) / 255.0
    orm_arr = np.array(orm_s, dtype=np.float32)
    # Channel G = roughness, Channel B = metallic
    orm_arr[:, :, 1] = np.maximum(orm_arr[:, :, 1], sm_m * 230.0)
    orm_arr[:, :, 2] = orm_arr[:, :, 2] * em * 0.35
    orm = Image.fromarray(np.clip(orm_arr, 0, 255).astype(np.uint8), "RGB")
    normal = nrm_s

    attributes = np.column_stack((points, normals, tangent, uv)).astype("<f4")
    assert np.isfinite(attributes).all() and int(np.max(joints)) < len(pivots)
    w_sum = np.maximum(weights.sum(axis=1, keepdims=True), 1e-8)
    w_norm = weights / w_sum
    cum = np.cumsum(w_norm, axis=1)
    skin_w = np.diff(np.rint(255.0 * cum), prepend=0, axis=1).astype(np.uint8)
    assert np.all(skin_w.sum(axis=1) == 255)
    vertices = np.column_stack((attributes.view("u1"), joints, skin_w)).astype("u1")
    assert vertices.shape[1] == 56

    out_path = Path("data/voyage_shark.vmesh")
    with out_path.open("wb") as out:
        out.write(struct.pack("<4s5I", b"VMSH", 1, len(points), indices.size, len(pivots), size))
        out.write(pivots.astype("<f4").tobytes())
        out.write(vertices.tobytes())
        out.write(indices.astype("<u4").tobytes())
        for width, channels in [(size, (*albedo.split(), Image.new("L", albedo.size, 255))),
                                (size // 2, (*normal.split()[:2], *orm.split()[1:]))]:
            while width:
                channels = [ch.resize((width, width), Image.Resampling.BOX) for ch in channels]
                out.write(Image.merge("RGBA", channels).tobytes())
                width //= 2
    print(f"Wrote {out_path} ({out_path.stat().st_size / 1e6:.2f} MB): "
          f"{len(points)} verts, {len(indices)} tris, {len(pivots)} joints, tex={size}")


if __name__ == "__main__":
    main()
