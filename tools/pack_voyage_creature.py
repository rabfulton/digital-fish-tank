"""Write the textured Voyage skin. Run via pack_seal.py --voyage [--4k]."""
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
