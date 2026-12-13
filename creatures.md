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

### Ghost Eelpout (implemented)
The Ghost Eelpout has a pearl-blue body, a continuous fin fringe and a faint line of sensory dots. A wave travels from head to tail, growing stronger as the animal accelerates or turns.

In **The Sulphur Spires**, three eelpouts replace the ribbon worms. Two swim behind the plumes and one weaves through the smoke. All three stay behind the chimney faces.

In **The Whale Fall**, eelpouts explore a passage between the loose vertebrae and the shoulder opening. They can enter from either end, slowing under the spine and varying the height and depth of each swim. The route follows the current skeleton layout. Each of the 24 points along the body has its own depth, so the head can emerge while the ribs still hide the tail.

Between visits an eelpout settles on the sand in front of the flipper for 8–21 seconds. Its gills and fins keep moving as the tail comes to rest. On waking, a few low waves carry it along the sand before it rises, stirring a wisp of silt with its tail. A nearby glass tap can cut a rest short or quicken a passage through the ribs.

### Vent Swarm Shrimp (*Rimicaris*) / Yeti Crab *(Optional future addition)*
- **Vent Swarm Shrimp**: Dense pale swarms clustering and grazing on bacterial mats near warm vent lips (can either be a distinct species or a biome-styled variant of Glass Shrimp).
- **Yeti Crab (*Kiwa*)**: Pale bristled deep-sea crab slowly climbing the mineral chimney terraces and waving feathery chelipeds in the warm mineral flow.

---

## 3. Biome-Switching & Ecosystem Defaults (Planned for Phase 2)
- Switching biomes in **Biome Studio** will load that biome's curated default species groups, colour palette, and tuned acoustics preset **unless** the user has customized their active species set (in which case we preserve their custom creatures or offer a one-click "Load Biome Defaults" option).
- Biome-specific acoustics tuning (crisp crystalline polar reverb + ice-sheet groans & glacial pings for **The Subglacial Vault**; muffled pressurized hadal reverb + vent bubblers & tectonic swells for **The Sulphur Spires**) will follow right after environment visuals and palettes are locked in.

---

## 4. Showcase Cephalopods: Pelagic Squid & Benthic Octopus

Unlike the ambient shoaling/drifting species, the **Squid** and **Octopus** are designed as **hero showcase inhabitants** (low population: 1–2 octopuses, 2–4 squids) whose movement, body mechanics, and surface awareness are a generational step up from the existing entities.

The primary goal is to **nail locomotion and physical believability first**—a viewer should immediately recognize how each animal moves across flat seabed, steep volcanic rock, tank glass, overhead ice, and open water before active predation is even turned on.

---

### 4.1 Shared Architecture: Surface-Aware Rig + Active Hydrostat Arms + State Machine

Hard-coding all cephalopod movements into a single steering loop would quickly become brittle. Instead, both creatures share four compact, deterministic subsystems that integrate cleanly into `Simulation`, `Scene`, `world.frag`, and our parallel test invariants:

1. **Unified Surface Contact & Context Query (`SurfaceHit`):**
   - A lightweight helper `nearestSurface(V2 p, float depth)` inspects every physical boundary in the active biome and returns `{V2 point, V2 normal, SurfaceKind kind, float dist}`:
     - `Seabed` — flat/gentle substrate (`|slope| <= 0.45`) in *The Luminous Deep* or floor in *The Sulphur Spires*.
     - `RockSlope` — steep volcanic massif slopes (`|slope| > 0.45`) in *The Sulphur Spires* or steep reef scarps.
     - `LeftGlass` / `RightGlass` — tank side edges (`x = 22`, `x = width - 22`).
     - `IceCeiling` — overhanging Antarctic ice sheet (`iceCeiling(x)`) in *The Subglacial Vault*.
     - `OpenWater` — away from all surfaces (`dist > 95`).
   - This single query allows the Octopus to choose its locomotion mode dynamically from real geometry across all three biomes—including climbing volcanic chimneys, sticking to the tank glass, or crawling upside-down along the Antarctic ice ceiling!

