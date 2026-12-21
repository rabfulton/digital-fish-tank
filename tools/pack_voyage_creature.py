"""Write the textured Voyage skin. Run via pack_seal.py --voyage [--4k]."""
from collections import defaultdict
import hashlib
import struct
from pathlib import Path

import numpy as np
from PIL import Image


def repair_turtle(points, uv, triangles, joints, weights):
    """Retopology for the pinhole fills in the v001 green turtle export.

    The exporter stitched across UV islands, sometimes using a diagonal
    already occupied by two other faces. Use vertices on the adjoining
    texture charts. These indices belong to this exact mesh revision.
    """
    topology = hashlib.sha256(triangles.astype('<u2').tobytes()).hexdigest()
    if topology != "da51fe0751af9d1cf109e7d10860de97febe006b0c864802830eb63c2f96b3f8":
        raise ValueError("Review the v001 turtle seam repairs for this new topology")
    # Remove overlapping slivers and keep the three sound original caps.
    slivers = [2704, 8528, 11496, 11690, 11953, 11986, 12005, 12075, 12519, 12520]
    outer = np.delete(triangles[:12614], slivers, axis=0)
    caps = [
        # Rudders, tail and shell rim
        (232, 4159, 227), (705, 6121, 6118), (6119, 695, 708),
        (5718, 7270, 1669), (1669, 1674, 5718), (7654, 6327, 7657),
        (7409, 7808, 5016), (743, 741, 736), (736, 7283, 743),
        (3907, 926, 3915), (3907, 3915, 3917), (3907, 3917, 3910), (61, 53, 59),
        # Flipper edges, shoulders and neck
        (5201, 7345, 8246), (8246, 8355, 5201), (5273, 8158, 7583), (7583, 8378, 5273),
        (2196, 2186, 8034), (2194, 8037, 8032), (2194, 8032, 6949),
        (1469, 8181, 7798), (7798, 1465, 1469),
        (475, 6854, 1553), (7401, 5051, 2412), (5034, 1021, 5031),
    ]
    # At three seams there was no matching UV on the selected island.
    uv[7283] = (.0899, .976)
    uv[7583] = (.069, .9735)
    uv[2194] = (.4936, .192)
    faces = np.vstack((outer, triangles[[12617, 12622, 12623]], caps))
    used, remap = np.unique(faces.ravel(), return_inverse=True)
    return (points[used], np.asarray(uv)[used], remap.reshape(-1, 3),
            np.asarray(joints)[used], np.asarray(weights)[used])


