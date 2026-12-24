"""Pack MV Hebat Allah (research/shipwreck/HibbatAllah_Full.obj + .1001.jpg) into data/shipwreck.smesh.

Compiles tools/bake_shipwreck.cpp (220k UV-safe triangles, snapped thin steel rigging,
hemisphere AO, curvature/exposure growth, and exact 3D SDF), restores crisp contrast-preserving
4096x4096 photogrammetry albedo + 2048x2048 high-pass normal/cavity/rust material maps,
and encodes BC1/BC3 mip chains (8x smaller on disk & VRAM, 4x sharper than 2K RGBA8!).
"""
import argparse
from pathlib import Path
import struct
import subprocess
import tempfile

import numpy as np
from PIL import Image

BC_COMPRESSOR_CPP = r"""
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <vector>

static inline uint16_t pack565(int r, int g, int b) {
    return uint16_t(((std::clamp(r, 0, 255) >> 3) << 11) |
                    ((std::clamp(g, 0, 255) >> 2) << 5) |
                    (std::clamp(b, 0, 255) >> 3));
}
static inline void unpack565(uint16_t c, float out[3]) {
    int r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
    out[0] = float((r << 3) | (r >> 2));
    out[1] = float((g << 2) | (g >> 4));
    out[2] = float((b << 3) | (b >> 2));
}

static void encodeBC1Block(const uint8_t px[16][4], uint8_t out[8]) {
    int minC[3] = {255, 255, 255}, maxC[3] = {0, 0, 0};
    for (int i = 0; i < 16; ++i)
        for (int c = 0; c < 3; ++c) {
            minC[c] = std::min<int>(minC[c], px[i][c]);
            maxC[c] = std::max<int>(maxC[c], px[i][c]);
        }
    // Slight 1/16 bounding-box inset reduces outlier error on noisy photogrammetry blocks.
    int inset[3] = {(maxC[0] - minC[0]) >> 4, (maxC[1] - minC[1]) >> 4, (maxC[2] - minC[2]) >> 4};
    for (int c = 0; c < 3; ++c) {
        minC[c] = std::min(255, minC[c] + inset[c]);
        maxC[c] = std::max(0, maxC[c] - inset[c]);
    }
    uint16_t c0 = pack565(maxC[0], maxC[1], maxC[2]);
    uint16_t c1 = pack565(minC[0], minC[1], minC[2]);
    if (c0 < c1) std::swap(c0, c1);
    float pal[4][3];
    unpack565(c0, pal[0]);
    unpack565(c1, pal[1]);
    if (c0 == c1) {
        for (int c = 0; c < 3; ++c) pal[2][c] = pal[3][c] = pal[0][c];
    } else {
        for (int c = 0; c < 3; ++c) {
            pal[2][c] = (2.f * pal[0][c] + pal[1][c]) * (1.f / 3.f);
            pal[3][c] = (pal[0][c] + 2.f * pal[1][c]) * (1.f / 3.f);
        }
    }
    uint32_t bits = 0;
    for (int i = 0; i < 16; ++i) {
        int best = 0;
        float bestD = 1e20f;
        for (int k = 0; k < 4; ++k) {
            float dr = px[i][0] - pal[k][0], dg = px[i][1] - pal[k][1], db = px[i][2] - pal[k][2];
            float d = dr * dr + dg * dg + db * db;
            if (d < bestD) { bestD = d; best = k; }
        }
        bits |= uint32_t(best) << (2 * i);
    }
    out[0] = uint8_t(c0 & 255); out[1] = uint8_t(c0 >> 8);
    out[2] = uint8_t(c1 & 255); out[3] = uint8_t(c1 >> 8);
    out[4] = uint8_t(bits & 255); out[5] = uint8_t((bits >> 8) & 255);
    out[6] = uint8_t((bits >> 16) & 255); out[7] = uint8_t((bits >> 24) & 255);
}

static void encodeBC3Alpha(const uint8_t px[16][4], uint8_t out[8]) {
    uint8_t aMin = 255, aMax = 0;
    for (int i = 0; i < 16; ++i) {
        aMin = std::min(aMin, px[i][3]);
        aMax = std::max(aMax, px[i][3]);
    }
    if (aMax == aMin) {
        out[0] = aMax; out[1] = aMin;
        for (int i = 2; i < 8; ++i) out[i] = 0;
        return;
    }
    out[0] = aMax; out[1] = aMin;
    float pal[8];
    pal[0] = aMax; pal[1] = aMin;
    for (int k = 0; k < 6; ++k)
        pal[2 + k] = ((6 - k) * float(aMax) + (1 + k) * float(aMin)) / 7.f;
    uint64_t bits = 0;
    for (int i = 0; i < 16; ++i) {
        int best = 0;
        float bestD = 1e9f;
        for (int k = 0; k < 8; ++k) {
            float d = std::abs(float(px[i][3]) - pal[k]);
            if (d < bestD) { bestD = d; best = k; }
        }
        bits |= uint64_t(best) << (3 * i);
    }
    for (int i = 0; i < 6; ++i) out[2 + i] = uint8_t((bits >> (8 * i)) & 255);
}

int main(int argc, char **argv) {
    if (argc < 5) return 1;
    int mode = std::atoi(argv[1]); // 1 = BC1, 3 = BC3
    int w = std::atoi(argv[2]);
    std::ifstream in(argv[3], std::ios::binary);
    std::ofstream out(argv[4], std::ios::binary);
    std::vector<uint8_t> img(size_t(w) * w * 4);
    in.read(reinterpret_cast<char *>(img.data()), std::streamsize(img.size()));
    int bw = std::max(1, (w + 3) / 4);
    int bsize = mode == 3 ? 16 : 8;
    std::vector<uint8_t> dst(size_t(bw) * bw * bsize);
    for (int by = 0; by < bw; ++by) {
        for (int bx = 0; bx < bw; ++bx) {
            uint8_t block[16][4];
            for (int ty = 0; ty < 4; ++ty)
                for (int tx = 0; tx < 4; ++tx) {
                    int sx = std::min(w - 1, bx * 4 + tx);
                    int sy = std::min(w - 1, by * 4 + ty);
                    const uint8_t *p = &img[(size_t(sy) * w + sx) * 4];
                    int k = ty * 4 + tx;
                    block[k][0] = p[0]; block[k][1] = p[1]; block[k][2] = p[2]; block[k][3] = p[3];
                }
            uint8_t *o = &dst[(size_t(by) * bw + bx) * bsize];
            if (mode == 3) {
                encodeBC3Alpha(block, o);
                encodeBC1Block(block, o + 8);
            } else {
                encodeBC1Block(block, o);
            }
        }
    }
    out.write(reinterpret_cast<const char *>(dst.data()), std::streamsize(dst.size()));
    return 0;
}
"""


