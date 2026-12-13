#!/usr/bin/env python3
"""Pack remeshed Meshy Whale Fall GLB assets into a compact binary bundle (data/whale_fall.mesh).

Binary format (all little-endian):
  Header (16 bytes):
    char[8]  magic       = "DFTMESH1"
    uint32   meshCount   = 7
    uint32   reserved    = 0

  Directory (meshCount * 64 bytes):
    char[24] name        (null-terminated ASCII)
    uint32   vertexCount
    uint32   indexCount  (uint16_t triangle indices)
    uint32   vertexOffset (byte offset from start of file)
    uint32   indexOffset  (byte offset from start of file)
    float[3] boundsMin   (AABB min for dequantizing int16 positions)
    float[3] boundsMax   (AABB max for dequantizing int16 positions)

  Vertex (12 bytes, 4-byte aligned):
    int16    px, py, pz  ([-32767, 32767] -> [boundsMin, boundsMax])
    uint8    ao          (precomputed geometric ambient occlusion [0..255] -> [0..1])
    uint8    stain       (sampled Meshy weathered bone luminance [0..255] -> [0..1])
    int8     nx, ny, nz  (unit vertex normal [-127, 127] -> [-1..1])
    uint8    pad         (0)

  Index:
    uint16   indices[indexCount]
"""
import io
import json
import os
import struct
import numpy as np
from PIL import Image

PIECES = [
    ("skull",     "research/whale_fall/remeshed/whale_skull.glb"),
    ("ribcage",   "research/whale_fall/remeshed/whale_ribcage.glb"),
    ("spine",     "research/whale_fall/remeshed/whale_spine.glb"),
    ("scapula",   "research/whale_fall/remeshed/whale_scapula.glb"),
    ("loose_rib", "research/whale_fall/remeshed/whale_loose_rib.glb"),
    ("flipper",   "research/whale_fall/remeshed/whale_flipper.glb"),
    ("vertebra",  "research/whale_fall/remeshed/whale_vertebra.glb"),
]

OUT_PATH = "data/whale_fall.mesh"


def load_glb(path):
    with open(path, "rb") as f:
        magic, ver, length = struct.unpack("<4sII", f.read(12))
        assert magic == b"glTF", f"Not a GLB: {path}"
        clen, ctype = struct.unpack("<I4s", f.read(8))
        gltf = json.loads(f.read(clen))
        blen, btype = struct.unpack("<I4s", f.read(8))
        bin_data = f.read(blen)

    def read_acc(idx):
        acc = gltf["accessors"][idx]
        bv = gltf["bufferViews"][acc["bufferView"]]
        off = bv.get("byteOffset", 0) + acc.get("byteOffset", 0)
        cnt = acc["count"]
        ct = {5126: np.float32, 5125: np.uint32, 5123: np.uint16, 5121: np.uint8}[acc["componentType"]]
        comp = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[acc["type"]]
        arr = np.frombuffer(bin_data, dtype=ct, count=cnt * comp, offset=off).copy()
        return arr.reshape(cnt, comp) if comp > 1 else arr

    # Extract baseColor texture if present
    base_img = None
    mats = gltf.get("materials", [])
    if mats:
        pbr = mats[0].get("pbrMetallicRoughness", {})
        bct = pbr.get("baseColorTexture")
        if bct is not None:
            tex = gltf["textures"][bct["index"]]
            img_info = gltf["images"][tex["source"]]
            bv = gltf["bufferViews"][img_info["bufferView"]]
            off = bv.get("byteOffset", 0)
            raw = bin_data[off : off + bv["byteLength"]]
            base_img = np.asarray(Image.open(io.BytesIO(raw)).convert("RGB"), dtype=np.float32) / 255.0

    all_v, all_n, all_uv, all_i = [], [], [], []
    v_base = 0
    for mesh in gltf.get("meshes", []):
        for prim in mesh.get("primitives", []):
            v = read_acc(prim["attributes"]["POSITION"]).astype(np.float32)
            n = read_acc(prim["attributes"]["NORMAL"]).astype(np.float32)
            uv = read_acc(prim["attributes"]["TEXCOORD_0"]).astype(np.float32) if "TEXCOORD_0" in prim["attributes"] else np.zeros((len(v), 2), np.float32)
            idx = read_acc(prim["indices"]).astype(np.uint32) + v_base
            all_v.append(v)
            all_n.append(n)
            all_uv.append(uv)
            all_i.append(idx)
            v_base += len(v)

    V = np.vstack(all_v)
    N = np.vstack(all_n)
    UV = np.vstack(all_uv)
    I = np.concatenate(all_i)
    assert len(V) <= 65535, f"{path} has {len(V)} verts > 65535"

    # Re-normalize vertex normals cleanly
    nlen = np.linalg.norm(N, axis=1, keepdims=True)
    N = np.where(nlen > 1e-6, N / np.maximum(nlen, 1e-6), np.array([0.0, 1.0, 0.0], np.float32))

    # Sample Meshy baked baseColor luminance for weathered bone staining
    if base_img is not None:
        th, tw, _ = base_img.shape
        u = np.mod(UV[:, 0], 1.0)
        v_coord = np.mod(UV[:, 1], 1.0)
        ix = np.clip((u * (tw - 1)).astype(np.int32), 0, tw - 1)
        iy = np.clip((v_coord * (th - 1)).astype(np.int32), 0, th - 1)
        rgb = base_img[iy, ix]
        lum = 0.299 * rgb[:, 0] + 0.587 * rgb[:, 1] + 0.114 * rgb[:, 2]
        # Stretch contrast modestly around weathered bone range
        lo, hi = np.percentile(lum, [2, 98])
        stain = np.clip((lum - lo) / max(hi - lo, 0.05), 0.0, 1.0)
    else:
        stain = np.full(len(V), 0.75, dtype=np.float32)

    # Fast geometric vertex ambient occlusion via multi-ring Laplacian cavity + outward orientation:
    # computes how recessed each vertex sits relative to its 1-ring & 2-ring mesh neighborhood.
    num_v = len(V)
    tris = I.reshape(-1, 3)
    nbr_sum = np.zeros_like(V)
    nbr_cnt = np.zeros((num_v, 1), dtype=np.float32)
    for a, b in ((0, 1), (1, 2), (2, 0), (1, 0), (2, 1), (0, 2)):
        np.add.at(nbr_sum, tris[:, a], V[tris[:, b]])
        np.add.at(nbr_cnt, tris[:, a], 1.0)
    ring1 = nbr_sum / np.maximum(nbr_cnt, 1.0)

    # 2nd ring average for broader socket/inter-rib cavity shading
    nbr2_sum = np.zeros_like(V)
    for a, b in ((0, 1), (1, 2), (2, 0), (1, 0), (2, 1), (0, 2)):
        np.add.at(nbr2_sum, tris[:, a], ring1[tris[:, b]])
    ring2 = nbr2_sum / np.maximum(nbr_cnt, 1.0)

    # Positive dot((ring - V), N) means neighbors sit IN FRONT of V along its normal -> recessed cavity!
    scale = float(np.linalg.norm(V.max(0) - V.min(0)))
    cav1 = np.sum((ring1 - V) * N, axis=1) / max(scale * 0.012, 1e-4)
    cav2 = np.sum((ring2 - V) * N, axis=1) / max(scale * 0.024, 1e-4)
    # Also darken inward-facing cavities relative to mesh centroid
    ctr = 0.5 * (V.min(0) + V.max(0))
    to_out = V - ctr
    to_out_n = to_out / np.maximum(np.linalg.norm(to_out, axis=1, keepdims=True), 1e-5)
    inward = np.clip(0.5 - 0.5 * np.sum(N * to_out_n, axis=1), 0.0, 1.0)
    occ = np.clip(0.45 * np.clip(cav1, 0.0, 1.5) + 0.35 * np.clip(cav2, 0.0, 1.5) + 0.28 * inward, 0.0, 0.90)
    ao = np.clip(1.0 - occ, 0.12, 1.0).astype(np.float32)

    return V, N, ao, stain.astype(np.float32), I.astype(np.uint16)


