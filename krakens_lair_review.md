# The Kraken's Lair: biome review and improvement guide

Biome index `3` (`krakens_lair`). I read the simulation, renderer and shader code, made three offscreen renders, and ran a benchmark against the Sunlit Reef. Everything below is based on that work.

````carousel
![Default 1440×900, seed 42, t=20 s](/home/rab/.gemini/antigravity-cli/brain/3765740f-a42c-4736-99c7-37c0788449e9/scratch/kl.png)
<!-- slide -->
![Left den close-up (--focus 260 860 2.2)](/home/rab/.gemini/antigravity-cli/brain/3765740f-a42c-4736-99c7-37c0788449e9/scratch/kl_den.png)
<!-- slide -->
![Ultrawide 3440×1000](/home/rab/.gemini/antigravity-cli/brain/3765740f-a42c-4736-99c7-37c0788449e9/scratch/kl_wide.png)
<!-- slide -->
![Ultrawide crop: background ridge](/home/rab/.gemini/antigravity-cli/brain/3765740f-a42c-4736-99c7-37c0788449e9/scratch/kl_wide_crop.png)
````

---

## 1. How the biome works now

```mermaid
flowchart LR
    SDF["grottoSDF(p)<br/>simulation.cpp:264"] --> SIM["clearance / nearestSurface /<br/>steerClearDirection / shelter"]
    SIM --> OCT["Octopus FSM<br/>CephMode + depthStage 0..5"]
    SIM --> FISH["Shoal den visits<br/>(inKrakenDen boxes)"]
    SDFG1["sdGrotto2D copy<br/>rock_bake.comp:243"] --> BAKE["G-buffer bake<br/>(only when the camera changes)"]
    SDFG2["sdGrotto2D copy<br/>world.frag:630"] --> FALL["raymarchGrotto fallback"]
    BAKE --> SHADE["shadeGrottoFromGBuffer<br/>(caustics, bio bounce, fog)"]
    BG["background.frag:181<br/>oculus + sunbeams"] --> COMP
    SHADE --> COMP["scene.cpp:2617<br/>Far / GrottoBg / Mid / GrottoFg / Fore"]
```