2. **Active Hydrostat Arm / Tentacle Solver (`ArmChain`):**
   - Upgrades Veil Medusa's passive Verlet `Filament` chains (`src/simulation.cpp`) into muscular cephalopod appendages (14 nodes per arm, 6 constraint iterations; ~`< 0.15 ms` CPU total for all showcase cephalopods):
     - Every node evolves via Verlet fluid advection (`current(pos)` + drag) blended with **active muscular posture forces** driven by a per-arm `ArmRole`:
       - **`AnchorStep`** *(crawling & climbing)*: swings forward in an elevated arch (`stepPhase: 0 -> 1`), snaps its distal 40% flush along the target surface point & tangent (`anchorPos`, `anchorNormal`), grips while the body moves past it (feeding real pulling/support force back onto the body!), then peels off smoothly base-to-tip once stretched past ~72% reach.
       - **`CurledProbe`** *(scouting & curiosity)*: unanchored arm applying progressive intrinsic curvature $\kappa(k) \propto (k/N)^2$ toward the tip to form authentic **Fibonacci spiral coils** that reach toward plants, food blooms, shrimp, or the glass.
       - **`Streamline`** *(jetting)*: low-stiffness trailing bundle pulled cleanly behind `-norm(v)` with subtle traveling whip undulations.
       - **`WebSpread`** *(parachute drift & ambush dome)*: spreads all 8 arms across a wide `170°–210°` canopy arch with drooping curled tips and stretched translucent interbrachial webbing.
       - **`TuckCamo`** *(hiding)*: wraps tightly along the local terrain contour beneath the flattened mantle to erase the silhouette.
       - **`StrikeWhip`** *(squid feeding tentacles)*: rapid ~0.22 s spring-damped forward extension (`1.0x -> 2.1x` rest length) toward a prey point followed by smooth elastic retraction.
   - Because arms always integrate from their live Verlet node positions, switching roles never snaps or teleports—arms naturally peel off a rock, sweep backward into a jet stream, or bloom outward into a parachute!

3. **Soft Secondary-Motion Mantle Physics:**
   - Rather than drawing the mantle rigidly glued to `c.angle`, both cephalopods simulate a spring-damped mantle state (`mantleAngle`, `mantleSquash`, `mantleInflation`, `mantleOffset`):
     - **Squid:** `mantleInflation` rhythmically swells (`+22%` width) during water intake and snaps slender (`-18%` width) during siphon jet discharge.
     - **Octopus:** soft bulbous mantle lags subtly behind head momentum while crawling, elongates into a sleek teardrop while jetting, droops with gravity when climbing vertical glass, and flattens flush against slopes when camouflaged.

4. **Chromatophore & Photophore Skin Layer:**
   - Compact per-creature skin state: `camoBlend` (`0..1`), `camoColor` (sampled from local terrain/plants/water), `camoMottle`, `flashEnergy` (startle/deimatic spike), and `wavePhase` (traveling passing-cloud bioluminescence wave).
   - High-intensity bioluminescent flashes feed directly into **The Sulphur Spires' `BioLights` UBO**, letting flashing squids sweep moving directional light across the 3D fractal volcanic rock.

---

### 4.2 Showcase Benthic Octopus (*Phantom Reef Octopus*)

#### Body Construction
- **Soft Deformable Mantle:** Layered organic spline dome behind the head collar with subtle pulsing respiratory gill/siphon slit on the lower flank, mottled dermal papillae texture (heightened during camouflage), and translucent outer rim.
- **Raised Eye Turrets & Gravity-Leveled Horizontal Pupils:** Signature twin eye-bumps housing dark **horizontal rectangular pupils** that stay leveled to gravity regardless of whether the octopus is climbing vertical glass, scaling a 45° volcanic slope, or crawling upside-down beneath ice—while subtly swivelling toward passing shrimp, food drops, or glass taps.
- **8 Tapered Muscular Arms + Interbrachial Webbing:** Smoothly tapered ribbons with slightly paler ventral undersides and tiny paired **suction-cup dots** visible along inner curves and flat against tank glass. Translucent triangular webbing spans the basal ~24% between adjacent arms, folding away during streamlined swimming and opening into a luminous dome during parachuting or pouncing.

#### Complete Movement Repertoire (7 Surface- & Context-Driven Modes)

