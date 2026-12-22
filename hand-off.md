# Digital Fish Tank hand-off

**22 December 2026 · Biome quality and depth work**

The Luminous Deep and Subglacial Vault have had their first full depth passes. The user likes the Deep changes and gave the new Vault ice and seal a thumbs-up. Preserve both as working references. **My recommendation is Whale Fall next**, starting with a quieter distribution of the existing animals and a comparison of creature light on the ribs. The user has not selected the next biome yet.

This file updates [the original biome plan](research/BIOME_IMPROVEMENT_PLAN.md). Its “no implementation started” status, four-jelly experiment, proposed ordering, visitor schedule and request for comparison clips are historical. The user reviews in the app. Make videos only if needed for your own diagnosis. Keep work in small, independently reviewable passes.

## Before editing

- The last commit at hand-off is `1f678a4`. It and `81d2022` and `b478b89` contain the earlier Luminous Deep passes. **The working tree is part of the hand-off.** The group controls, persistence, further depth work, Vault changes and associated tests are still uncommitted. Check `git status --short` and `git diff` before starting. In particular, **`src/vault.cpp` is a new untracked source required by CMake**. Include it when saving or transferring the work. A patch made from `git diff` alone will miss it.
- No new biome, dependency or externally generated animal asset was added. The seal uses the existing skinned model. The ice is generated in code. The actual work lives in the repository, independent of temporary render probes.
- The ratings below are the user's original assessment before this work. The aim is A or above throughout. Quiet time, negative space and occasional reveals matter as much as the number of behaviours.
- Use the individual biome's camera, water and occluders. Enable depth controls **case by case** when a species can actually use them. A global switch would currently give several tanks the wrong projection and break established movement.

## At a glance

| Biome and internal ID | Starting tier | Current position | Next review |
| --- | --- | --- | --- |
| The Luminous Deep · 0 | C+ | Depth, jelly behaviour, lighting and group controls implemented | Keep as the reference for free swimmers. Trial nutrient depth here. |
| Subglacial Vault · 1 | C+ | Group controls, 3D ice, new lighting and seal pass implemented and liked | Preserve the current result. Optional local shoal reactions. |
| The Sulphur Spires · 2 | C+ | Existing darkness and reveals protected | A restrained landscape experiment only. |
| The Kraken’s Lair · 3 | C+ | Existing three planes, two residents and dens | Improve contact and shell handling at the current scale. |
| Sunlit Reef · 4 | B+ | Original remains the baseline | Fish study in a **separate successor**. |
| Kelp Forest · 5 | A | Reference for occlusion and movement | Optional shoal controls after testing frond crossings. |
| The Whale Fall · 6 | B | Existing 3D skeleton, lighting and sediment | First candidate for the next full pass. |
| Mangrove Roots · 7 | A | Reference for atmosphere and roots | Optional shoal depth within safe root corridors. |
| The Silver Tide · 8 | S | Special 3D school and visitor system | Keep separate. |
| The Open Voyage · 9 | S | Special directed camera and swimming system | Keep separate. |

## What is working

### The Luminous Deep

