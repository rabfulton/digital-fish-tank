#pragma once
#include "math.hpp"
#include <array>
#include <functional>
#include <string_view>
#include <vector>
namespace tank {
constexpr float worldW = 1800, worldH = 1125;
constexpr int fieldW = 120, fieldH = 75;
enum class Species { Shoal, Medusa, Hunter, Ribbon, Shrimp };
constexpr std::array<std::string_view, 5> speciesNames = {"LANTERN SHOAL", "VEIL MEDUSA", "NEEDLE HUNTER",
                                                          "RIBBON WORM", "GLASS SHRIMP"};
constexpr std::array<Color, 5> speciesColors = {Color{.22f, .94f, .72f}, Color{.63f, .48f, 1},
                                                Color{1, .61f, .27f}, Color{.98f, .38f, .58f},
                                                Color{.48f, .8f, .78f}};
enum class FishGait { Forage, Coast, Dart };
struct Filament {
    std::array<V2, 20> position{}, previous{};
    float length{};
};
struct Creature {
    V2 p, v;
    float angle{}, phase{}, size{}, depth{}, energy{.8f}, activity{}, fear{}, density{}, age{}, cooldown{};
    uint32_t id{};
    Species species{};
    int target = -1;
    V2 destination{};
    float rest{}, stroke{};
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
    FishGait gait = FishGait::Forage;
    std::vector<Filament> filaments;
    std::array<V2, 24> trail{};
};
struct FieldCell {
    float food{}, scent{};
};
struct FeedingBloom {
    V2 p;
    float age{};
};
struct GlassTap {
    V2 p;
    float age{};
};
struct Plant {
    float x, height, phase, depth;
    int type;
    uint32_t genome{};
    float width{1}, lean{};
};
struct Rock {
    V2 p;
    float radius, stretch;
    uint32_t seed;
};
struct BellStroke {
    float contraction, jet;
};
BellStroke medusaStroke(float phase);
float creatureScale(const Creature &c);
float bodyRadius(const Creature &c);
float bodyMass(const Creature &c);
V2 bodyCentre(const Creature &c);
float medusaRimAngle(const Creature &c, float u);
V2 medusaRimPoint(const Creature &c, float u);
void resolveBodyContact(Creature &a, Creature &b);
struct Statistics {
    uint64_t meals{}, captures{}, hatches{};
    std::array<int, 5> counts{};
    float food{}, meanEnergy{};
};
class Simulation {
  public:
    explicit Simulation(uint32_t seed = 42) { reset(seed); }
    void reset(uint32_t seed);
    void resizeHabitat(float newWidth);
    void step(float dt);
    void updateField(float dt);
    std::function<bool(Simulation &, float)> fieldAccelerator;
    void feed(V2 p, float amount = 1);
    void releaseNutrients(V2 p, float amount = 1.5f);
    void tapGlass(V2 p);
    V2 current(V2 p) const;
    FieldCell sample(V2 p) const;
    V2 foodGradient(V2 p) const;
    float shelter(V2 p) const;
    float floor(float x) const;
    float backgroundFloor(float x) const;
    float substrate(float x) const;
    float clearance(V2 p, V2 &normal) const;
    float time{};
    float width = worldW;
    float currentStrength = 1;
    bool stirring = false;
    V2 stirAt{};
    uint32_t seed{};
    std::vector<Creature> creatures;
    std::vector<Plant> plants;
    std::vector<Plant> backgroundPlants;
    std::vector<Rock> rocks;
    std::vector<FeedingBloom> blooms;
    std::vector<GlassTap> taps;
    std::array<FieldCell, fieldW * fieldH> field{};
    Statistics stats;

  private:
    static constexpr int gridW = 30, gridH = 19;
    std::array<std::vector<int>, gridW * gridH> grid;
    std::vector<Creature> previous;
    std::vector<float> cover;
    float gridCellWidth() const { return width / gridW; }
    static constexpr float gridCellHeight = worldH / gridH;
    void indexCreatures();
    float fieldClock{};
    void spawn(Creature &c, Species s, uint32_t id, bool hatch = false);
    void updateStats();
    V2 avoidHabitat(const Creature &c) const;
    void constrain(Creature &c) const;
    void resolveBodies();
    void updateFilaments(Creature &c, float dt, bool initialize = false);
};
} // namespace tank