| Mode | Trigger Context | Body & Mantle Mechanics | Arm Roles (8 Arms) |
| :--- | :--- | :--- | :--- |
| **`BenthicWalk`** | Flat / gentle seabed (`\|slope\| <= 0.45`) | Body hovers `14–22` u above substrate on a soft spring driven by planted arm count; subtle stride bobbing; mantle trails gently behind head | **4–5 `AnchorStep`** arms alternate in staggered rolling strides (1–2 lifting at a time); **2–3 `CurledProbe`** front scout arms feel ahead with spiral tips |
| **`RockClimb`** | Steep terrain / hydrothermal spires (`\|slope\| > 0.45`) | Body hugs tight (`8–12` u) to slope normal; mantle sags slightly downhill on spring for palpable weight; eyes stay gravity-leveled | **6 `AnchorStep`** high-grip climbers (3 uphill pulling arms + 3 downhill pushing arms); **2 `CurledProbe`** arms test upper ledges |
| **`GlassClimb`** | Left/right tank edge (`x < 55` or `x > width-55`) or *Subglacial Vault* `IceCeiling` | Rotates parallel to glass or inverted under ice; crawls vertically up/down glass or upside-down along ice sheet instead of bouncing off edge | **4 `AnchorStep`** wall-side arms press flat against glass/ice showing crisp suction-cup rows; **4 `CurledProbe`** open-water arms curl loosely into the tank |
| **`JetSwim`** | Crossing wide open water or bottomless *Subglacial Vault* | Pivots **mantle-first**; 3-beat siphon cycle (inflate → narrow thrust pulse → ballistic coast); siphon nozzle carves wide smooth arcs | All **8 `Streamline`** arms trail in a sleek undulating bundle behind the head, loosening slightly during intake coast |
| **`ParachuteDrift`** | Descending from mid-water or peeling off glass wall / ice ceiling | Rotates **upright** (mantle on top, eyes scanning landing zone); high vertical drag gives a weightless slow float with gentle lateral steering | All **8 `WebSpread`** arms flare into a wide umbrella arch with stretched translucent webbing; lowest tips seamlessly catch the seabed on touchdown |
| **`AmbushCreep` → `WebPounce`** | Prey (Glass Shrimp / low Shoal) within ~280 u | **Creep:** ultra-low flattened mantle, partial camouflage (`0.65`), pauses briefly if prey faces it.<br>**Pounce:** snaps camo off with a startle flash, arcs explosively up-and-over prey, drops a trapping dome for ~1.5 s | **Creep:** tight low-amplitude `AnchorStep` + 2 coiled front arms.<br>**Pounce:** explosive full **8-arm `WebSpread`** parachute dome enveloping target against substrate |
| **`InkEscape`** | Nearby `RMB` glass tap (`< 240` u) or predator lunge | Instant `0.15 s` high-contrast deimatic flash → ejects decoy ink blob → `1.8x` rapid **mantle-first** jet burst away from tap | Instant sweep from any state into razor-tight **8-arm `Streamline`** |

#### Signature Transition Choreography (What Sells the Illusion)
- **Glass Wall → Parachute → Seabed:** Climbs up the right tank glass showing flat suction cups → peels top arms off one by one → leans back into open water → blooms all 8 arms + webbing into a weightless `ParachuteDrift` → touches down gently on the reef → curls straight into `PerchCamouflage`.
- **Predator-Style Adaptive Camouflage (`PerchCamouflage`) & Deimatic Flash:**
  - Settles into a seabed hollow, plant cluster, or volcanic terrace, flattening its mantle along the local normal and tucking all 8 arms (`TuckCamo`).
  - Over `1.8–2.5 s`, smoothly samples the local environment (substrate slate/moss + nearby foreground plant tint in *The Luminous Deep*; fractured obsidian basalt in *The Sulphur Spires*; deep polar cobalt in *The Subglacial Vault*) and raises mottled dermal papillae until it nearly vanishes—leaving only its faintly glinting horizontal-slit eye and slow siphon breath.
  - On disturbance, prey proximity, or liftoff, camouflage **snaps off in `0.18 s`** with a dramatic high-contrast startle flash (pale ghost-white or glowing accent bands) before settling into normal colouration.
- **Curiosity & Interaction (`CuriosityProbe`):**
  - Notices feeding blooms, passing shrimp, or mid-distance glass taps (`260–460` u): pauses, leans mantle gently, locks horizontal pupils onto the stimulus, and extends 1–2 spiraling probe arms toward it before deciding to creep closer or drift away.

---