- **Composition.** The default is two shoals of 48 and 32, nine Veil Medusae, three Needle Hunters and six Glass Shrimp. The jelly group uses a 1.12 size guide. Natural placement gives bells different home distances, including a traveller that approaches and recedes. Small distant bells add scale while the closest bells remain legible. No super-bloom event is wanted.
- **Swimming.** Depth changes are continuous, with target, velocity and dwell time. Bell orientation anticipates a change in distance. Thrust, projected motion and foreshortening work together. The relaxed veil follows later, with filaments and oral arms anchored to the moving bell. Keep the **45° maximum tilt** in `driftBell`. The user found more extreme views of the top and underside distracting.
- **Overlap and contact.** Distance affects apparent size, contrast, glow and fine detail. A translucent tissue pass makes a nearer bell cover the more distant silhouette while preserving the luminous rim. Separate animals can cross in projection without denting or pushing each other. Close contacts still deform and recover. Shoals and hunters use depth for movement and interactions. Shrimp stay aligned with the receding bed.
- **Water and behaviour.** The Deep has depth-dependent current shear. Nearby snow is carried and lit by jelly activity. A glass tap can excite a bell, followed by a quieter delayed response from nearby bells within range. Recovery prevents repeated triggering. This response is intentionally local to the Deep. Ordinary feeding blooms remain independent.
- **Environment.** The backdrop has a broad overhead opening and receding basin shoulders. Both planting rows, mounds, seabed, snow and animals share a more coherent sense of distance. Passing light reaches silt, rock and rooted colonies at the colony's depth. Draw metadata carries the plant depth to the shader. Preserve local highlights on the branches and the dark water between them.
- **Still worth checking.** Long runs with multiple independently configured jelly groups, very crowded overlaps, filament detail at high zoom, pointer selection where several animals overlap and the difference between foreground snow and food motes. Do not add another spectacle for the sake of activity.

### Subglacial Vault

- **Composition.** Two shoals of 60, three smaller medusae at 0.82 size guide, three hunters and fourteen shrimp. The four supported species use the same preference UI as the Deep, with polar projection and transmission. The blue palette, echoing soundscape, broad open water and bottomless character remain.
- **Ice.** The intermediate flat sheets were replaced by a continuous, seeded **3D underside** in [src/vault.cpp](src/vault.cpp). It is a height surface across X and Z with 288 columns and 120 depth bands, extending beyond the normal swimming range. Pressure ridges are staggered around three light channels. Thickness, normals, shadowed folds and transmitted light are computed when the habitat is built or resized. The shader adds fractures, surface detail, glints and distance haze. The water, ice and seal sample the same shaft field. The CPU preview approximates the material.
- **Occlusion.** Far-to-near ice strips are interleaved with animals, the seal and snow. `vaultCeiling(x, depth)` interpolates the actual rendered triangles for clearance. `iceOcclusionDepth` checks both triangles for picking through gaps. `iceCeiling(x)` is an aggregate ceiling for callers without Z. It is unsuitable for a depth-specific collision. The mesh represents the underside from a fixed camera. Closed tunnels would require different geometry. A whole swimmer still has a draw order based on its representative depth.
- **Seal.** The first scheduled pass starts after **15–40 seconds of Vault simulation**. A pass lasts 20 seconds including the offscreen ends, followed by a **70–130 second rest**. Time in other biomes does not advance it. Press **Shift+F9** in the Vault to start a pass when idle. The visitor is separate from the saved population.
- **Motion.** The descent lines up with one of the side openings. The simulated stroke and drag determine travel along the spline. The joints now sample by distance along that path, with a head-led bank, delayed spine and hip flex, staggered foreflipper steering and trailing hind flippers. The repeated full roll was replaced by gentler variation. A short burst of bubbles inherits the dive's momentum, breaks up and rises, fading at the local ice. Both directions were checked. The animal stays in the middle and far water.
- **Optional follow-up.** First test a small local shoal response to the passing seal, using the distance to its body in three dimensions. Allow the school to part and re-form without a tank-wide panic. Keep the current distance until a closer pass is explicitly worth reviewing. Watch the entry, bank and recovery over several natural visits. The route is still authored and mirrored. Keep the approved swim as a baseline if adding route variety.
- A no-jelly comparison, sparse krill or a penguin dive are ideas only. Try one change at a time. The user made Meshy and Blender available if a new animal becomes worthwhile. Preserve the quiet water and visual role of the seal. See [seal notes](research/seal.md), [ice shelves](research/Ice_Calvert.jpg.webp), [keels and shafts](research/underwater-ice-view-stockcake.jpg) and [dive bubbles](research/images.jpg).

### Ecosystem Studio and saved tanks

Press **K**, select a supported group and use **Depth preference** alongside the existing controls. A group can have a different preference from another group of the same species. No raw Z slider is required for the current design.

