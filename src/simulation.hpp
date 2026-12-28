#pragma once
#include "math.hpp"
#include "shipwreck.hpp"
#include "whale_mesh.hpp"
#include "voyage.hpp"
#include <array>
#include <functional>
#include <string_view>
#include <vector>
namespace tank {
constexpr float worldW = 1800, worldH = 1125;
float reefFloorY(float x, float width);
constexpr int fieldW = 120, fieldH = 75;
// Biome 0: The Luminous Deep — off-axis perspective receding 3D abyssal seafloor.
constexpr float deepEyeY = 235.f, deepEyeZ = 1520.f, deepBed = 948.f;
constexpr float deepZ(float depth) { return -540.f + depth * 820.f; }
constexpr float deepFloorAtZ(float z) { return deepEyeY + (deepBed - deepEyeY) / (1.f - z / deepEyeZ); }
constexpr float deepScaleAtZ(float z) { return 1.f / (1.f - z / deepEyeZ); }
// Exaggerate the apparent range of free swimmers relative to the shallow
// seabed projection so distant adults read as distant even at tank scale.
constexpr float deepSwimmerScale(float depth) {
    return deepScaleAtZ(deepZ(depth)) * (.39f + .68f * depth);
}
// The Sulphur Spires perspective camera matches rock_bake.comp / world.frag:
// eye at z = -1550, primary vents near z = 0, distant broken ridge around z = +320.
// Positive Z recedes deeper into the abyss; normalized depth increases toward the glass.
constexpr float spireEyeZ = 1550.f;
constexpr float spireZ(float depth) { return 280.f - depth * 425.f; }
constexpr float spireScaleAtZ(float z) { return spireEyeZ / std::max(600.f, spireEyeZ + z); }
constexpr float spireSwimmerScale(float depth) {
    return spireScaleAtZ(spireZ(depth)) * (.50f + .56f * depth);
}
constexpr float spireSquidScale(float depth) {
    float d = depth < 0.f ? 0.f : depth > 1.f ? 1.f : depth;
    return spireScaleAtZ(spireZ(depth)) * (.62f + .44f * d);
}
constexpr float spireShrimpScale(float depth) {
    float d = depth < 0.f ? 0.f : depth > 1.f ? 1.f : depth;
    return spireScaleAtZ(spireZ(depth)) * (.62f + .36f * d);
}
inline float distantSpireX(float worldWidth, float seed) {
    return worldWidth * (.245f + .035f * std::sin(seed * .73f + 1.1f));
}
enum class Species { Shoal, Medusa, Hunter, Ribbon, Shrimp, Squid, Octopus, Angelfish, Lyretail, Eel, Sardine, Snook };
constexpr bool deepFish(Species species) {
    return species == Species::Shoal || species == Species::Hunter || species == Species::Snook;
}
constexpr int speciesCount = 12;
constexpr std::array<std::string_view, speciesCount> speciesNames = {
    "LANTERN SHOAL", "VEIL MEDUSA", "NEEDLE HUNTER", "RIBBON WORM",      "GLASS SHRIMP",
    "VESPERA SQUID", "REEF OCTOPUS", "EMPEROR ANGEL", "SUNBURST LYRETAIL", "GHOST EELPOUT",
    "SILVER SARDINE", "MANGROVE SNOOK"};
constexpr std::array<Color, speciesCount> speciesColors = {
    Color{.22f, .94f, .72f}, Color{.63f, .48f, 1},    Color{1, .61f, .27f},
    Color{.98f, .38f, .58f}, Color{.48f, .8f, .78f},  Color{.68f, .92f, 1.f},
    Color{.96f, .54f, .34f}, Color{.24f, .62f, 1.f},  Color{1.f, .52f, .30f}, Color{.52f, .78f, 1.f},
    Color{.72f, .88f, 1.f},  Color{.74f, .78f, .50f}};
enum class FishModel { Lantern, Reef, Sardine };
constexpr std::array<std::string_view, 3> fishModelNames = {"LANTERN", "REEF FISH", "SARDINE"};
constexpr std::array<std::string_view, 3> fishModelKeys = {"lantern", "reef", "sardine"};
enum class SchoolingProfile { Natural, Tight, Ripple, Loose };
constexpr std::array<std::string_view, 4> schoolingNames = {"NATURAL", "TIGHT", "RIPPLE", "LOOSE"};
constexpr std::array<std::string_view, 4> schoolingKeys = {"natural", "tight", "ripple", "loose"};
enum class DepthPreference { Natural, Near, Mid, Far, Roaming };
constexpr std::array<std::string_view, 5> depthNames = {"NATURAL", "NEAR", "MID", "FAR", "ROAMING"};
constexpr std::array<std::string_view, 5> depthKeys = {"natural", "near", "mid", "far", "roaming"};
constexpr bool supportsDepthPreference(int biome, Species species) {
    if (biome == 0 || biome == 1)
        return deepFish(species) || species == Species::Medusa || species == Species::Shrimp;
    if (biome == 2)
        return deepFish(species) || species == Species::Shrimp || species == Species::Squid;
    if (biome == 6)
        return deepFish(species) || species == Species::Shrimp || species == Species::Squid;
    if (biome == 7)
        return species == Species::Snook;
    return false;
}
struct SpeciesSpec {
    Species species;
    std::string_view key;
    std::string_view name;
    std::string_view shortName;
    std::string_view groupLabel;
    int minCount, maxCount, defaultCount;
    float minSize, maxSize, defaultSize;
    bool supportsSchooling;
    int defaultColorSlot;
};
constexpr std::array<SpeciesSpec, speciesCount> speciesCatalog = {{
    {Species::Shoal, "shoal", "LANTERN SHOAL", "SHOAL", "SHOAL SIZE", 8, 80, 32, .6f, 1.5f, 1.f, true, 0},
    {Species::Medusa, "medusa", "VEIL MEDUSA", "MEDUSA", "GROUP SIZE", 1, 12, 2, .7f, 1.45f, 1.f, false, 1},
    {Species::Hunter, "hunter", "NEEDLE HUNTER", "HUNTER", "GROUP SIZE", 1, 6, 2, .75f, 1.45f, 1.f, false, 2},
    {Species::Ribbon, "ribbon", "RIBBON WORM", "RIBBON", "GROUP SIZE", 2, 16, 6, .7f, 1.45f, 1.f, false, 3},
    {Species::Shrimp, "shrimp", "GLASS SHRIMP", "SHRIMP", "COLONY SIZE", 4, 24, 10, .65f, 1.20f, 1.f, false, 4},
    {Species::Squid, "squid", "VESPERA SQUID", "SQUID", "GROUP SIZE", 1, 6, 2, .60f, 2.60f, 1.f, false, 5},
    {Species::Octopus, "octopus", "REEF OCTOPUS", "OCTOPUS", "GROUP SIZE", 1, 3, 1, .75f, 1.4f, 1.f, false, 1},
    {Species::Angelfish, "angelfish", "EMPEROR ANGEL", "ANGEL", "GROUP SIZE", 1, 8, 4, .8f, 1.45f, 1.f, false, 3},
    {Species::Lyretail, "lyretail", "SUNBURST LYRETAIL", "LYRETAIL", "GROUP SIZE", 1, 8, 4, .8f, 1.45f, 1.f, false, 1},
    {Species::Eel, "eel", "GHOST EELPOUT", "EELPOUT", "GROUP SIZE", 1, 6, 2, .7f, 1.4f, 1.f, false, 4},
    {Species::Sardine, "sardine", "SILVER SARDINE", "SARDINE", "SHOAL SIZE", 2000, 16000, 9600,
     .65f, 1.4f, 1.f, true, 0},
    {Species::Snook, "snook", "MANGROVE SNOOK", "SNOOK", "GROUP SIZE", 1, 6, 2, .65f, 1.65f, 1.f, false, 3},
}};
inline const SpeciesSpec &speciesSpec(Species s) {
    return speciesCatalog[size_t(s)];
}
struct BiomeSpec {
    std::string_view key;
    std::string_view name;
    std::string_view subtitle;
    std::string_view soundscape;
    int defaultPalette;
    bool available;
};
constexpr int silverTide = 8;
constexpr int openVoyage = 9;
constexpr int shipwreckBiome = 10;
constexpr bool isDirected3dBiome(int b) { return b == openVoyage || b == shipwreckBiome; }
constexpr std::array<BiomeSpec, 11> biomes = {{
    {"luminous_deep", "The Luminous Deep", "Where sunlight gives out, the water makes its own.",
     "Distant calls and bronze", 0, true},
    {"subglacial_vault", "The Subglacial Vault", "Singing ice above, still polar water underneath.",
     "Singing glass and shifting ice", 3, true},
    {"sulphur_spires", "The Sulphur Spires", "Stone stacks breathing mineral ash into freezing dark.",
     "Pressure, gas and low reeds", 4, true},
    {"krakens_lair", "The Kraken's Lair", "Vaulted stone, borrowed daylight, and dens lined with shells.",
     "Bowed strings and stone echoes", 0, true},
    {"sunlit_reef", "The Sunlit Reef", "Bright coral terraces, stitched together by falling light.",
     "Singing glass and marimba ripples", 2, true},
    {"kelp_forest", "The Kelp Forest", "Slow swell through towering blades, cut by narrow shafts of sun.",
     "Fronds, hollow knocks and bamboo", 5, true},
    {"whale_fall", "The Whale Fall", "Long after the song has ended, the bones still feed the dark.",
     "Deep bone resonance and distant calls", 0, true},
    {"mangrove_roots", "The Mangrove Roots", "Young shoals slip between the roots in pools of amber light.",
     "Rain, distant birds and tidal wash", 5, true},
    {"silver_tide", "The Silver Tide", "Thousands of sardines turn together in the open sea.",
     "Passing water and singing glass", 3, true},
    {"open_voyage", "The Open Voyage", "Follow a green sea turtle across an endless reef.",
     "Contrabass flute, handpan and passing water", 3, true},
    {"shipwreck", "The Shipwreck", "Sunken iron in deep blue water, patrolled by sharks.",
     "Deep hull resonance, swell and reef crackle", 3, true},
}};

// Horizontal offset from the centre of the moving fan in mangroveWater.
inline float mangroveSunPath(V2 p, float width, float opening, float t) {
    float sun = opening + .09f + .009f * std::sin(.61f * t) + .005f * std::sin(1.27f * t);
    return p.x / width - sun + (.28f + .031f * std::sin(.71f * t) + .018f * std::sin(1.09f * t)) * p.y / worldH;
}
// Slow passing-cloud modulation (~3.5 min period): 1.0 peak down to 0.50 and back.
inline float mangroveSunBreath(float t) {
    float wave = .5f + .5f * std::cos(t * .0295f + .35f * std::sin(t * .013f));
    return .50f + .50f * wave;
}
struct PropRoot {
    struct Node {
        V2 p;
        float radius;
    };
    std::vector<Node> nodes;
    float depth;
    bool grounded;
};
struct MangroveLeaf {
    V2 p;
    float phase, depth, settled;
    uint32_t key;
    V2 prevP{};
    float prevPhase{};
    bool hasPrev{};
};
struct Kelp {
    static constexpr int segments = 30;
    uint32_t seed{};
    float depth{}, height{}, lean{}, scale{};
    std::array<V2, segments + 1> nodes{};
    std::array<float, segments + 1> bend{};
    V2 atHeight(float y) const;
};
struct CreatureGroup {
    uint32_t id{};
    Species species{};
    int count{};
    int colorSlot{};
    float sizeGuide{1};
    SchoolingProfile schooling = SchoolingProfile::Natural;
    FishModel fishModel = FishModel::Lantern;
    DepthPreference depthPreference = DepthPreference::Natural;
    bool operator==(const CreatureGroup &) const = default;
};
enum class FishGait { Forage, Coast, Dart };
enum class EelMode { Cruise, Descend, Rest, Crawl, Rise, Approach, Explore, Glide };
constexpr float eelSegment = 8.5f;
constexpr float spireForeground = .56f;
enum class ReefMode { Cruise, ApproachCoral, Browse, Follow };
enum class SurfaceKind { None, Seabed, RockSlope, LeftGlass, RightGlass, IceCeiling, CaveCeiling };
struct SurfaceHit {
    V2 point{};
    V2 normal{0, -1};
    SurfaceKind kind = SurfaceKind::None;
    float dist{1e6f};
};
enum class ArmRole { Streamline, CurledProbe, AnchorStep, WebSpread, TuckCamo, StrikeWhip };
struct ArmChain {
    static constexpr int nodes = 14;
    std::array<V2, nodes> pos{}, prev{};
    V2 anchorPos{}, anchorNormal{0, -1}, stepStart{}, stepTarget{};
    float length{70.f}, stepPhase{1.f}, curlBias{0.f}, stiffness{.25f};
    bool anchored = false;
    bool isTentacle = false;
    ArmRole role = ArmRole::Streamline;
};
enum class CephMode {
    // Squid gaits
    FinHover,
    BiDirCruise,
    MantleJet,
    InkDart,
    // Octopus gaits
    BenthicWalk,
    RockClimb,
    GlassClimb,
    JetSwim,
    ParachuteDrift,
    PerchCamouflage,
    CuriosityProbe,
    InkEscape
};
struct Filament {
    std::array<V2, 20> position{}, previous{};
    float length{};
};
struct BellDent {
    V2 normal{}; // Outward in the bell's own coordinate system.
    float edge{}, depth{};
    V2 apply(V2 point) const;
};
struct Creature {
    V2 p, v;
    float angle{}, phase{}, size{}, baseSize{1}, depth{}, energy{.8f}, activity{}, fear{}, density{}, age{},
        cooldown{};
    uint32_t id{}, groupId{};
    Species species{};
    int target = -1;
    uint32_t chaseTargetId{}; // Detect indices reassigned by live roster edits.
    V2 destination{};
    float rest{}, stroke{};
    V2 bellDrift{}; // Skirt lean and fullness during the glide.
    BellDent bellDent{};
    float bellLightAge{30.f}, bellLightPeak{}, veilPitch{};
    bool swimming = false;
    float angularVelocity{}, swimDrive{1}, locomotionClock{}, desiredSpeed{30}, turnAngle{};
    float bodyPitch{};
    float bodyYaw{}, yawVelocity{}, turnStartYaw{}, turnElapsed{1}, turnDuration{.46f};
    bool facingLeft = false;
    uint32_t decisions{};
    V2 feedingCentre{};
    float feedingExcitement{}, feedingMemory{};
    V2 evasionDirection{};
    float evasionMemory{};
    float hideTime{};
    float alarmAge{10.f}, alarmStrength{};
    FishGait gait = FishGait::Forage;
    EelMode eelMode = EelMode::Cruise;
    float eelHomeDepth{}, exploreIn{}, ribProgress{};
    int ribDirection{1};
    std::array<float, 24> eelZ{}; // World Z of each projected trail point.
    ReefMode reefMode = ReefMode::Cruise;
    float veilLift{};
    float siltCooldown{};
    float whaleGlow{}; // Shared by the animal, its reflected light and nearby bone worms.
    int bonePatch{-1};
    float bonePickTimer{}, boneShiftOffset{};
    float snookBank{};
    bool followAbove{};
    // Showcase cephalopod state (active hydrostat arms, soft mantle, camouflage & bioluminescence).
    CephMode cephMode = CephMode::FinHover;
    float modeTimer{}, restPigment{}, inkCooldown{}, jetPhase{};
    float perchLean{}; // Signed mantle tilt chosen once per rest, in radians.
    float mantleInflation{}, mantleSquash{}, mantleAngle{}, mantleAngVel{};
    float finWavePhase{}, camoBlend{}, flashEnergy{}, wavePhase{}, webSpread{};
    float camoGoal{1.f}, skinPlayTimer{9.f}, skinPlayEnergy{};
    int skinPlaySlot{2};
    float chromaRippleDir{1.f}, chromaCooldown{};
    uint32_t partnerId{};
    bool jetPuffFired = false;
    // Squid 3D yaw-reversal & longitudinal roll state (mostly side-on with occasional gentle tips).
    float squidYaw{}, squidYawVel{}, squidTurnDir{1.f}, squidYawAxis{}, squidYawTargetAxis{}, squidRoll{};
    bool squidYawTurning = false, squidLoopTurn = false;
    V2 squidSteerDir{-1.f, 0.f};
    Color camoColor{.08f, .12f, .14f};
    V2 gazeTarget{};
    SurfaceKind surfaceKind = SurfaceKind::None;
    V2 surfaceNormal{0, -1};
    int wallClimbDir{1};
    bool squidBackward = false;
    // Depth increases towards the eye. The lair and the deep have different projections.
    float projection{1.f}, depthHold{};
    float depthTarget{.75f}, depthVel{}, zFacing{};
    int depthStage{};
    std::vector<ArmChain> arms;
    std::vector<Filament> filaments;
    std::vector<Filament> oralArms;
    std::array<V2, 24> trail{};
};
// A shared clock for mantle expansion and the delayed skin response.
// A little variation in rate keeps neighbours from breathing in unison.
inline float octopusBreathPhase(const Creature &c, float time) {
    float phase = random01(c.id * 277u) * 2.f * pi;
    return phase + time * (1.02f + .22f * random01(c.id * 109u)) + .48f * std::sin(time * .17f + phase);
}
struct InkPuff {
    V2 p{}, v{};
    float radius{18.f}, density{1.f}, seed{};
};
struct InkCloud {
    static constexpr int puffCount = 12;
    std::array<InkPuff, puffCount> puffs{};
    V2 origin{};
    float age{}, duration{15.f}, depth{.6f};
    uint32_t seed{};
};
// Negative age is quiet time remaining before the next crossing.
struct DeepVisitor {
    uint32_t key{};
    float age{}, duration{};
    bool passing() const { return age >= 0 && age < duration; }
};
// Start partway into the first cooldown so short sessions and biome cycling
// still have a fair chance of catching a visitor early, while keeping a calm
// lead-in at launch.
inline DeepVisitor randomInitialWait(DeepVisitor v, uint32_t key, float minLead = 20.f) {
    float fullWait = std::max(0.f, -v.age);
    float floorWait = std::min(minLead, fullWait);
    v.age = -mix(floorWait, fullWait, random01(key));
    return v;
}
// Project the same shell for rendering, fish avoidance and contact with the kelp.
struct TurtlePass {
    V3 centre, forward;
    float bank{}, size{}, phase{};
    V2 p;
    float depth() const { return .5f + centre.z / 1100.f; }
    float reach() const { return size * 1580.f / (1580.f - centre.z); }
};
struct NurseryVisitor {
    static constexpr int spineStep = 3, pivot = 105, tail = 282;
    static constexpr float bodyScale = .53f, margin = 120.f;
    uint32_t key{};
    float age{-1.f}, progress{}, y{}, targetY{}, depth{.51f};
    float speed{}, drive{}, phase{}, yaw{}, pitch{}, bank{}, thrust{};
    uint8_t style{};
    float focusX{.47f}, entryDepth{.51f}, exitDepth{.51f};
    bool passing() const { return age >= 0.f; }
    float facing() const { return key & 1 ? 1.f : -1.f; }
    float scale() const { return bodyScale * (.44f + .72f * depth); }
    float wave(float s) const { return std::sin(phase - (5.3f / 240.f) * s); }
    float bend(float s) const {
        float flex = clamp((s - 56.f) / 210.f);
        return (.052f + .90f * flex * flex) * (.14f + .87f * drive) * wave(s);
    }
    float tailOffset() const;
};
struct LairDen {
    enum class Phase { Away, Returning, Tending };
    static constexpr float pickup = 2.4f, carryDuration = 2.6f, finish = pickup + carryDuration + 1.6f;
    Phase phase{};
    uint32_t owner{}, visits{};
    V2 floor{}, normal{};
    std::array<V2, 7> sites{}; // Three scattered shells, four places in the collection.
    std::array<int, 3> slots{0, 1, 2};
    float timer{};
    int shell{}, goal{}, arm{};
    bool available{};
    V2 shellPosition(int i) const;
    bool carrying() const {
        return phase == Phase::Tending && timer >= pickup && timer < pickup + carryDuration;
    }
};
struct SiltGrain {
    V2 p, v;
    float weight{};
    float z{};
};
// Group grains from a single kick for draw ordering and a bounded particle budget.
struct SiltPuff {
    std::array<SiltGrain, 64> grains{};
    size_t count{};
    float depth{}, duration{}, age{}, grainScale{1.f};
};
// 3D bed-shear impulse feeding the volumetric Whale Fall sediment field.
struct SiltImpulse {
    float x{}, y{}, z{};
    float vx{}, vy{}, vz{};
    float radius{24.f};
    float density{1.f};
    float swirl{};
    float startTime{}, endTime{};
};
struct SiphonPuff {
    V2 p{}, v{}, axis{1.f, 0.f};
    float age{}, duration{1.15f}, radius{10.f}, depth{.6f};
    Color color{.55f, .88f, 1.f};
};
struct FieldCell {
    float food{}, scent{};
};
struct FeedingBloom {
    V2 p;
    float age{};
    struct Grain {
        V2 p, impulse;
    };
    std::array<Grain, 32> grains{};
};
struct GlassTap {
    V2 p;
    float age{};
    float radius() const { return 8.f + age * 220.f; }
};
struct Drifter {
    V2 p;
    float age{}, lifetime{}, depth{};
    uint32_t generation{};
    float illumination{};
    float lightR{}, lightG{}, lightB{};
    V2 prevP{};
    bool hasPrev{};
    float opacity(float width) const {
        float edge = std::min({p.x, width - p.x, p.y, worldH - p.y});
        return clamp(std::min(age, lifetime - age) * .6f) * clamp(edge / 22.f);
    }
};
struct Sway {
    float stem{}, tip{};
};
struct Plant {
    float x, height, phase, depth;
    int type;
    uint32_t genome{};
    float width{1}, lean{};
    Sway sway{};
};
struct CoralColony {
    float x{}, y{}, scale{1.f}, depth{.5f};
    int type{};       // 0 = Staghorn (Acropora), 1 = Cauliflower (Pocillopora), 2 = Plate Rosette, 3 = Sea Fan
    int colorIndex{}; // Vibrant tropical reef colour family
    uint32_t genome{};
    float lean{};
    bool foreground = false;
    Sway sway{};
};
struct Rock {
    V2 p;
    float radius, stretch;
    uint32_t seed;
};
struct VentOrifice {
    V2 p;
    float radius{14}, strength{1};
    bool intermittent = false;
};
struct Chimney {
    V2 base;
    float height{260}, baseWidth{78}, topWidth{28}, lean{}, depth{.5f};
    uint32_t seed{};
    bool background = false;
    std::array<VentOrifice, 4> vents{};
    int ventCount{};
};
// Strong ledge and den camouflage can settle as low as .82. Let the
// surrounding colour take over completely by then, including reflected light.
inline float octopusBaseWeight(float camoBlend) {
    float visible = 1.f - clamp(camoBlend / .82f);
    return visible * visible;
}
inline float spireShrimpZ(const Creature &c) {
    float zBase = spireZ(c.depth);
    auto ease = [](float v) {
        float t = clamp(v);
        return t * t * (3.f - 2.f * t);
    };
    if (c.depthStage == 1)
        return mix(zBase, 295.f, ease((spireForeground - c.depth) / .30f));
    if (c.depthStage == 2)
        return mix(zBase, 462.f, ease((spireForeground - c.depth) / .44f));
    if (c.depthStage == 3)
        return mix(zBase, 390.f, ease((spireForeground - c.depth) / .38f));
    return zBase;
}
// Intermittent light for the vent plumes, cavern and reef. Whale Fall
// uses the slower glow stored on each creature.
inline float hadalLuminescence(const Creature &c, float simTime, uint32_t simSeed) {
    if (c.species == Species::Octopus) {
        // Camouflaged resting octopus stays stealthy dark; deimatic flashes flare vividly.
        return clamp(c.flashEnergy * 1.15f + octopusBaseWeight(c.camoBlend) * (.18f + .35f * c.activity));
    }
    if (c.species == Species::Squid) {
        float wave = .5f + .5f * std::sin(c.wavePhase);
        float chroma = c.skinPlayEnergy > .01f ? std::sin(clamp(c.skinPlayEnergy) * pi) : 0.f;
        return clamp(.20f + .34f * wave * wave + c.flashEnergy * .45f + chroma * .32f + c.activity * .28f);
    }
    uint32_t bh = hash(c.id * 919u + simSeed * 37u);
    float period = 13.f + random01(bh + 1) * 14.f;
    float ph = std::fmod(simTime / period + random01(bh + 2), 1.f);
    if (ph < 0)
        ph += 1.f;
    float gate = std::sin(clamp((ph - .15f) / .14f) * pi);
    float bioPulse = gate * gate * gate;
    float reactive = clamp(c.activity * .85f + c.fear * .95f + c.feedingExcitement * .85f);
    return clamp(std::max(bioPulse, reactive * reactive * .9f));
}
struct BellStroke {
    float contraction, jet;
};
BellStroke medusaStroke(float phase);
struct MedusaBell {
    float width, height, rimStroke, lean, pitchSin, pitchCos;
    V2 ripple;
    explicit MedusaBell(const Creature &c);
    V2 surface(float f, float theta) const;
    V2 contour(float f, float theta) const;
    V2 lowerRim(float theta) const;
};
float swimmerYaw(const Creature &c, float lag = 0.f);
float physicalScale(const Creature &c);
float creatureScale(const Creature &c);
float bodyRadius(const Creature &c);
float bodyMass(const Creature &c);
V2 bodyCentre(const Creature &c);
float medusaRimAngle(const Creature &c, float u);
V2 medusaRimPoint(const Creature &c, float u);
float medusaOralAngle(const Creature &c, int index);
V2 medusaOralRoot(const Creature &c, int index);
void resolveBodyContact(Creature &a, Creature &b, float dt = 1.f / 60.f, int biome = -1);
// Open-water coordinates are relative to the middle of the view, positive Z towards the eye.
inline float schoolScale(float z) {
    return 1580.f / std::max(620.f, 1580.f - z);
}
// A regular sampling of camera rays across each Z slice of the ice underside.
struct VaultIce {
    static constexpr int columns = 288, bands = 120;
    // Extend the surface beyond the swimming range at both ends.
    static constexpr int farRow = 32, nearRow = 104;
    static constexpr float depthAt(int row) { return float(row - farRow) / (nearRow - farRow); }
    static constexpr float rowAt(float depth) { return farRow + depth * (nearRow - farRow); }
    struct Point {
        V3 position;
        float projectedY{}, light{};
        Color colour;
    };
    std::vector<Point> grid;
    std::array<float, columns + 1> roof{};
    const Point &at(int i, int j) const { return grid[j * (columns + 1) + i]; }
};
constexpr float vaultZ(float depth) { return (depth - .5f) * 1100.f; }
inline V2 schoolProjection(V3 p, float width) {
    return V2{width * .5f, worldH * .5f} + V2{p.x, p.y} * schoolScale(p.z);
}
struct Sardine {
    V3 offset;
    V3 p, v;
    float orbit{}, beat{}, size{}, density{}, alarm{}, energy{.85f};
};
// Track a single crossing in school space. The fish and the shadow sample
// the same curved path, with positive Z coming towards the glass.
struct SharkPass {
    static constexpr float speed = 455.f;
    float time, facing, height, slope, depth;
    explicit SharkPass(const DeepVisitor &visit);
    V3 point(float t) const;
    V3 velocity(float t) const;
    void avoid(Sardine &fish, V3 &desired) const;
};
struct Statistics {
    uint64_t meals{}, captures{}, hatches{};
    std::array<int, speciesCount> counts{};
    float food{}, meanEnergy{};
    V2 schoolRush{}; // Left and right contributions from fast fish passing close to the eye.
};
class Simulation {
  public:
    explicit Simulation(uint32_t seed = 42) { reset(seed); }
    void reset(uint32_t seed);
    void resizeHabitat(float newWidth);
    void step(float dt);
    void updateField(float dt);
    void prepareFieldCompute(std::array<float, 4> *inputCells, float *sourceRates) const;
    std::function<bool(Simulation &, float)> fieldAccelerator;
    void feed(V2 p, float amount = 1);
    void releaseNutrients(V2 p, float amount = 1.5f);
    void tapGlass(V2 p);
    std::array<V2, 24> eelSpine(const Creature &c) const;
    V2 current(V2 p) const;
    V2 currentAtDepth(V2 p, float depth) const;
    FieldCell sample(V2 p) const;
    V2 foodGradient(V2 p) const;
    float shelter(V2 p, float depth = .5f) const;
    float floor(float x) const;
    float backgroundFloor(float x) const;
    float iceCeiling(float x) const;
    VaultIce ice;
    WhaleBoneField whaleBones;
    float iceOcclusionDepth(V2 p) const;
    float vaultCeiling(float x, float depth) const;
    float massifSurface(float x) const;
    float reefFloor(float x) const;
    float substrate(float x) const;
    float surfaceFloor(float x, float depth) const;
    float surfaceCeiling(float x) const;
    float grottoSDF(V2 p) const;
    float lairLight(V2 p, float depth) const;
    Creature creaturePose(size_t index, float fraction) const;
    Creature lairPose(size_t index, float fraction) const { return creaturePose(index, fraction); }
    const std::vector<Sardine> &previousSchool() const { return nextSchool; }
    V2 grottoNormal(V2 p) const;
    V2 steerClearDirection(V2 p, V2 desiredDir, float rad, float depth, float probeDist = 200.f) const;
    std::array<V2, 5> grottoNooks() const;
    float clearance(V2 p, V2 &normal, float depth = 0.f) const;
    SurfaceHit nearestSurface(V2 p, float depth) const;
    void emitInkCloud(V2 origin, V2 fleeDir, float scale, float depth, uint32_t inkSeed);
    void setBiome(int newBiome);
    bool triggerEasterEgg();
    void rebuildBiomeStructures();
    static constexpr int maxGroups = 12, maxCreatures = 280;
    const CreatureGroup *findGroup(uint32_t groupId) const;
    CreatureGroup *findGroup(uint32_t groupId);
    uint32_t addGroup(Species s, int count = -1, int colorSlot = -1, float sizeGuide = 1.f,
                      SchoolingProfile schooling = SchoolingProfile::Natural);
    bool removeGroup(uint32_t groupId);
    void updateGroupCount(uint32_t groupId, int newCount);
    void updateGroupSize(uint32_t groupId, float newSizeGuide);
    void updateGroupColor(uint32_t groupId, int colorSlot);
    void updateGroupFishModel(uint32_t groupId, FishModel model);
    void updateGroupSchooling(uint32_t groupId, SchoolingProfile schooling);
    void updateGroupDepth(uint32_t groupId, DepthPreference preference);
    void loadGroups(const std::vector<CreatureGroup> &newGroups);
    int groupMemberCount(uint32_t groupId) const;
    static std::vector<CreatureGroup> defaultBiomeGroups(int biomeIndex);
    bool isDefaultBiomeRoster(int biomeIndex) const;
    float time{};
    float width = worldW;
    float currentStrength = 1;
    bool stirring = false;
    V2 stirAt{};
    uint32_t seed{};
    // Extra session entropy mixed into creature spawning & AI decisions (0 preserves deterministic --seed / tests).
    uint32_t behaviorSeed{};
    uint32_t aiSeed() const { return seed ^ behaviorSeed; }
    int biome{};
    std::array<float, 3> polynyaX{.21f, .53f, .81f};
    std::vector<Chimney> chimneys;
    std::vector<CreatureGroup> groups;
    std::vector<Creature> creatures;
    voyage::Journey journey;
    shipwreck::World wreck;
    std::vector<Sardine> sardines;
    std::vector<Plant> plants;
    std::vector<Plant> backgroundPlants;
    std::vector<CoralColony> corals;
    std::vector<Kelp> kelp;
    std::vector<V2> bonePlumes;
    std::vector<WhaleBonePatch> bonePatches;
    std::vector<Rock> rocks;
    std::vector<FeedingBloom> blooms;
    std::vector<GlassTap> taps;
    std::vector<Drifter> marineSnow, foodMotes;
    std::vector<InkCloud> inkClouds;
    std::vector<SiphonPuff> siphonPuffs;
    std::vector<SiltPuff> sediment;
    std::vector<SiltImpulse> sedimentImpulses;
    float lastSedimentTime{-100.f};
    bool hasActiveSediment() const {
        return biome == 6 && (!sedimentImpulses.empty() || (time - lastSedimentTime) < 6.5f);
    }
    DeepVisitor visitor, shark, seal, turtle;
    TurtlePass turtlePass(float ageOffset = 0.f) const;
    NurseryVisitor nurseryVisitor;
    float mangroveBed(float x, float depth) const;
    V2 nurseryVisitorPosition() const;
    V2 nurseryVisitorPosition(const NurseryVisitor &f) const;
    NurseryVisitor nurseryVisitorPose(float fraction) const;
    std::vector<PropRoot> roots;
    std::vector<MangroveLeaf> leaves;
    std::array<LairDen, 2> dens{};
    std::array<FieldCell, fieldW * fieldH> field{};
    Statistics stats;