### 4.3 Showcase Pelagic Squid (*Glassfire Squid* / *Vespera Squid*)

While the Octopus owns surfaces, climbing, and stealth, the **Squid** owns **open-water bi-directional precision, fluid hovering, and ballistic jet speed**.

#### Body Construction
- **Breathing Conical Mantle:** Smooth parametric spline mantle that visibly widens on water intake and narrows/elongates on jet thrust (`mantleInflation`), rendered in translucent depth layers (subtle glowing visceral core, dorsal gladius highlight, translucent iridescent outer dermis, lateral photophore dots).
- **Reversing Traveling-Wave Lateral Fins:** Dual translucent rhomboid fins flanking the posterior mantle driven by a continuous traveling sine wave (`finWavePhase`). The wave direction reverses smoothly depending on whether the squid is gliding arms-first or mantle-first.
- **Large Luminous Tracking Eyes & Siphon Collar:** Expressive eyes that track prey, nearby squids, and glass taps.
- **8 Muscular Arms + 2 Long Spatulate Feeding Tentacles:**
  - Held in a sleek breathing spear/cone while hovering, pulled tight into a razor needle during `MantleJet`, flared briefly into a defensive "V-display" or arched crown on alert, and unleashing the 2 elastic feeding tentacles during `TentacleStrike`.

#### Complete Movement Repertoire (5 Open-Water Modes)

| Mode | Trigger Context | Body & Mantle Mechanics | Fins & Appendages |
| :--- | :--- | :--- | :--- |
| **`FinHover`** | Calm station-keeping / inspecting water column | Subtle `15°–30°` nose-down diagonal posture; counteracts gentle currents smoothly without pivoting | Continuous silky traveling-wave fin undulation; arms softly splayed in a breathing cone with independent tip sway |
| **`BiDirCruise`** | Open-water patrolling & navigating tight spaces | Glides effortlessly **forward (arms-first)** OR **backward (mantle-first)** along sweeping curves—never spins awkwardly on the spot | Fin wave direction reverses cleanly with travel direction; arms stream smoothly in travel wake |
| **`MantleJet`** | Fast cross-tank travel & energetic bursts | 3-beat rhythm: slow inhale (`+22%` mantle girth) → crisp siphon thrust (`-18%` girth, rapid **mantle-first** surge) → silky ballistic coast | Fins fold flat against mantle during burst; all 8 arms + 2 tentacles pull razor-tight into a hydrodynamic needle, then softly fan open while coasting |
| **`StalkAlign` → `TentacleStrike`** | Mid-water Lantern Shoal within ~240 u | Silently fin-sculls **arms-first** to align body axis dead-on with target; rapid electric passing-cloud waves race down mantle | Arms tighten into forward launch cone → **2 long tentacles** fire in a `0.22 s` `StrikeWhip` extension, snare prey, retract over `0.35 s` while squid backpedals smoothly |
| **`InkDart`** | Nearby `RMB` glass tap (`< 240` u) or Hunter lunge | Bright strobe flash → tight decoy ink release → rapid double-pulse **mantle-first** escape jet across open water | Fins tucked tight; arms swept completely streamlined |

#### Squid Bioluminescence ("Passing-Cloud" Chromatophore Waves)
- **Calm Breathing:** Delicate constellations of tiny lateral photophores glowing softly along the mantle flanks and eye rims.
- **Traveling Passing-Cloud Waves:** Periodic luminous bands (`sin(mantleU * k - wavePhase)`) sweeping head-to-tail (or tail-to-head when reversing), shifting smoothly between primary swatch and palette accent.
- **Sympathetic Shoal Ripples:** When two squids pass within ~220 units, a passing-cloud pulse on one can sympathetically trigger an answering wave across its neighbour.
- **3D Rock Interaction:** Alert and strike flashes emit into **The Sulphur Spires' `BioLights` UBO**, sweeping moving coloured light across the 3D raymarched volcanic spires.

---

### 4.4 Volumetric Ink Cloud Defence (`InkCloud` System)

Triggered when a `RMB` glass tap lands within `~240` world units of a squid or octopus (or on a close predator lunge), gated by a per-creature ink-sac recharge (`28–45 s`) so ink remains a special moment and never muddies the tank.