def round_plastron(points, uv, triangles, joints, weights):
    """Replace the build-plate flat underside on v001 with a natural hydrofoil curve.

    The raw Meshy geometry was sliced flat across y = -0.1028 and decimated to
    long radial triangles. Refine those coarse ventral faces without breaking UV
    seams, then smoothly remap the ventral shell depth into a gentle convex hull
    that blends cleanly into the marginal rim, throat, pelvis and flipper roots.
    """
    def smoothstep(a, b, x):
        t = np.clip((x - a) / (b - a), 0.0, 1.0)
        return t * t * (3.0 - 2.0 * t)

    xyz = np.asarray(points, dtype=np.float32).tolist()
    uvs = np.asarray(uv, dtype=np.float32).tolist()
    jts = np.asarray(joints, dtype=np.uint8).tolist()
    wts = np.asarray(weights, dtype=np.float32).tolist()
    tri = np.asarray(triangles, dtype=np.int32).tolist()

    # Seam-safe 1-to-2/3/4 edge refinement on coarse ventral triangles.
    max_edge = 0.022
    for _ in range(6):
        pts = np.asarray(xyz, dtype=np.float32)
        uniq, weld = np.unique(pts, axis=0, return_inverse=True)
        split_geom = set()
        for a, b, c in tri:
            for u, v in ((a, b), (b, c), (c, a)):
                pa, pb = pts[u], pts[v]
                mid = 0.5 * (pa + pb)
                if mid[1] < -0.042 and -0.35 < mid[0] < 0.37 and abs(mid[2]) < 0.28:
                    if float(np.linalg.norm(pb - pa)) > max_edge:
                        wu, wv = int(weld[u]), int(weld[v])
                        split_geom.add((min(wu, wv), max(wu, wv)))
        if not split_geom:
            break

        geom_pos = {ge: ((uniq[ge[0]] + uniq[ge[1]]) * np.float32(0.5)).tolist() for ge in split_geom}
        edge_mid = {}

        def get_mid(u, v):
            wu, wv = int(weld[u]), int(weld[v])
            ge = (min(wu, wv), max(wu, wv))
            if ge not in split_geom:
                return None
            key = (min(u, v), max(u, v))
            if key not in edge_mid:
                edge_mid[key] = len(xyz)
                xyz.append(geom_pos[ge])
                uvs.append([(uvs[u][k] + uvs[v][k]) * 0.5 for k in range(2)])
                blend = defaultdict(float)
                for k in (u, v):
                    for bone, w in zip(jts[k], wts[k]):
                        if w > 0.0:
                            blend[int(bone)] += float(w)
                top = sorted(blend, key=blend.get, reverse=True)[:4]
                total = sum(blend[k] for k in top)
                jts.append(top + [0] * (4 - len(top)))
                wts.append([blend[k] / total for k in top] + [0.0] * (4 - len(top)))
            return edge_mid[key]

        new_tri = []
        for a, b, c in tri:
            mab, mbc, mca = get_mid(a, b), get_mid(b, c), get_mid(c, a)
            count = (mab is not None) + (mbc is not None) + (mca is not None)
            if count == 0:
                new_tri.append([a, b, c])
            elif count == 3:
                new_tri.extend([[a, mab, mca], [mab, b, mbc], [mca, mbc, c], [mab, mbc, mca]])
            elif count == 1:
                if mab is not None:
                    new_tri.extend([[a, mab, c], [mab, b, c]])
                elif mbc is not None:
                    new_tri.extend([[a, b, mbc], [a, mbc, c]])
                else:
                    new_tri.extend([[a, b, mca], [mca, b, c]])
            else:
                if mab is None:
                    a, b, c, mab, mbc, mca = b, c, a, mbc, mca, mab
                elif mbc is None:
                    a, b, c, mab, mbc, mca = c, a, b, mca, mab, mbc
                d1 = sum((xyz[a][k] - xyz[mbc][k]) ** 2 for k in range(3))
                d2 = sum((xyz[c][k] - xyz[mab][k]) ** 2 for k in range(3))
                if d1 <= d2:
                    new_tri.extend([[a, mab, mbc], [mab, b, mbc], [a, mbc, c]])
                else:
                    new_tri.extend([[a, mab, c], [mab, b, mbc], [mab, mbc, c]])
        tri = new_tri

    pts = np.asarray(xyz, dtype=np.float32)
    uvs = np.asarray(uvs, dtype=np.float32)
    tri = np.asarray(tri, dtype=np.int32)
    jts = np.asarray(jts, dtype=np.uint8)
    wts = np.asarray(wts, dtype=np.float32)

    # Evaluate the sculpting field per unique welded vertex so UV seams stay exact.
    uniq, weld = np.unique(pts, axis=0, return_inverse=True)
    ux, uy, uz = uniq[:, 0].astype(np.float64), uniq[:, 1].astype(np.float64), uniq[:, 2].astype(np.float64)
    u_coord = (ux - 0.015) / 0.355
    v_coord = uz / 0.275
    r2 = u_coord * u_coord + v_coord * v_coord
    r = np.sqrt(r2)

    # Find each ventral column's original floor height from the lower surface triangles.
    y_ref = -0.022
    p0, p1, p2 = pts[tri[:, 0]], pts[tri[:, 1]], pts[tri[:, 2]]
    t_mask = np.minimum(p0[:, 1], np.minimum(p1[:, 1], p2[:, 1])) < y_ref
    tp0, tp1, tp2 = p0[t_mask], p1[t_mask], p2[t_mask]
    tx0 = np.minimum(tp0[:, 0], np.minimum(tp1[:, 0], tp2[:, 0]))
    tx1 = np.maximum(tp0[:, 0], np.maximum(tp1[:, 0], tp2[:, 0]))
    tz0 = np.minimum(tp0[:, 2], np.minimum(tp1[:, 2], tp2[:, 2]))
    tz1 = np.maximum(tp0[:, 2], np.maximum(tp1[:, 2], tp2[:, 2]))

    y_floor = uy.copy()
    for idx in np.where((r < 1.03) & (uy < y_ref))[0]:
        px, pz = ux[idx], uz[idx]
        cand = np.where((tx0 <= px + 1e-6) & (px - 1e-6 <= tx1) &
                        (tz0 <= pz + 1e-6) & (pz - 1e-6 <= tz1))[0]
        if not len(cand):
            continue
        a, b, c = tp0[cand], tp1[cand], tp2[cand]
        v0x, v0z = b[:, 0] - a[:, 0], b[:, 2] - a[:, 2]
        v1x, v1z = c[:, 0] - a[:, 0], c[:, 2] - a[:, 2]
        v2x, v2z = px - a[:, 0], pz - a[:, 2]
        den = v0x * v1z - v1x * v0z
        ok = np.abs(den) > 1e-10
        if not np.any(ok):
            continue
        inv = np.where(ok, 1.0 / np.where(ok, den, 1.0), 0.0)
        b1 = (v2x * v1z - v1x * v2z) * inv
        b2 = (v0x * v2z - v2x * v0z) * inv
        b0 = 1.0 - b1 - b2
        inside = ok & (b0 >= -1e-4) & (b1 >= -1e-4) & (b2 >= -1e-4)
        if np.any(inside):
            ys = b0[inside] * a[inside, 1] + b1[inside] * b[inside, 1] + b2[inside] * c[inside, 1]
            y_floor[idx] = min(y_floor[idx], float(ys.min()))

    # Smooth hydrofoil ventral hull: matches the marginal rim (-0.036), front
    # throat (-0.056), and rear pelvis (-0.082), arching gently down to -0.120.
    ang_x = (u_coord * u_coord) / np.maximum(r2, 1e-8)
    y_edge = -0.036 * (1.0 - ang_x) + np.where(u_coord >= 0.0, -0.056, -0.082) * ang_x
    dome = np.power(np.clip(1.0 - r2, 0.0, 1.0), 0.88)
    y_hull = (1.0 - dome) * y_edge + dome * (-0.120)

    # Keep flippers and rudders untouched by averaging their skin weights per welded vertex.
    rudder_v = np.where((jts == 4) | (jts == 5), wts, 0.0).sum(axis=1)
    flip_v = np.where(jts >= 6, wts, 0.0).sum(axis=1)
    counts = np.bincount(weld, minlength=len(uniq)).astype(np.float64)
    rudder_u = np.bincount(weld, weights=rudder_v, minlength=len(uniq)) / counts
    flip_u = np.bincount(weld, weights=flip_v, minlength=len(uniq)) / counts

    blend = (1.0 - smoothstep(0.84, 1.00, r)) * (1.0 - smoothstep(0.10, 0.55, rudder_u)) * (
        1.0 - smoothstep(0.35, 0.80, flip_u))

    # Monotonic vertical remapping below y_ref preserves local surface relief and
    # compresses the old front chest cliff smoothly without inverting faces.
    y_new = uy.copy()
    mask = (uy < y_ref) & (blend > 0.0)
    target_floor = (1.0 - blend[mask]) * y_floor[mask] + blend[mask] * y_hull[mask]
    denom = np.maximum(y_ref - y_floor[mask], 1e-5)
    t = np.clip((y_ref - uy[mask]) / denom, 0.0, 1.0)
    y_new[mask] = y_ref - t * (y_ref - target_floor)

    pts[:, 1] = y_new[weld].astype(np.float32)
    return pts, uvs, tri, jts, wts