| Setting | Meaning |
| --- | --- |
| Natural | Use the biome's authored distribution and movement. Default for old saves. |
| Near | Prefer a band around 0.84, towards the glass. |
| Mid | Prefer a band around 0.50. |
| Far | Prefer a band around 0.16. |
| Roaming | Travel between ranges. A shoal moves coherently, individual hunters and shrimp have their own timing, and bells use their own travel logic. |

- **Enabled only in the Deep and Vault** for Lantern Shoal, Veil Medusa, Needle Hunter and Glass Shrimp. Other imported species, special visitors and the two S-tier systems have no new preference control.
- These are soft targets. Existing animals swim into place without resetting their pose. Added members inherit the preference. Shrimp change depth while swimming, so a resting shrimp can take time to respond.
- The roster shows non-default choices. A depth-only edit counts as unsaved. Saving writes an optional `depth=near|mid|far|roaming` token alongside the existing group data. Natural omits the token. Older or unsupported configurations fall back to Natural. Compatible biome changes preserve the choice. Moving into an unsupported biome clears it, so save a composition before switching if it matters.
- The in-app UI and tank file round trip are implemented. A dedicated remote group-depth command was not added. If remote editing is wanted, check the current control surface, add explicit validation and test status, edits and saved tank reloads together.

## Transferring depth to another tank

### Use the existing pieces deliberately

1. **Map the camera first.** Normalized `Creature::depth` increases towards the glass. It is unrelated to vertical screen Y. The Deep uses `deepZ = -540 + 820 × depth`, the Vault uses `vaultZ = 1100 × (depth − 0.5)`, and Whale Fall uses `whaleZ = 430 × (depth − 0.43)`. The same normalized gap represents different physical distances. The fixed-camera tanks still simulate much of X/Y in projected space.
2. **Separate physical size and projection.** The Deep exaggerates apparent size differences for free swimmers. Its shrimp use the actual floor perspective. Vault swimmers share the seal camera with extra contrast for small animals. Give a new tank its own projection, water colour, clearance and depth conversion before extending `supportsDepthPreference`. Several current helpers implicitly choose the Deep whenever the biome is not the Vault.
3. **Define safe movement per species.** Preserve Natural as the authored baseline. Seed placement, assign targets and ease velocity through turns. Reproject destinations, feet, appendages, target memory and apparent speed where appropriate. Keep a perched animal on its support. A hard band assignment during a live edit will look like teleportation.
4. **Check interactions.** Review spatial contact, physical reach, schooling, avoidance, pursuit, capture, grazing and disturbance together. Use the correct Z separation and avoid double-scaling radii. Explicitly decide what happens when only one species has migrated. Imported Vault octopuses retain clearance from bells across depths. Check both a harmless overlap and a genuine close encounter.
5. **Integrate the scenery.** Prefer continuous swimming with habitat-specific masks or draw bands. The Vault uses sorted mesh strips, Whale Fall uses bone depth data and three bands, and the Lair uses its own planes and rock distance field. Long bodies may need per-section visibility. Check that a whole arm, fish or light never jumps across a solid silhouette.
6. **Expose and persist last.** Enable only the combinations that can navigate the habitat. Audit create, load, live edits, additions, reset, resize, group comparisons, picking and switching out and back. Preserve IDs and old saves. Test multiple groups of one species and a mixed roster.

### Nutrient depth is still open

**Current state.** Keep three different things straight when debugging feeding.

| System | What runs today | Missing piece |
| --- | --- | --- |
| Marine snow | Drifters have Z. The Deep and Vault sort snow with inhabitants. The Deep has local light and jet influence, and the Vault checks the ice at each flake's depth. | Use as a drawing and motion reference. Snow is not the food supply. |
| Visible food motes | `resetWater` seeds 1,700 drifters with depth. They currently follow the ordinary current. `Scene::nutrients` samples food at X/Y, applies a visibility threshold, and draws batches before the sorted inhabitants. | Their stored Z does not yet give them the same scene ordering, water treatment or local food sampling as a spatial particle. |
| Food supply and feeding | `Simulation::field` is one **120 × 75** grid. Sources, advection, food gradients, consumption, click feeding and feeding memory are largely X/Y based. Both CPU and Vulkan field backends exist. | Two fish at the same X/Y can respond to or consume the same supply even if far apart in Z. Visible grains from a click are a separate effect. |