- **Pseudomorph Decoy → Fluid-Advected Dispersion:**
  - `0.0–0.8 s`: Ejects a dense, compact dark decoy blob roughly the size of the fleeing cephalopod right at its previous position while the animal darts away.
  - `0.8–16 s`: Expands as **10–14 advected fluid puffs** (`pos, vel, radius, density, age, seed`) sheared and carried directly by `sim.current(p)` (including hydrothermal updrafts in *The Sulphur Spires* and user stirring eddies) until completely dissipated.
- **GPU Shader (`world.frag`, material code `400..499`):**
  - Renders FBM-warped dark sepia/indigo-black volumetric wisps with ultra-soft feathered edges (`pow(d, 1.8)` alpha curve) working consistently across **all three biomes**, with subtle backlit bioluminescence scatter on the outer mist.
- **Ecology & Audio Hooks:**
  - Active ink clouds momentarily obscure creatures behind them from Needle Hunter line-of-sight (reusing the existing `cover` visibility mechanic).
  - Soft muffled underwater siphon "whoomph" into `SoundscapeEngine` reverb when firing an ink jet.

---

### 4.5 Active Predation & Ecosystem Balance (Phase 2 — After Movement Is Nailed)

Once every locomotion gait, surface climb, camouflage state, bioluminescence wave, and ink burst feels lifelike, active hunting wires cleanly into the existing `energy` + `cooldown` + larval recycling lifecycle (`stats.captures` / `stats.hatches`):

- **Squid:** Pelagic ambush predator targeting **Lantern Shoal** (and open-water **Glass Shrimp**) when `energy < 0.72` with a `35–55 s` hunt cooldown.
- **Octopus:** Benthic ambush predator targeting **Glass Shrimp** (primary) and low-cruising **Lantern Shoal** with a `40–65 s` hunt cooldown.
- **Anti-Extinction Safeguard:** Cephalopods only initiate hunts when target species counts are healthy (`>= 60%` of group size), preserving a calm, self-sustaining tank forever.

---

### 4.6 Phased Implementation Roadmap (Movement-First!)

1. **Stage 1 — Shared Physics Foundation (`SurfaceHit`, `ArmChain`, `InkCloud`):**
   - Implement `nearestSurface(p, depth)` (seabed, steep rock slope, left/right glass, ice ceiling, open water).
   - Implement the deterministic 14-node active hydrostat `ArmChain` solver (all 6 arm roles + smooth role transitions + reaction force feedback).
   - Implement `InkCloud` advection in `Simulation` + volumetric `inkCloud()` shader in `world.frag` triggered by `tapGlass()`.
   - Register `Species::Squid` and `Species::Octopus` in `speciesCatalog`, **Biome Studio**, and `.tank` serialization.
2. **Stage 2 — Showcase Benthic Octopus Movement & Camouflage (Focus: Nailing All 7 Gaits!):**
   - Soft spring-damped mantle + gravity-leveled horizontal-slit tracking eyes + tapered 8-arm sucker & webbing renderer.
   - Implement and visually tune all core non-hunting gaits first: `BenthicWalk`, `RockClimb`, `GlassClimb` (including upside-down ice ceiling!), `JetSwim`, `ParachuteDrift`, `PerchCamouflage` (adaptive local terrain/plant/obsidian colour + mottled texture + deimatic startle flash), `CuriosityProbe`, and `InkEscape`.
   - Verify with automated movement tests (seabed walking stride, vertical glass climb & release, parachute descent, camouflage blend & startle reveal, ink release on tap).
3. **Stage 3 — Showcase Pelagic Squid Movement & Bioluminescence:**
   - Breathing spline mantle + reversing traveling-wave lateral fins + 8 muscular arms + 2 spatulate tentacles.
   - Implement and tune `FinHover`, `BiDirCruise` (forward & backward without spinning), `MantleJet` (3-beat inhale/jet/coast), `InkDart`, and passing-cloud chromatophore bioluminescence (with `BioLights` integration + neighbour sympathy waves).
   - Verify with automated movement tests (bi-directional glide without pivot spin, 3-beat mantle jet burst-and-coast, ink escape).
4. **Stage 4 — Active Hunting & Acoustic Polish:**
   - Enable Octopus `AmbushCreep` → `WebPounce` and Squid `StalkAlign` → `TentacleStrike` with population safeguards, ink line-of-sight cover, curated Biome Studio defaults, and subtle underwater siphon-jet audio cues.