def bind_shoulders(points, pivots, joints, weights):
    """Blend across each socket in bind space, including both sides of UV seams."""
    def smoothstep(a, b, x):
        t = np.clip((x-a)/(b-a), 0., 1.)
        return t*t*(3.-2.*t)

    # Centre rotation within the fleshy joint. The original pivot is on
    # its rear edge, which pulls the leading edge taut in a glide.
    for shoulder, side in [(6, -1), (9, 1)]:
        pivots[shoulder] = (.30, -.036, side*.195)
        span = points[:, 2] * side
        # The diagonal follows the armpit. Never clip by height: both
        # dorsal and ventral scales must travel with the same flipper.
        socket = points[:, 0] + .5*(span-.195)
        region = (points[:, 0] > .22) & (span > .142) & (span < .285)
        limb = smoothstep(.142, .273, span[region]) * smoothstep(.232, .277, socket[region])
        paddle = smoothstep(-.045, .045, span[region] - abs(pivots[shoulder+1, 2]))
        joints[region] = (1, shoulder, shoulder+1, 0)
        weights[region] = np.column_stack((1.-limb, limb*(1.-paddle), limb*paddle, np.zeros_like(limb)))


def tangents(points, normals, uv, triangles):
    # Accumulate triangle derivatives by UV vertex, keeping seam splits.
    a, b, c = points[triangles].transpose(1, 0, 2)
    s, t, u = uv[triangles].transpose(1, 0, 2)
    x, y = t - s, u - s
    det = x[:, 0] * y[:, 1] - x[:, 1] * y[:, 0]
    scale = np.divide(1., det, out=np.zeros_like(det), where=abs(det) > 1e-12)

    def derivative(axis):
        out = np.zeros_like(points)
        d = (b-a)*y[:, axis, None] - (c-a)*x[:, axis, None]
        np.add.at(out, triangles, (d*scale[:, None])[:, None])
        return out

    tangent = derivative(1)
    tangent -= normals * (tangent*normals).sum(axis=1, keepdims=True)
    missing = np.linalg.norm(tangent, axis=1) < 1e-9
    n = normals[missing]
    tangent[missing] = np.cross(n, np.eye(3)[np.argmin(abs(n), axis=1)])
    tangent /= np.linalg.norm(tangent, axis=1, keepdims=True)
    handed = (np.cross(normals, tangent) * -derivative(0)).sum(axis=1)
    return np.column_stack((tangent, np.where(handed < 0, -1, 1)))