def main():
    meshes = []
    for name, path in PIECES:
        V, N, ao, stain, I = load_glb(path)
        bmin = V.min(axis=0).astype(np.float32)
        bmax = V.max(axis=0).astype(np.float32)
        span = np.maximum(bmax - bmin, 1e-6)
        qpos = np.clip(np.round(((V - bmin) / span * 2.0 - 1.0) * 32767.0), -32767, 32767).astype(np.int16)
        qnorm = np.clip(np.round(N * 127.0), -127, 127).astype(np.int8)
        qao = np.clip(np.round(ao * 255.0), 0, 255).astype(np.uint8)
        qstain = np.clip(np.round(stain * 255.0), 0, 255).astype(np.uint8)

        vbuf = bytearray(len(V) * 12)
        for k in range(len(V)):
            struct.pack_into("<hhhBBbbbB", vbuf, k * 12,
                             int(qpos[k, 0]), int(qpos[k, 1]), int(qpos[k, 2]),
                             int(qao[k]), int(qstain[k]),
                             int(qnorm[k, 0]), int(qnorm[k, 1]), int(qnorm[k, 2]), 0)
        ibuf = I.astype("<u2").tobytes()
        meshes.append((name, len(V), len(I), bmin, bmax, bytes(vbuf), ibuf))
        print(f"  {name:10s}: {len(V):6,d} verts, {len(I)//3:6,d} tris, "
              f"ao=[{ao.min():.2f},{ao.max():.2f}], stain=[{stain.min():.2f},{stain.max():.2f}], "
              f"bytes={(len(vbuf)+len(ibuf))/1024:.1f} KB")

    os.makedirs(os.path.dirname(OUT_PATH), exist_ok=True)
    header_size = 16
    dir_size = len(meshes) * 64
    cursor = header_size + dir_size

    dir_bytes = bytearray()
    payload = bytearray()
    for name, vcnt, icnt, bmin, bmax, vbuf, ibuf in meshes:
        voff = cursor
        cursor += len(vbuf)
        # Keep index offset 4-byte aligned
        if cursor % 4:
            pad = 4 - (cursor % 4)
            vbuf += b"\x00" * pad
            cursor += pad
        ioff = cursor
        cursor += len(ibuf)
        if cursor % 4:
            pad = 4 - (cursor % 4)
            ibuf += b"\x00" * pad
            cursor += pad
        name_b = name.encode("ascii")[:23].ljust(24, b"\x00")
        dir_bytes += struct.pack("<24sIIIIffffff",
                                 name_b, vcnt, icnt, voff, ioff,
                                 float(bmin[0]), float(bmin[1]), float(bmin[2]),
                                 float(bmax[0]), float(bmax[1]), float(bmax[2]))
        payload += vbuf + ibuf

    with open(OUT_PATH, "wb") as f:
        f.write(struct.pack("<8sII", b"DFTMESH1", len(meshes), 0))
        f.write(dir_bytes)
        f.write(payload)

    total_tris = sum(m[2] // 3 for m in meshes)
    print(f"Wrote {OUT_PATH}: {len(meshes)} meshes, {total_tris:,d} tris, {os.path.getsize(OUT_PATH)/1024:.1f} KB")


if __name__ == "__main__":
    main()