**Suggested implementation order**

1. **Visual trial in the Deep.** Use each mote's existing stable depth and index. Sort indices as for `snowOrder`, batch adjacent items and preserve the index used for brightness. Give near and far motes appropriate apparent size, motion, transmission and glow. Check floor, plant and bell overlaps. Keep the existing field, source strengths and energy balance unchanged. Compare the same seed and population with the old draw path. This alone does not make food spatial.
2. **Port that visual trial to the Vault.** Use `vaultCeiling(x, d)` for each mote, the ice bands for occlusion and polar transmission for distance. Verify particles disappear behind a keel and reappear through the opening. Keep them distinct from bright entry bubbles and snow. Avoid creating hundreds of extra draw submissions.
3. **Prototype spatial feeding only if the behavioural result warrants it.** A practical starting point is three X/Y food grids with interpolation between adjacent depths. Align their sample positions with the habitat, independent of UI preferences. Gradually mix adjacent layers. Split the *existing* source budget among layers. Sample gradients and deduct food at the animal's physical depth with the same weights. Track total food and energy so adding layers cannot multiply nutrition. Consider a single shared current with depth offsets before paying for a full 3D fluid solver.
4. **Decide what a click means.** A screen point has no unique Z. A conservative default is a weighted column of food across reachable water that preserves the current click experience. A focused release at a selected animal's depth could be an optional later interaction. Keep grains, source placement, feeding excitement, memory and actual consumption consistent. Never spawn food inside ice, rock or a covered bone surface.
5. **Keep the two backends aligned.** Audit field dimensions, sources, input/output buffers, workgroup dispatch, CPU fallback, sample/gradient paths, reset and statistics together. Compare `--cpu-field` and Vulkan with the same seed. Keep the current single layer for untouched habitats. Test a depleted layer, a mixed boundary, two co-projected fish, a click near an occluder and a long run with no manual feed. Check that each shoal stays fed without camping on the floor or rushing to inaccessible food.

The current drifting source path covers biome IDs 1–5. Preserve the Vault's moving open-water pockets and the Spires' actual vent sources. In Whale Fall, local deposits on a bone could be a small separate resource with replenishment and limited feeding spaces. A complete nutrient rewrite is **not a prerequisite** for a shrimp feeding animation.

### Rendering upgrades worth sharing

| Technique | Existing reference | How to adapt it |
| --- | --- | --- |
| Colour absorption and haze | `waterTransmission`, `throughWater` in [scene.cpp](src/scene.cpp), plus [vault.glsl](shaders/vault.glsl) | Warm channels attenuate faster. Blend toward the local water colour, keep material alpha intact and tune each tank independently. Separate distance to the camera from vertical light falloff. Check dark intervals especially in Spires and Whale Fall. |
| Scale, detail and overlap | `deepSwimmerScale`, `swimmerProjection`, medusa tissue and filament rendering | Use strong scale cues for distant swimmers, reduce detail and glow gradually, preserve stable silhouettes. Cover the background where tissue is thick. Avoid making a distant opaque animal transparent. Check both the instanced shoal path and procedurally drawn fins, eyes and glow. |
| Surface lighting | Deep plants and mounds, Vault ice, Whale Fall ribs | First calculate light from emitter to surface in habitat coordinates. Then apply the water from surface to viewer. Distant animals can still light nearby geometry. Avoid multiplying an already faded emitter by camera attenuation a second time. |
| Depth ordering and picking | `Scene::build`, `iceOcclusionDepth`, Whale Fall bone maps | Stable-sort references, keep simulation indices intact, batch where possible. Share the same geometry for visibility, navigation and picking. Use finer masks to prevent a whole long body flipping planes. |
| Real relief | [vault.cpp](src/vault.cpp) | Build static shape and lighting once per habitat or resize. Use procedural shading in tank coordinates. Good candidates are reef shelves or cavern outcrops if the current silhouettes fail in motion. A height surface cannot represent a full overhang, tunnel or den. Use the existing mesh or distance field where appropriate. |
| Motion and water | [water.cpp](src/water.cpp), [seal.cpp](src/seal.cpp) | Share depth-aware flow with appendages and nearby particles. Reuse distance-based path sampling, delayed joints and glide timing for suitable visitors. Keep each species' propulsion distinct. |