def pack(points, normals, uv, triangles, joints, weights, inverse_bind, albedo, normal, orm, size):
    normals, uv = np.asarray(normals), np.asarray(uv)
    pivots = np.linalg.inv(np.array(inverse_bind).reshape(-1, 4, 4))[:, 3, :3]
    assert np.isclose(np.ptp(points[:, 0]), 1.) and len(pivots) == 12
    bind_shoulders(points, pivots, joints, weights)
    tangent = tangents(points, normals, uv, triangles)
    attributes = np.column_stack((points, normals, tangent, uv)).astype('<f4')
    assert np.isfinite(attributes).all() and np.max(joints) < len(pivots)
    # Quantise cumulative weights so each four-byte group sums to exactly 255.
    sums = np.cumsum(weights, axis=1)
    skin = np.diff(np.rint(255 * sums / sums[:, -1:]), prepend=0, axis=1)
    vertices = np.column_stack((attributes.view('u1'), joints, skin)).astype('u1')
    with Path('data/voyage_turtle.vmesh').open('wb') as out:
        out.write(struct.pack('<4s5I', b'VMSH', 1, len(points), triangles.size, len(pivots), size))
        out.write(pivots.astype('<f4').tobytes())
        out.write(vertices.tobytes())
        out.write(triangles.astype('<u4').tobytes())
        # Store complete mip chains for a single staging copy per map. The
        # material map has half the linear resolution of the shell markings.
        for width, channels in [(size, (*albedo.split(), Image.new('L', albedo.size, 255))),
                                (size//2, (*normal.split()[:2], *orm.split()[1:]))]:
            while width:
                channels = [c.resize((width, width), Image.Resampling.BOX) for c in channels]
                out.write(Image.merge('RGBA', channels).tobytes())
                width //= 2