- **Geometry**: a single 2D SDF made of capsules, smooth-min/max, carved dens and a shared "crag" displacement. The front rock plane is extruded in z, and there is a separate 3D twin-arch ridge in the background.
- **Depth planes**: Far `<0.24`, Mid `0.24–0.46` and Foreground `≥0.46`. Only foreground creatures collide with the rock ([simulation.cpp:735](file:///home/rab/code/Digital_Fish_Tank/src/simulation.cpp#L735-L737)).
- **Octopus**: perch and camouflage, crawling, curiosity probes, ink escapes, and a 6-stage depth-roaming dive through the arches ([simulation.cpp:3745-3977](file:///home/rab/code/Digital_Fish_Tank/src/simulation.cpp#L3745-L3977)).
- **Default roster**: 2×55 shoal, 3 hunters, 7 ribbon worms and 2 octopuses ([simulation.cpp:1347](file:///home/rab/code/Digital_Fish_Tank/src/simulation.cpp#L1347-L1350)).

## 2. What I found

| # | Finding | Evidence |
|---|---|---|
| F1 | **The simulation costs 2.4× the reef.** `sim_ms=2.507` here against `1.037` for Sunlit Reef (RTX 3060 Ti, 300-frame `--benchmark`). | `clearance()` always computes `grottoNormal()` (4 extra SDF calls), even when the rock isn't the nearest surface. A failed probe in `steerClearDirection` can cost about 13×8×5 = 520 SDF calls. |
| F2 | **The SDF is written out three times by hand**: C++, `rock_bake.comp` and `world.frag`. If one copy drifts, octopus arms float or sink into the rock. | [simulation.cpp:264](file:///home/rab/code/Digital_Fish_Tank/src/simulation.cpp#L264-L311), [rock_bake.comp:260](file:///home/rab/code/Digital_Fish_Tank/shaders/rock_bake.comp#L260-L297), [world.frag:630](file:///home/rab/code/Digital_Fish_Tank/shaders/world.frag#L630-L668) |
| F3 | **Layout numbers are copied around** instead of coming from the SDF: den boxes, den mouths, exit points, arch centres, midground hiding spots, and the camouflage "shadow" x-bands. | [2549-2573](file:///home/rab/code/Digital_Fish_Tank/src/simulation.cpp#L2549-L2573), [3545](file:///home/rab/code/Digital_Fish_Tank/src/simulation.cpp#L3545-L3547), [3576-3595](file:///home/rab/code/Digital_Fish_Tank/src/simulation.cpp#L3576-L3595), plus the same values again in `ecosystem_test.cpp` |
| F4 | **Ultrawide stretches the scene.** Capsule ends scale with `W` but the radii are fixed, so on wide screens overhangs turn into long flat slabs, side ledges float free, and the arch ridge becomes a long wall. The far plane is then hidden most of the time. | 3440×1000 render |
| F5 | **Resizing in this biome isn't safe.** `resizeHabitat` remaps x and calls `constrain()`, but it has none of the escape-from-rock fallback in `setBiome`. Perched octopuses and anchored arms keep their old contacts. | [simulation.cpp:1785-1878](file:///home/rab/code/Digital_Fish_Tank/src/simulation.cpp#L1785-L1878) compared with [488-516](file:///home/rab/code/Digital_Fish_Tank/src/simulation.cpp#L488-L516) |
| F6 | **Depth stages 1, 3 and 5 have no timeout.** They only advance when the octopus reaches a location or a depth threshold. | [3758-3975](file:///home/rab/code/Digital_Fish_Tank/src/simulation.cpp#L3758-L3975) |
| F7 | **The rock looks like clay with regular wavy stripes.** These come from the `terrace = sin(qp.y*.045…)` term and the micro-normal fbm. There are no algae, sponges, sand or debris. | Den close-up; [rock_bake.comp sdGrottoFg](file:///home/rab/code/Digital_Fish_Tank/shaders/rock_bake.comp#L307-L321) |
| F8 | **Creatures ignore the cave lighting.** A fish or octopus deep in a den is as bright as one under the oculus. Fish brightness depends only on `depth` ([scene.cpp:326](file:///home/rab/code/Digital_Fish_Tank/src/scene.cpp#L326)). There are no caustics on animals and no shadows. | Den close-up: the octopus glows under the overhang |
| F9 | **Sunbeams stop at the background.** Nothing in the foreground breaks the light, and particles aren't lit by the beams. | [background.frag:204-213](file:///home/rab/code/Digital_Fish_Tank/shaders/background.frag#L204-L213) |
| F10 | **The background ridge is speckled** (raymarch misses at grazing angles), and octopus arms show angular kinks at the tips. | Ultrawide crop; den close-up |
| F11 | **Ribbon worms swim in open water** in a sunlit coastal cave, which looks out of place. Octopuses never hunt; they only graze the nutrient field like everything else. | Renders; [simulation.cpp:4642](file:///home/rab/code/Digital_Fish_Tank/src/simulation.cpp#L4642-L4656) |

---

## 3. Quick wins (under an hour each)

| Change | Where | Effect |
|---|---|---|
| Compute the normal only when the grotto is the new minimum | `clearance()` | Should remove a large share of SDF calls (estimate, not measured) |
| Add a distance-only `rayReach` | `steerClearDirection` | Same as above, with no behaviour change |
| Remove or weaken the `terrace` term and lower the `micro*.52` weight | `rock_bake.comp` | Gets rid of the stripes |
| Refine the hit by bisection on the last step | `bakeGrottoLayer` bg pass | Fixes the ridge speckle |
| Add a `modeTimer` guard to stages 1, 3 and 5 | octopus FSM | No more stuck dives |
| Call `setBiome`'s relocation in `resizeHabitat` | `resizeHabitat` | Safe resizing |

```cpp
// clearance(): lazy normal (same result, roughly 5x fewer SDF evals when rock isn't nearest)
if (biome == 3 && (depth <= 0.f || depth >= .46f)) {
    float g = grottoSDF(p);
    if (g < d) { d = g; normal = grottoNormal(p); }
}
```

---

## 4. Robustness

### R1. One source for the SDF (fixes F2)
**Option A: a shared GLSL include compiled as C++ too.**
1. Move `grottoCrag2D`, `sdCap2G`, `smin/smax` and `sdGrotto2D` into `shaders/grotto_sdf.glsl`, using GLSL syntax only (`vec2`, `length`, `clamp`, `sin`).
2. In C++, add `src/glsl_shim.hpp`: `using vec2 = V2; inline float smin(...)`, plus `max/min/abs` overloads. Then `namespace tank::glsl { #include "../shaders/grotto_sdf.glsl" }`. `vec2(a,b)` works because `V2` is an aggregate (C++20 parenthesised aggregate initialisation).
3. In both shaders, add `#extension GL_GOOGLE_include_directive : require` and `#include "grotto_sdf.glsl"`, and pass `-I ${CMAKE_SOURCE_DIR}/shaders` to `glslc` in `CMakeLists.txt`. Add the `.glsl` file to each shader custom command's `DEPENDS`.
4. Make `Simulation::grottoSDF` a thin wrapper.

**Option B: a CPU-baked SDF texture.** Bake it once (see R2), upload it as `R16F`, and sample it in the shaders. Analytic detail is lost at sub-cell scale, so A is better for exact arm contact.

**Guard test**: extend `--check-gpu`, or add a tiny compute shader, to evaluate `sdGrotto2D` at about 4k sample points and compare against C++ with tolerance `< 0.05`. Fail CI if they drift.

### R2. A baked SDF grid for the simulation (fixes F1)
```cpp
struct SdfGrid {
    int w{}, h{}; float cell{3.f}; std::vector<float> d;
    float at(int x, int y) const { return d[size_t(std::clamp(y,0,h-1)*w + std::clamp(x,0,w-1))]; }
    float sample(V2 p) const {                       // bilinear
        float fx = p.x / cell - .5f, fy = p.y / cell - .5f;
        int x = int(std::floor(fx)), y = int(std::floor(fy)); float tx = fx - x, ty = fy - y;
        return mix(mix(at(x,y), at(x+1,y), tx), mix(at(x,y+1), at(x+1,y+1), tx), ty);
    }
};
// rebuildBiomeStructures(): if (biome == 3) bake grottoGrid with grottoSDFExact over [0,width]x[0,worldH] (parallelFor).
float Simulation::grottoSDF(V2 p) const {
    if (!grottoGrid.d.empty()) { float g = grottoGrid.sample(p); if (g > 10.f) return g; }  // far: grid
    return grottoSDFExact(p);                                                             // near: exact contact
}
```
- 1800×1125 at 3 px is about 225k floats (0.9 MB). Bake it on the worker pool when the biome or width changes. It's read-only during `step()`, so it's thread-safe.
- Also bake a gradient grid, so most `grottoNormal` calls become a single lookup.
- Verify with `--benchmark 300` (target `sim_ms` ≈ reef) and the existing tests in `ecosystem_test.cpp:1499-1660`.

### R3. A `LairLayout` struct (fixes F3)
Build it in `rebuildBiomeStructures()` from the same feature list as the SDF:
```cpp
struct LairDen { V2 interior, mouth, exit; float radius; bool grounded; };
struct LairLayout { std::vector<LairDen> dens; std::array<V2,2> arches; std::vector<V2> midHideouts; };
```
Then replace `inKrakenDen` (the boxes) with `shelter(p) > .6f && grottoSDF(p) < 70`, or a nearest-den test. Replace `mouth`/`exitPt` with `layout.dens[i].mouth/exit`, `krakenArch` with `layout.arches`, and the camouflage `inShadowNook` with the light probe from G4. The tests should read the layout too, not copied constants.

### R4. Aspect-aware geometry (fixes F4)
Define features in **absolute pixels anchored to the edges or the centre**, not as fractions of `W`:
- Edge features (bluff, cliff, ceiling overhangs) use `x = margin` or `x = W - margin`.
- Centre features (arches, central boulders) are offset from `W/2`.
- When `W/H > 2.2`, add more features from a seeded list (a third arch, extra sea stacks, more boulders), the same way coral `colonyCount` scales.
- Pass the feature list to the shaders as a UBO (`struct { vec4 ab; vec4 rkType; } f[32]`). Bake cost doesn't matter because the bake is cached.
- R1 needs to happen first, otherwise you'd be doing this three times.

### R5. Safe resizing and stuck-state watchdogs (fixes F5 and F6)
```cpp
void Simulation::evictFromRock(Creature &c);   // extract the loop from setBiome:489-503
// resizeHabitat(), after the x remap (biome 3):
evictFromRock(c);
if (c.species == Species::Octopus) {
    if (c.cephMode == CephMode::PerchCamouflage && nearestSurface(c.p, c.depth).dist > bodyRadius(c) + 20)
        c.cephMode = CephMode::BenthicWalk;               // its rock moved
    if (clearance(c.destination, n, c.depth) < bodyRadius(c) + 28) c.destination = pickOctoDest(...);
    updateCephalopodArms(c, 1/60.f, true);             // re-seat anchors
}
```
- **Stage timeouts**: in stages 1, 3 and 5, `if (c.modeTimer < -6.f)` either force `depthTarget` and snap the stage, or fall back to stage 2 or 0. `modeTimer` is already set to `14·widthSqrt`.
- **Progress watchdog**: keep `bestDist` per creature. If the distance to `destination` hasn't improved by 20 px in 15 s, pick a new destination. This catches every unforeseen trap.

### R6. Soak and fuzz test
Add a `ecosystem_test` case: 20 simulated minutes at seeds 1..8, with random `tapGlass`/`feed` calls every few seconds, random `resizeHabitat` between 900 and 5760, and live biome switches 3↔others. Assert that:
- all positions and velocities are finite;
- no foreground creature has `grottoSDF < -4` for more than 1 s;
- each octopus visits at least 3 distinct `CephMode`s and doesn't stay in one `depthStage` for more than 90 s;
- `arm.anchored` anchors are within 6 px of the rock.

### R7. Rendering robustness
- **Speckle**: in the `rock_bake.comp` bg pass, accept `d < 1.6 + 0.004*t` (cone tolerance). After the loop, if `d < 8`, take 4 bisection steps between `t-step` and `t`.
- **Low-quality path**: `raymarchGrotto` (no bake pipeline) has its own lighting code that already differs from the baked path. Once R1 lands, share `grottoMaterial()` and `grottoLight()` functions between them.

---

## 5. Graphics

### G1. Rock material with a real sense of place (fixes F7)
All of this goes in `bakeGrottoLayer` in `rock_bake.comp`. It's baked, so it costs nothing per frame.
1. **Strata**: replace the `sin` terrace with domain-warped, slightly tilted bedding: `strata = ridged(noise3(q*vec3(.004,.03,.004)) + warp)`. Use it for albedo bands and a small normal bump, not geometry.
2. **Exposure-driven coverage** (`upFace`, `oculusZone`, `ao`, `shadow`, depth):
   - Sunlit tops get coralline algae (pink/mauve `vec3(.20,.09,.12)`) and turf algae (olive).
   - Overhang undersides with low light get encrusting sponges (orange/yellow blotches from a Worley/cellular mask) and dark-red soft corals.
   - Den interiors stay bare and dark, with a few white barnacle and tube-worm specks (high-frequency hash dots).
   - The floor gets sand fill in concavities: where `n.y < -.8` and the curvature (Laplacian of the SDF) is positive, blend in a pale sand albedo with ripple marks `sin(dot(xz, dir)*.08 + noise)`.
3. Store a **material ID** in `rockMat.a`, or a spare channel, so `shadeGrottoFromGBuffer` can give wet rock a specular sheen and sand a softer caustic response.

### G2. Living rock decorations (sessile life)
Add `std::vector<LairDecor> decor` (anemones, urchins, feather-duster worms, kelp tufts, sea fans, shells) built in `rebuildBiomeStructures()`:
- **Placement**: Poisson-disc samples projected onto the SDF surface with the existing `sampleRockPt` pattern ([simulation.cpp:1216](file:///home/rab/code/Digital_Fish_Tank/src/simulation.cpp#L1216-L1232)). Choose the type by surface normal and light: urchins on the floor, anemones on sunlit ledges, fan worms on walls, kelp tufts near the oculus.
- **Rendering**: reuse the coral and plant mesh code in `scene.cpp` (the `Sway`, `CoralColony` and `Plant` paths), and cache them as static vertices the way `StaticCoral` is cached.
- **Behaviour tie-in**: a feather-duster worm or anemone has `retract ∈ [0,1]`. It goes to 1 when any creature is within 40 px, or a tap lands within 200 px, and recovers over about 4 s. It's cheap, very satisfying, and responds to the user.

### G3. Volumetric god rays occluded by rock (fixes F9)
1. Add a half-resolution "light occlusion" pass: write 1 where there's water and 0 where `rockGeo.a > .5` or the foreground ceiling is.
2. Do a radial blur toward the sun's screen position (`0.51W, -0.09H`), 24–48 taps, in the style of GPU Gems 3 ch. 13. Animate the decay slowly with `t`.
3. Add the result in `composite.frag`, gated on `p.biome.x == 3`. This needs one more sampler binding; alternatively, write the shafts into the existing bloom chain.
4. **Dust in the beams**: in the marine-snow draw, multiply mote alpha by a CPU-side shaft term, `shaftAt(p)`, using the same analytic fan as in `background.frag`. That makes particles sparkle only inside the beams.

### G4. A cave light probe for creatures (fixes F8)
```cpp
// simulation: cheap ambient-light term, using the baked grid from R2
float Simulation::lairLight(V2 p, float depth) const {
    float rockOcc = clamp(1.f - grottoSDF(p) / 90.f);                          // near rock = darker
    float oculus  = std::exp(-std::pow(std::abs(p.x / width - .5f) / .52f, 2.2f));
    float sky     = mix(.35f, 1.f, oculus) * mix(1.f, .55f, clamp(p.y / worldH));
    return clamp(sky * (1.f - .65f * rockOcc * shelter(p)), .18f, 1.f);
}
```
- In `scene.cpp`, multiply the body and fin colour by `lairLight` for every species in biome 3. Also use it to drive octopus `envCol` in place of the x-band heuristic (F3).
- **Caustics on animals**: pass world xy into the creature fragment path (it's already available as `uv` for coded draws), and add `grottoCaustics(xy, t) * lairLight * upFacing` on body sprites.
- **Fog for every mid-plane animal**: extend the octopus-only `depthFog` and perspective scaling ([scene.cpp:842](file:///home/rab/code/Digital_Fish_Tank/src/scene.cpp#L842-L847), [simulation.cpp:68](file:///home/rab/code/Digital_Fish_Tank/src/simulation.cpp#L68-L71)) to all species with `depth < .46` in biome 3.

### G5. Contact and cast shadows on rock
For each foreground creature with `grottoSDF(p) < 80`, emit a soft dark ellipse offset along the projected sun direction, as a new tint code (for example `-545`). In `world.frag`, that code samples `texelFetch(rockGeo, px).a` and darkens only where there's rock. Alpha is `(1 - sdf/80) * 0.35`. Draw it in its own item after `GrottoForeground` and before the foreground animals.

### G6. Floor detail and sediment
Reuse the whale-fall `SiltPuff` / `disturbSilt` system on the lair's sand patches (G1). Octopus jet launches, hunter strikes and landings kick up sand that settles. Add procedural shell and pebble decorations (G2), and a "midden" of shells at each octopus's home den (B2).

### G7. Living light
- **Cloud shadows**: a global `sunIntensity(t)` from slow 1D noise (dips of 20–40% over 10–30 s), applied to the caustic amplitude, shaft strength and `lairLight`. It's cheap and makes the scene feel outdoors.
- **Optional time of day** from the system clock (setting `lairDaylight: live|noon|dusk|night`). It tints the oculus and shafts, and at night switches to moonlight plus more bioluminescence. This feeds B3.
- **Surface**: add a refracted Snell's window with a distorted sky gradient and an occasional passing surface wave crest across the oculus in `background.frag`.

### G8. Octopus rendering polish (fixes F10)
- Resample the arm polyline through a Catmull-Rom spline, at 2–3× the node count, before building the tapered strip. That removes the kinks at the tips.
- Draw suckers (small pale discs) along the inner side of the curl when `role == CurledProbe` or `AnchorStep`.
- When `camoBlend > .6`, add **papillae**: perturb the mantle outline radius with noise to give a bumpy silhouette that blends into rock.
- Give the octopus a horizontal-slit pupil that tracks `gazeTarget`, if it doesn't already.

---

## 6. Behaviour

### B1. Octopus ambush hunting (fixes F11)
Add `CephMode::StalkPounce`. `ArmRole::WebSpread` and `webSpread` already exist.
1. **Trigger**: during `PerchCamouflage` with `camoBlend > .7`, look for a shoal fish within 110 px, with `fear < .2`, roughly in front of the octopus. Use the spatial `grid`, as hunters do.
2. **Stalk** (1–3 s): creep toward it at 8–12 px/s, keeping camouflage on. Skin "passing clouds", a travelling dark band using `wavePhase`, can mesmerise the prey.
3. **Pounce**: jet impulse toward the prey; arms switch to `WebSpread` with `webSpread → 1`, and the mantle balloons over the fish.
4. **Resolve**: success chance `p = .35 * (1 - prey.fear) * align`. On success, reuse the hunter capture path (`caught`, `stats.captures++`, prey `cooldown`/respawn). Either way, alarm nearby fish and give the octopus a cooldown of 40 s or more.
5. **Fish counter-behaviour**: when a fish passes within 150 px of a camouflaged octopus, it has a 2%/s chance to spot it and set `alarmStrength`. A small school then "mobs" it from a distance, the predator inspection seen on real reefs.

### B2. Home dens and gardening
- On spawn, each octopus claims `homeDen` (the nearest free `LairDen` from R3).
- When energy is low, at the end of an exploration bout, or after an ink escape, it prefers going home. Rest happens in the den with arms tucked and only the eyes showing (`ArmRole::TuckCamo`).
- Every so often it carries a "shell" decoration (G2) from the floor to the den mouth using a `CurledProbe` arm, building a visible midden. A peer is challenged at the den with a brief dark-colour display (`flashEnergy`, darkened skin) before one of them yields. This replaces the current id-based yield rule in [3722-3743](file:///home/rab/code/Digital_Fish_Tank/src/simulation.cpp#L3722-L3743).

### B3. Day/night activity cycle (needs G7)
Scale `restScale`, the hunting trigger rate and exploration probability by light level. Octopuses are most active at dusk and dawn; shoals tighten (switch to `SchoolingProfile::Tight` behaviour) and sink toward cover at dusk; hunters patrol more in low light.

### B4. "The Kraken" visitor event
The biome name is a promise worth keeping. Reuse the `DeepVisitor` machinery (biome 6, [simulation.cpp:446-456](file:///home/rab/code/Digital_Fish_Tank/src/simulation.cpp#L446-L456), `triggerEasterEgg`):
- Every 15–30 minutes, a colossal tentacle silhouette slides past behind the arch windows in the far plane (draw it before `GrottoBackground`), or a giant eye slowly opens in one arch.
- Reactions: shoals bolt toward the foreground and dens, hunters freeze, octopuses ink and flatten, and the light dims.
- Generalise the `triggerEasterEgg` guard from `biome != 6` to a per-biome visitor table, and add a matching audio sting.

### B5. Light- and shelter-driven shoal behaviour
Replace the den-visit boxes with field-driven rules that use `lairLight` (G4) and `shelter`:
- Calm fish slightly prefer bright water near the oculus (plankton).
- Alarmed fish prefer `shelter` and dark water, so a tap or a Kraken pass makes the school pour into the crevices rather than scatter randomly.
- Feeding overrides both.

This also makes the custom code at [2549-2593](file:///home/rab/code/Digital_Fish_Tank/src/simulation.cpp#L2549-L2593) unnecessary.

### B6. Rock-using species
- **Ribbon worms become benthic** in this biome: crawl along `nearestSurface` contours (as the octopus `BenthicWalk` does) and withdraw into crevices when touched. Or drop them from the default roster.
- **Eelpout as a moray stand-in**: let `Species::Eel` adopt a den, keep its body hidden with only the head showing at the mouth, and lunge at fish that pass close. Most of the work is a new `EelMode::Lurk` state plus drawing order.
- **Crabs** (new species): benthic scuttlers on the floor and ledges, and octopus prey (B1). They'd be cheap to animate with IK legs.

### B7. Wave surge through the cave
Add a periodic coastal surge to `buildFlow()` / `current()` for biome 3, for example `surge = A*sin(2π t / 9s) * mask(x,y)`, strongest near the oculus and the arch openings. Effects:
- Particles, decorations (G2) and fish drift back and forth together.
- Octopuses grip harder at the surge peak (more anchored arms, less mantle motion).
- Fish face into the flow while holding station.

### B8. Interactions
- **Feed near rock**: an octopus within 300 px enters `CuriosityProbe` and extends a single arm (IK target = the food mote) to "steal" it, then retracts.
- **Tap**: decorations retract (G2), fish pour into dens (B5), and an octopus close to a den bolts into it instead of fleeing into open water.

---

## 7. Suggested order of work

```mermaid
flowchart LR
    A["Quick wins<br/>(sec. 3)"] --> B["R1 shared SDF<br/>+ GPU parity test"]
    B --> C["R2 SDF grid<br/>R3 LairLayout"]
    C --> D["R4 aspect-aware<br/>geometry"]
    C --> E["G4 light probe<br/>B5 shelter shoals"]
    A --> F["G1 rock material<br/>G3 god rays"]
    E --> G["B1 hunting, B2 dens<br/>G2 sessile life"]
    F --> H["G7 living light<br/>B3 day/night, B4 Kraken"]
    C --> I["R5/R6 watchdogs<br/>+ soak test"]
```

| Priority | Items | Why |
|---|---|---|
| 1 | Quick wins, R1, R5, R6 | Cheap, and they lower the risk of everything that comes after |
| 2 | R2, R3, G1, G3, G4 | The biggest visual gain for the effort, and they clean up the hacks |
| 3 | B1, B2, B5, G2, G5 | Turn the showcase into an ecosystem |
| 4 | R4, G7, B3, B4, B7, B6 | Larger features with signature moments |

> [!TIP]
> Use the existing headless tools to verify each step: `--render` with `--focus` for before/after captures, `--benchmark 300` for `sim_ms`/`gpu_ms`, and `ecosystem-test` for behaviour regressions. Adding a 3440-wide capture to CI would catch F4-type regressions.