**Rendering traps.** `layerPercent` and the first instance of a draw are already used for Deep colony lighting and Spires plume coverage. Vertex UV and negative alpha also carry material-specific values. Check [renderer.cpp](src/renderer.cpp), [world.frag](shaders/world.frag), [shoal.vert](shaders/shoal.vert), [shoal.frag](shaders/shoal.frag) and [preview.cpp](src/preview.cpp) before reusing a channel. Verify the normal view, diagnostic modes and CPU preview. Preserve cached geometry and the existing camera unless a measured problem calls for a change.

## Remaining biomes

These are proposed passes. The Deep and Vault controls and lighting have **not** been rolled out to the other eight biomes.

### Whale Fall — recommended next

**Protect the bleakness and creature-lit bones.** The user wants less apparent foreground clutter, shrimp feeding and squid that sometimes vanish into the distance. The glow travelling over the skeleton is already a strength.

- **Existing foundation.** The default is 30 shoal fish, 12 shrimp, two Vespera Squid and two Ghost Eelpouts. Some fish already start in the chest. Shrimp currently start at 0.55–0.98. The projected floor and skeleton already have their own camera. `Scene::build` places animals and sediment behind the bones below 0.28, between bone passes from 0.28 to below 0.58, and in front from 0.58. The eel uses per-section depth against the bone maps. Preserve `whaleGlow`, bone worms, silt and the eel path.
- **Pass 1.** Compare the same seed before and after redistributing existing fish and a few shrimp into the chest, gaps and rear bed. Do not increase the roster. Check foot placement, body size, speed, haze and picking. Track how much time the foreground is empty. Establish a repeatable rib-light comparison before touching brightness.
- **Pass 2.** Give the two squid independent, infrequent departures. Turn away, jet, coast, linger almost out of sight, then return on another bearing. Avoid an obvious alternating schedule. Check the mantle, arms, apparent facing and light across both bone boundaries. If a whole-body sort produces popping, study the eel's bone comparison before adding more bands.
- **Pass 3.** Derive a small set of reachable feeding patches on the actual bone surfaces. Reserve a patch, approach, plant the legs, pick with the front limbs, pause, shift and release on departure or interruption. Keep other shrimp spread out. Disturb silt only on sediment contact. Distinguish an animated picking visit from actual nutrient consumption.
- **Controls.** Start with the shoal. Add shrimp only where a valid bed or perch is reachable. Keep squid excursions as Natural behaviour until the path is reliable. Treat the eelpout as a special case.
- **Pass when** near and distant animals can light the same rib correctly, a squid can leave without popping, and the tank looks emptier at a glance while rewarding a longer watch. Start in [whale_mesh.hpp](src/whale_mesh.hpp), [whale_mesh.cpp](src/whale_mesh.cpp), [eel.cpp](src/eel.cpp), simulation, scene and the bone shaders. See [reference material](research/whale_fall/).

### Sunlit Reef — a separate successor

Keep the original `sunlit_reef` identifier, saved tanks, assets and appearance intact. The user wants an alternative starting from the current reef, with a first review of the **Emperor Angelfish and Sunburst Lyretail**. No successor has been created. Give it a new stable ID without renumbering the existing tanks. Audit hard-coded biome branches, palettes, defaults, menu, sounds, shaders, config and command-line tests.