  private:
    std::vector<Sardine> nextSchool;
    struct Neighbour {
        V3 p, v;
        float alarm;
    };
    std::vector<int> schoolCells;
    std::vector<Neighbour> neighbours;
    NurseryVisitor prevNurseryVisitor{};
    V3 attractor;
    float schoolTime{};
    void resizeSchool(int count);
    void swimSchool(float dt);
    // Contact normals are only needed for obstacles closer than the search limit.
    float clearanceUpTo(V2 p, V2 *normal, float depth, float limit) const;
    std::vector<float> lairSky, lairNutrientMask;
    float lairMaskWidth{};
    void buildLairLight();
    void buildVaultIce();
    void placeDens();
    void assignDens();
    bool lairExplorer(uint32_t id) const { return ((id ^ hash(aiSeed())) & 1u) != 0; }
    V2 upperPerch(bool right, float radius, uint32_t key) const;
    LairDen *visitDen(Creature &c, float dt, bool landing);
    void addSedimentImpulse(V2 projectedOrigin, float z, V2 projectedVel, float vz, float radius, float density,
                            float duration, float swirl = 0.f, float startOffset = 0.f);
    void updateBedDisturbance(float dt);
    static constexpr int gridW = 30, gridH = 19;
    std::array<std::vector<int>, gridW * gridH> grid;
    std::vector<Creature> previous;
    std::vector<float> cover;
    float gridCellWidth() const { return width / gridW; }
    static constexpr float gridCellHeight = worldH / gridH;
    void indexCreatures();
    float fieldClock{};
    // One snapshot for swimmers, suspended particles and both nutrient backends.
    static constexpr int flowW = 61, flowH = 39;
    std::vector<V2> flowGrid, wakes;
    void resetWater();
    void updateWater(float dt);
    void buildFlow();
    std::vector<V2> refuges;
    void seedRoots();
    void resetNursery();
    void updateNursery(float dt);
    void swimVisitor(float dt);
    V2 nurserySteering(Creature &c, V2 force, float boldness, float dt) const;
    void seedKelp();
    void updateKelp(float dt);
    void addWake(V2 centre, V2 axis, float radius, float impulse);
    uint32_t nextGroupId = 1, nextCreatureId = 1;
    void spawn(Creature &c, Species s, uint32_t id, bool hatch = false, const CreatureGroup *group = nullptr);
    void setEelDepth(Creature &c) const;
    void spawnEel(Creature &c);
    V2 exploreRibs(Creature &c, float dt);
    V2 steerEel(Creature &c, float dt, V2 habitat, V2 escape);
    void updateEelBody(Creature &c, float dt);
    void updateStats();
    V2 avoidHabitat(const Creature &c) const;
    void constrain(Creature &c) const;
    void resolveBodies(float dt = 0.f);
    void updateFilaments(Creature &c, float dt, bool initialize = false);
    V2 steerRibbon(Creature &c, float dt, float wander, V2 habitat);
    V2 steerReefFish(Creature &c, float dt, float alarm);
    void chooseReefRoute(Creature &c);
    void updateCephalopodArms(Creature &c, float dt, bool initialize = false);
};
} // namespace tank