def deblue_and_pack_textures(jpg_path: Path, size: int, bc_exe: Path, tmp: Path):
    """Restore crisp, high-contrast neutral albedo from 8K Red Sea photogrammetry.

    Preserves the full micro-contrast, rivets, weld seams, peeling hull paint and
    organic encrustation visible on Sketchfab while compensating only the 46m
    cyan/blue underwater absorption cast.
    """
    im = Image.open(jpg_path).convert("RGB")
    im_work = im.resize((size, size), Image.Resampling.LANCZOS)
    rgb = np.asarray(im_work, dtype=np.float32) / 255.0

    # Linearize (gamma 2.2) for physically accurate channel white-balance.
    lin = np.power(np.clip(rgb, 1e-4, 1.0), 2.2)
    r, g, b = lin[..., 0], lin[..., 1], lin[..., 2]

    # Preserve FULL local luminance contrast from green/blue (low noise) — do NOT flatten gamma!
    lum = 0.65 * g + 0.35 * b
    r_ratio = r / np.maximum(g, 0.018)
    warm = np.clip((r_ratio - 0.016) / 0.052, 0.0, 1.0)
    gb_ratio = g / np.maximum(b, 0.018)
    algae = np.clip((gb_ratio - 0.47) / 0.28, 0.0, 1.0)

    # Stretch luminance cleanly so dark crevices stay rich and sunlit plates stay crisp & readable.
    base_val = np.clip(np.power(np.clip(lum * 1.95, 0.002, 1.0), 0.96) * 0.56, 0.0, 0.85)
    out_r = base_val * (0.98 + 0.56 * warm - 0.12 * algae)
    out_g = base_val * (0.93 + 0.14 * warm + 0.16 * algae)
    out_b = base_val * (0.83 - 0.28 * warm - 0.16 * algae)

    # Subtle micro-contrast unsharp mask so 4K keeps the crisp tactile bite of the 8K scan!
    albedo_srgb = np.power(np.clip(np.stack([out_r, out_g, out_b], axis=-1), 0.0, 1.0), 1.0 / 2.2)
    luma_s = 0.30 * albedo_srgb[..., 0] + 0.59 * albedo_srgb[..., 1] + 0.11 * albedo_srgb[..., 2]
    blur_small = Image.fromarray(np.clip(luma_s * 255.0, 0, 255).astype(np.uint8), mode="L").resize(
        (size // 4, size // 4), Image.Resampling.BOX).resize((size, size), Image.Resampling.BILINEAR)
    hp = luma_s - np.asarray(blur_small, dtype=np.float32) / 255.0
    albedo_srgb = np.clip(albedo_srgb + hp[..., None] * 0.42, 0.0, 1.0)

    albedo_u8 = np.clip(np.rint(albedo_srgb * 255.0), 0, 255).astype(np.uint8)
    albedo_img = Image.fromarray(albedo_u8, mode="RGB")

    # Build 2048x2048 crisp material map directly from the 4K high-frequency relief:
    #   R = high-frequency surface height (for crisp micro-normal bump in shader)
    #   G = rust / warm mineral mask
    #   B = roughness
    #   A = local micro-cavity AO (darkens rivets, seams, cracks & pits just like Sketchfab!)
    blur_med = Image.fromarray(np.clip(luma_s * 255.0, 0, 255).astype(np.uint8), mode="L").resize(
        (size // 12, size // 12), Image.Resampling.BOX).resize((size, size), Image.Resampling.BILINEAR)
    bm = np.asarray(blur_med, dtype=np.float32) / 255.0
    detail = np.clip(0.5 + (luma_s - bm) * 3.4, 0.0, 1.0)
    cavity = np.clip(0.82 + (luma_s - bm) * 2.2, 0.32, 1.0)
    rough = np.clip(0.68 + 0.20 * warm + 0.10 * algae - 0.22 * (luma_s - bm), 0.38, 0.96)
    mat_u8 = np.stack([
        np.clip(np.rint(detail * 255.0), 0, 255),
        np.clip(np.rint(warm * 255.0), 0, 255),
        np.clip(np.rint(rough * 255.0), 0, 255),
        np.clip(np.rint(cavity * 255.0), 0, 255),
    ], axis=-1).astype(np.uint8)
    mat_img = Image.fromarray(mat_u8, mode="RGBA")

    def compress_chain(img_rgba: Image.Image, start_w: int, mode: int) -> bytes:
        out_bytes = bytearray()
        w = start_w
        cur = img_rgba
        raw_p = tmp / "mip.raw"
        bc_p = tmp / "mip.bc"
        while w >= 1:
            if cur.width != w:
                cur = cur.resize((w, w), Image.Resampling.BOX)
            raw_p.write_bytes(cur.tobytes())
            subprocess.run([str(bc_exe), str(mode), str(w), str(raw_p), str(bc_p)], check=True)
            out_bytes.extend(bc_p.read_bytes())
            if w == 1:
                break
            w //= 2
        return bytes(out_bytes)

    albedo_bc1 = compress_chain(albedo_img.convert("RGBA"), size, 1)
    mat_bc3 = compress_chain(mat_img, size // 2, 3)
    return albedo_bc1, mat_bc3, albedo_img


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tris", type=int, default=220000, help="target decimated triangle count")
    parser.add_argument("--tex", type=int, default=4096, choices=[2048, 4096], help="BC1 albedo width")
    opts = parser.parse_args()

    obj_path = Path("research/shipwreck/HibbatAllah_Full.obj")
    jpg_path = Path("research/shipwreck/HibbatAllah_Full.1001.jpg")
    out_path = Path("data/shipwreck.smesh")

    with tempfile.TemporaryDirectory() as tmp_str:
        tmp = Path(tmp_str)
        exe = tmp / "bake_shipwreck"
        bc_src = tmp / "bc_enc.cpp"
        bc_exe = tmp / "bc_enc"
        geom_path = tmp / "wreck.geom"
        bc_src.write_text(BC_COMPRESSOR_CPP)
        subprocess.run(["c++", "-O3", "-std=c++20", "tools/bake_shipwreck.cpp", "-o", str(exe)], check=True)
        subprocess.run(["c++", "-O3", "-std=c++20", str(bc_src), "-o", str(bc_exe)], check=True)
        subprocess.run([str(exe), str(obj_path), str(geom_path), str(opts.tris)], check=True)
        geom_bytes = geom_path.read_bytes()

        magic, nv, ni, sdf_x, sdf_y, sdf_z, _ = struct.unpack_from("<7I", geom_bytes, 0)
        assert magic == 0x474D5753
        sdf_bounds = struct.unpack_from("<6f", geom_bytes, 28)
        payload = geom_bytes[52:]
        expected = nv * 48 + ni * 4 + sdf_x * sdf_y * sdf_z * 2
        assert len(payload) == expected, f"payload mismatch: {len(payload)} vs {expected}"

        albedo_bc1, mat_bc3, _ = deblue_and_pack_textures(jpg_path, opts.tex, bc_exe, tmp)

    with out_path.open("wb") as out:
        # SHPW v3 header: magic, version=3 (BC1 albedo + BC3 material), nv, ni, texSize, sdfX, sdfY, sdfZ + 6f bounds
        out.write(struct.pack("<4s7I6f", b"SHPW", 3, nv, ni, opts.tex, sdf_x, sdf_y, sdf_z, *sdf_bounds))
        out.write(payload)
        out.write(albedo_bc1)
        out.write(mat_bc3)
    print(f"Wrote {out_path} ({out_path.stat().st_size / 1e6:.2f} MB): "
          f"{nv} verts, {ni // 3} tris, BC1 albedo={opts.tex} ({len(albedo_bc1)/1e6:.2f} MB), "
          f"BC3 mat={opts.tex//2} ({len(mat_bc3)/1e6:.2f} MB)")


if __name__ == "__main__":
    main()