1. Compare fish against the same coral and swimming route. Give the angelfish a rounded cross-section, stripes that wrap around the turning flank, a stable eye mask and pectoral braking near coral. Keep the lyretail fork readable through a reversal. Let the body wave reach the fin tips with a slight lag.
2. Try directional scale reflections, gentle self-shadow, translucent fin edges and travelling caustics separately. Inspect head-on turns, banking, return to glide and grazing. Reject crawling stripes, glitter and paper-thin turns.
3. Replace the continuous coral strip in the successor with varied near outcrops, a sandy channel, an isolated head and receding shelves. Keep gaps wide enough for real routes. Build on browsing and territorial behaviour with shelter and returns to favourite spots. The current terrace draw order deliberately keeps grazers visible.
4. Trial depth controls for shoals first. Restrict grazing species to reachable coral. Judge the new version beside the untouched original before sharing any fish upgrade.

### The Kraken’s Lair — believability at the current scale

Keep the two octopuses at their existing sizes. The user has already spent substantial time tuning them. Current compositing uses far water below 0.24, a middle plane up to 0.46 and the interactive cavern at 0.46 and above. Preserve the arch openings, `grottoSDF`, arm contacts and den shelves. Review [the earlier Lair notes](research/krakens_lair_review.md) and [lair.cpp](src/lair.cpp).

- Inspect one crawl, squeeze, den arrival and reach. Improve planted arm tips, weight transfer, mantle follow-through and pauses where sliding or snapping is visible. Avoid exposing unrestricted octopus roaming through rock.
- **Proposed shell theft.** Existing residents tend shells within their own dens. Occasionally let a resident visit an unattended den, select a distinctive shell, reach, tuck it beneath the arms, carry it home and deposit it on a free shelf. The current fixed slots need ownership and capacity handling for unequal collections. Track one shell through all phases. Test an early owner return, occupied destination, interruption, resize, one resident and missing dens. No duplication, loss or instant relocation. Leave long quiet intervals.
- Break up repeated arch profiles and try muted encrusting sponge first. Barnacles or sparse retracting tube worms are alternatives. Keep shelves, shells and contact points readable. Shoals are a safer first preference trial than the residents.

### The Sulphur Spires — preserve the horror reveal

The darkness is deliberate. The user likens the brief illumination of a hidden mass to a lightning strike in a horror film. Still images underrepresent the effect. Keep exposure, creature lighting, the existing squid, vent activity, plume behaviour and long dark intervals.

Try a single offset broken chimney or ridge in the distance, perhaps a thin foreground sliver later. Let moving ash and reflected animal light reveal it briefly. It should disappear again. Respect the existing raymarched massif, plume coverage and `spireForeground` split. Keep nutrients associated with active vents. If trialling distance absorption, check that the source can still illuminate nearby rock when dim to the viewer. Compare whole dark–light–dark cycles at the same seed. **Any radical rework belongs in a separate competing biome.**

### Kelp Forest and Mangrove Roots — protect the A-tier references

- **Kelp Forest.** Preserve layered fronds, surge, clearing, turtle passes and stipes yielding to the turtle. If controls are useful, start with one shoal crossing behind and in front of fronds. Match relative flow and transmission to the canopy. Check ribbon, hunter and turtle interactions before expanding. Avoid generic roaming for attached or visitor behaviour.
- **Mangrove Roots.** Preserve tannin colour, filtered sunlight, root silhouettes, leaf litter and nursery activity. Trial a shoal travelling through actual root corridors. Match haze to the warm water. Check occlusion of fins and feeding grains, root clearance, picking and fry visibility. Keep the two existing school compositions recognisable.
- Neither needs a visual redesign to meet the original target. Use opt-in comparisons and preserve the Natural baseline.

### The Silver Tide and The Open Voyage — protect the S-tier references

