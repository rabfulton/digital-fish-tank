# Future Biome Creatures Design Notes

Design ideas for biome-native species to implement once the **Subglacial Vault** and **Sulphur Spires** environments (lighting, ice shaders, mineral chimneys, and GPU smoke plumes) and matching colour palettes are finalized.

All creatures will plug into the existing `speciesCatalog` / `CreatureGroup` architecture so each biome spawns a curated default ecosystem while users remain free to mix any species into any tank in **Biome Studio**.

---

## 1. The Subglacial Vault (Antarctic Under-Ice)

### Polar Comb Jelly (*Beroe* / Antarctic Ctenophore)
- **Visuals**: Translucent glass-like ovoid bell with **8 longitudinal comb rows** carrying animated iridescent metachronal ciliary light waves rippling cleanly down its ribs, plus two delicate trailing oral lobes.
- **Colour Harmony**: Ice-translucent body with cool prism cyan/violet diffraction highlights catching the sunlit turquoise shafts from the ice ceiling.
- **Locomotion & Behaviour**: Continuous, silky ciliary gliding (distinct from Veil Medusa's pulsed jet contractions); slowly drifts along cold currents, lingers under sunlit polynya shafts, and briefly brightens its comb-row shimmer when disturbed.
- **Acoustics Hook**: Ultra-delicate crystalline chime shimmer (rare, soft cooldown).

### Sea Angel (*Clione antarctica*)
- **Visuals**: Ethereal translucent winged pelagic snail with **two rhythmic flapping translucent wing-lobes (parapodia)** and a softly glowing warm rose-amber visceral core — providing delicate warm contrast flecks against the deep Antarctic blues (inspired by `research/ice_sheet_1.jpg`).
- **Locomotion & Behaviour**: Rhythmic wing-flapping climbs alternating with gentle suspended hovering and figure-8 turns; loosely gathers beneath bright openings in the ice sheet.

### Brittle Star / Polar Icefish *(Optional future addition)*
- **Brittle Star**: Five-armed delicate benthic crawler traversing the anchor-ice seabed (`research/ice_sheet_1.jpg`).
- **Antarctic Icefish**: Nearly transparent ghost-white schooling fish with clear hemoglobin-free body and subtle silver-blue skeletal shimmer.

---

## 2. The Sulphur Spires (Hydrothermal Vents)

### Giant Crimson Tube Worm Colonies (*Riftia*)
- **Visuals**: Dense swaying clusters of curved chalk-white chitin tubes anchored along the warm chimney flanks and rocky vent bases, crowned with multi-frond **vivid crimson-scarlet branchial plumes** (inspired by `research/hydro_thermal_vent_2.jpg`).
- **Behaviour**: Gently sway in the hydrothermal entrainment current; **rapidly snap-retract** inside their white tubes when startled by a glass tap (`RMB`) or a passing predator, then slowly unfurl back out over 3–5 seconds.

### Abyssal Vent Pout (or Ghost Eelpout)
- **Visuals**: Pale translucent pearl-white / slate-blue sinuous deep-sea fish with a continuous undulating ribbon-like dorsal/anal fin fringe and faint cool-blue lateral-line sensory dots.
- **Locomotion & Behaviour**: Hovers lazily in the warm boundary layers around mineral chimney flanks, weaving smoothly around rising smoke columns and darting into dark rocky ledges when startled.

### Vent Swarm Shrimp (*Rimicaris*) / Yeti Crab *(Optional future addition)*
- **Vent Swarm Shrimp**: Dense pale swarms clustering and grazing on bacterial mats near warm vent lips (can either be a distinct species or a biome-styled variant of Glass Shrimp).
- **Yeti Crab (*Kiwa*)**: Pale bristled deep-sea crab slowly climbing the mineral chimney terraces and waving feathery chelipeds in the warm mineral flow.

---

## 3. Biome-Switching & Ecosystem Defaults (Planned for Phase 2)
- Switching biomes in **Biome Studio** will load that biome's curated default species groups, colour palette, and tuned acoustics preset **unless** the user has customized their active species set (in which case we preserve their custom creatures or offer a one-click "Load Biome Defaults" option).
- Biome-specific acoustics tuning (crisp crystalline polar reverb + ice-sheet groans & glacial pings for **The Subglacial Vault**; muffled pressurized hadal reverb + vent bubblers & tectonic swells for **The Sulphur Spires**) will follow right after environment visuals and palettes are locked in.
