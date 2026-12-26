# Third-Party Licenses and Attributions

Digital Fish Tank's source code is licensed under the MIT License (see `LICENSE`).
The third-party assets listed below remain under their respective licenses.

## Shipwreck MV Hebat Allah (`data/shipwreck.smesh`)

- **Title**: "Shipwreck MV Hebat Allah"
- **Author**: Holger Buss (Dive3D.eu)
- **Source**: https://sketchfab.com/3d-models/shipwreck-mv-hebat-allah-0ac7b2b7fd6a4c6da1bf5d1a6648d13c
- **License**: Creative Commons Attribution 4.0 International (CC BY 4.0) — https://creativecommons.org/licenses/by/4.0/
- **Modifications**: Adapted from the original photogrammetry scan (`HibbatAllah_Full.obj` and `HibbatAllah_Full.1001.jpg`) into the runtime binary asset `data/shipwreck.smesh` via `tools/bake_shipwreck.cpp` and `tools/pack_shipwreck.py`: UV-preserving mesh decimation, a seabed transition skirt, a reconstructed upper foremast with fittings and hull-anchored standing rigging (225,516 triangles total), repacked textures to 4K BC1 sRGB albedo and 2K BC3 material/detail maps, and baked vertex ambient occlusion and a 3D unsigned distance field.