- **Silver Tide** already has its own 3D school, density and alarm behaviour, visitor path and rendering. Use it as a reference for coordinated movement and local disturbance. Keep generic group bands and nutrient changes out of this system unless separately requested.
- **Open Voyage** has its own directed shots, camera, fish and travel logic. Generic click feeding is skipped. Preserve shot composition, pacing and transitions. See [the voyage plan](research/OPEN_VOYAGE_PLAN.md). Shared renderer edits still need regression checks in both special tanks.

## Engineering map and verification

| Area | Start here |
| --- | --- |
| Group definitions, projection, contacts, defaults and movement | [simulation.hpp](src/simulation.hpp) and [simulation.cpp](src/simulation.cpp). Search for `supportsDepthPreference`, `spatialContact`, `preferredDepth`, `driftBell`, `driftFish`, `driftShrimp`, `updateGroupDepth`, `defaultBiomeGroups` and `rebuildBiomeStructures`. |
| Studio, saved groups and picking | [ui.cpp](src/ui.cpp), [main.cpp](src/main.cpp), [storage.cpp](src/storage.cpp). Search for `SetGroupDepth`, `depthKeys`, `serializeTankConfig` and `iceOcclusionDepth`. |
| Motion, particles and nutrition | [water.cpp](src/water.cpp), [simulation.cpp](src/simulation.cpp), [field.comp](shaders/field.comp) and [renderer.cpp](src/renderer.cpp). Trace `releaseNutrients`, `buildFieldDrivers`, `sample`, `foodGradient` and the cell depletion path. |
| Geometry, sorting, light and atmosphere | [scene.cpp](src/scene.cpp), [background.frag](shaders/background.frag), [world.frag](shaders/world.frag), [vault.glsl](shaders/vault.glsl), [vault.cpp](src/vault.cpp) and [seal.cpp](src/seal.cpp). |
| Regression tests | [ecosystem_test.cpp](tests/ecosystem_test.cpp), especially `testDeepMedusae`, `testDepthPreferences` and `testSeal`. Also [sound_panel_test.cpp](tests/sound_panel_test.cpp) for UI and [parallel_test.cpp](tests/parallel_test.cpp) for parallel behaviour. |

Run from the repository root with the configured build directory.

```sh
cmake --build build -j 8
ctest --test-dir build -j 4 --output-on-failure
git diff --check
./build/digital-fish-tank --biome luminous_deep --seed 42 --no-persist
./build/digital-fish-tank --biome subglacial_vault --seed 42 --no-persist
./build/digital-fish-tank --biome whale_fall --seed 42 --no-persist
```

For a reproducible still and performance comparison, change the biome, seed and time as needed. The full suite includes local socket tests. Vulkan captures and benchmarks need GPU access. See [profiling notes](research/SHADER_PROFILING.md) and [earlier measurements](research/shader_profile_test_report.md).

```sh
./build/digital-fish-tank --biome subglacial_vault --seed 42 --no-ui --no-persist --seconds 27.85 --render /tmp/vault-entry.ppm
./build/digital-fish-tank --biome subglacial_vault --benchmark 240 --no-ui
./build/digital-fish-tank --biome subglacial_vault --benchmark 240 --no-ui --cpu-field
```

**Last verified build.** All nine CTest targets passed after the seal and ice changes. A 240-frame Vault run on the RTX 3060 Ti averaged 0.801 ms total GPU time per frame. That measurement covers the entire scene on one GPU. It does not isolate the cost of the ice. Separate temporary checks sampled both entry directions, 24 rig variations and 40 seconds each of three seeds (1, 42 and 901) with mixed depth preferences. Fish passed behind and emerged from ice, with no sampled body centres inside the ceiling. Those probes are not permanent test targets.

**Review routine.** Compare a matching seed, size, camera, palette and population first. Use 42 and 77 for continuity and at least one fresh seed. Check five seconds for readability, five minutes for a recognisable behaviour, then a long run for repetitive loops, starvation, stranded animals and frame spikes. Trigger rare events for diagnosis and check their natural timing separately. Test zoom, aspect changes, selection through gaps, live group changes, save/reload, old saves and switching habitats. Keep each successful pass available for comparison before starting the next.
