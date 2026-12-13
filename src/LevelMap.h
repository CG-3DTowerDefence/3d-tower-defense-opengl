#pragma once

#include "Environment.h"
#include "MapGrid.h"
#include "TowerPattern.h"

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <string_view>
#include <optional>
#include <memory>
#include <string>
#include <vector>

inline constexpr TileCoord kInvalidCell{-1, -1};
inline constexpr TileCoord kEntryCell{0, 5};
inline constexpr TileCoord kGoalCell{15, 5};
inline constexpr TileCoord kPillarCell{7, 4};
inline constexpr TileCoord kPillarAttackCell{7, 5};
inline constexpr TileCoord kPitCell{8, 6};
inline constexpr TileCoord kDisplacementPitCell{1, 6};
inline constexpr TileCoord kPullDemoCell{1, 7};
inline constexpr TileCoord kLandingCell{8, 4};
inline constexpr TileCoord kOriginiumTowerCell{3, 4};
inline constexpr TileCoord kHealTowerCell{5, 5};
inline constexpr TileCoord kHasteTowerCell{1, 4};
inline constexpr TileCoord kPushDemoCell = kHasteTowerCell;
inline constexpr std::array<TileCoord, 1> kResonanceSeeds{{{4, 5}}};

// Paired-portal budget: every level may author up to 8 colored pairs (16 doors).
// DefaultPortalColor() is the single source of truth for new pairs; a level may
// still store an explicit per-pair color in JSON (built-in levels keep theirs).
inline constexpr int kMaxPortalPairs = 8;
inline constexpr int kMaxPortalDoors = kMaxPortalPairs * 2;

glm::vec3 DefaultPortalColor(int pairId);

struct LevelConfig;

enum class LevelId : int {
    Classic = 0,
    FungiOldDam = 1,
    Custom = 2,
    Builtin = 3,
};

enum class FungiKind : int {
    Jelly = 0,
    StainedGlass = 1,
    Cluster = 2,
};

struct FungiPropSpec {
    FungiKind kind = FungiKind::Cluster;
    TileCoord cell{0, 0};
    glm::vec2 offsetXZ{0.0F, 0.0F};
    float scale = 1.0F;
    float yawRad = 0.0F;
    glm::vec3 color{0.30F, 0.92F, 0.88F};
    bool emitPointLight = false;

    float YawDegrees() const;
    void SetYawDegrees(float degrees);
};

struct PortalPair {
    int id = 0; // 0..kMaxPortalPairs-1 (pair letter A..H), unique per level
    TileCoord entryCell{0, 0};
    TileCoord exitCell{0, 0};
    Facing entryFacing = Facing::South;
    Facing exitFacing = Facing::East;
    glm::vec3 color{0.18F, 0.88F, 1.00F};
};

enum class EnemyVisualVariant : int {
    RedMonster = 0,
    FurMonster = 1,
    PinkSheep = 2,
    Lamb = 3,
};

// Display-only metadata for the wave track / future multi-skill monsters.
// Every field is optional in JSON; missing values fall back smoothly so legacy
// levels keep loading and rendering exactly as before.
enum class EnemyTier : int {
    Normal = 0,
    Elite = 1,
    Boss = 2,
};

enum class EnemyIconKind : int {
    Auto = 0, // Derive from visual variant / flying flag.
    Infantry = 1,
    Heavy = 2,
    Flying = 3,
    Caster = 4,
    Elite = 5,
};

// Batch 1 combat skeleton: damage schools and death rattle behaviours. Both are
// authored per enemy template and default to the legacy behaviour.
enum class DamageType : int {
    Physical = 0,
    Arts = 1,
    True = 2,
};

enum class DeathrattleKind : int {
    None = 0,
    Split = 1,   // E1-A: death splits into several children.
    Explode = 2, // E1-B: death deals area arts damage and applies burn.
};

// Batch 2: tactical totem auras (E11). A totem is just an enemy carrying one of
// these auras; effects are summed every frame by Game::RefreshEnemyAuras().
enum class TotemAuraKind : int {
    None = 0,
    Haste = 1,   // Haste: +50% move speed (auraRadius <= 0 means the whole map).
    Stealth = 2, // Stealth: unblocked enemies in range gain stealth.
    Deflect = 3, // Deflect: shots beyond deflectDistance lose 75% damage.
};

// Catalog identities never replace a wave's level-local enemyTemplateId.
enum class EnemyArchetypeId : std::uint8_t {
    B1, B2, B3, B4, B5, B6, E1, E2, E3, E4, E5, E6, E7, E8, E9, E10, E11, Count
};
enum class EnemyTemplateId : std::uint8_t {
    B1, B2, B3, B4, B5, B6, E1_Split, E1_Explode, E2, E3, E4, E5, E6, E7, E8, E9, E10,
    E11_Haste, E11_Stealth, E11_Deflect, Count
};

struct EnemyTemplateDescriptor {
    EnemyTemplateId id;
    EnemyArchetypeId archetype;
    std::string_view jsonKey;
    std::string_view displayName;
};

const EnemyTemplateDescriptor& DescribeEnemyTemplate(EnemyTemplateId id);
EnemyArchetypeId ArchetypeOf(EnemyTemplateId id);
std::string_view ArchetypeKey(EnemyArchetypeId id);

struct EnemyTemplate {
    std::string name = "普通红怪";
    EnemyVisualVariant visualVariant = EnemyVisualVariant::RedMonster;
    glm::vec3 colorTint{1.0F, 1.0F, 1.0F};
    float scale = 1.0F;
    int maxHp = 4;
    float moveSpeed = 1.65F;
    int attackDamage = 1;
    int baseWeight = 1;
    bool pitImmune = false;
    bool isFlying = false;
    int goalDamage = 1;
    EnemyIconKind iconKind = EnemyIconKind::Auto;
    EnemyTier tier = EnemyTier::Normal;
    std::vector<std::string> tags;
    // Batch 1: combat skeleton extension fields (all optional in JSON, missing
    // values fall back to the legacy behaviour so old levels load unchanged).
    int defense = 0;                 // Physical defence.
    int artsResist = 0;              // Arts resistance percent, [0, 95].
    int hitCountHp = 0;              // > 0 enables E9 hit-count health.
    float attackRange = 0.0F;        // > 0 enables B4/E3 ranged attacks (world units).
    float attackInterval = 1.5F;     // Ranged attack interval in seconds.
    float flightHeight = 0.0F;       // > 0 overrides the default B5 cruise height.
    DeathrattleKind deathrattle = DeathrattleKind::None;
    int splitCount = 0;              // E1-A child count.
    int splitTemplateIndex = -1;     // E1-A child template index (-1 reuses Lamb).
    float explodeRadius = 1.5F;      // E1-B self-destruct radius.
    int explodeDamage = 0;           // E1-B self-destruct arts damage.
    float burnDps = 0.0F;            // E1-B burn arts damage per second.
    float burnDuration = 0.0F;       // E1-B burn duration in seconds.
    float selfBleedPctPerSec = 0.0F; // E2 self-bleed: fraction of max HP per second.
    // Batch 2: special combat rules (all optional, defaults keep them off).
    bool intrinsicStealth = false;          // E4: built-in stealth.
    float openingStrikeMultiplier = 1.0F;   // E4: first melee hit multiplier (> 1 enables).
    float executeChargeSeconds = 0.0F;      // E5: > 0 enables charged execution.
    int executeDamage = 0;                  // E5: execution arts damage.
    float executeCooldown = 6.0F;           // E5: cooldown after an execution / interrupt.
    int refractionResistBonus = 0;          // E6: > 0 enables the refraction shield.
    float overloadWarmupSeconds = 0.0F;     // E8: > 0 enables the overload warm-up.
    float overloadSpeedMult = 2.5F;         // E8: overloaded move speed multiplier.
    float overloadAttackSpeedMult = 2.0F;   // E8: overloaded attack speed multiplier.
    TotemAuraKind totemAura = TotemAuraKind::None; // E11: totem aura kind.
    float auraRadius = 0.0F;                // E11: aura radius (haste <= 0 == whole map).
    float auraHasteBonus = 0.50F;           // E11 haste bonus.
    float deflectDistance = 3.0F;           // E11 deflect 3D distance threshold.
    float deflectReduction = 0.75F;         // E11 deflect damage reduction.
    // Batch 3: spatial linkage (all optional, defaults keep them off).
    bool unblockable = false;             // E10: cannot be blocked.
    bool transportable = false;           // Can be picked up by an E10 carrier.
    bool canBreachObstacles = false;      // E7: attacks and destroys breakable obstacles.
    bool meleeSplashOrthogonal = false;   // E7: cross-shaped 4-cell melee splash.
    float meleeSplashMaxDeltaY = 0.75F;   // E7: pure 3D height gate for the splash.
    int carrierCapacity = 0;              // E10: > 0 turns this enemy into a carrier.
    float carrierPickupRadius = 0.85F;    // E10: along-the-way pickup radius.
    std::optional<EnemyArchetypeId> archetypeId;
    std::optional<EnemyTemplateId> baseTemplateId;
};

enum class EnemyCapability : std::uint32_t {
    Transportable = 1u << 0, Ranged = 1u << 1, Flying = 1u << 2, Deathrattle = 1u << 3,
    Bleed = 1u << 4, Stealth = 1u << 5, Execute = 1u << 6, Refraction = 1u << 7,
    Breach = 1u << 8, Overload = 1u << 9, HitCount = 1u << 10, Carrier = 1u << 11, Aura = 1u << 12
};
using EnemyCapabilityMask = std::uint32_t;
using EnemyFieldMask = std::uint64_t;
enum class EnemyField : std::uint8_t {
    name, visualVariant, colorTint, scale, maxHp,
    moveSpeed, attackDamage, baseWeight, pitImmune, isFlying,
    goalDamage, iconKind, tier, tags, defense,
    artsResist, hitCountHp, attackRange, attackInterval, flightHeight,
    deathrattle, splitCount, splitTemplateIndex, explodeRadius, explodeDamage,
    burnDps, burnDuration, selfBleedPctPerSec, intrinsicStealth, openingStrikeMultiplier,
    executeChargeSeconds, executeDamage, executeCooldown, refractionResistBonus, overloadWarmupSeconds,
    overloadSpeedMult, overloadAttackSpeedMult, totemAura, auraRadius, auraHasteBonus,
    deflectDistance, deflectReduction, unblockable, transportable, canBreachObstacles,
    meleeSplashOrthogonal, meleeSplashMaxDeltaY, carrierCapacity, carrierPickupRadius, archetypeId,
    baseTemplateId,
    Count
};
static_assert(static_cast<unsigned>(EnemyField::Count) < 64);
constexpr EnemyFieldMask FieldBit(EnemyField field) {
    return EnemyFieldMask{1} << static_cast<unsigned>(field);
}
struct EnemyFieldPolicy {
    EnemyFieldMask allowed = 0;  // Relevant fields, including fixed values.
    EnemyFieldMask required = 0; // Mandatory capability parameters, possibly with valid zero values.
    EnemyFieldMask locked = 0;   // Identity or variant fixes the value.
    bool Allows(EnemyField f) const { return (allowed & FieldBit(f)) != 0; }
    bool Locks(EnemyField f) const { return (locked & FieldBit(f)) != 0; }
};

using EnemyCatalog = std::array<EnemyTemplateDescriptor, static_cast<std::size_t>(EnemyTemplateId::Count)>;
const EnemyCatalog& EnemyTemplateCatalog();
EnemyCapabilityMask AllowedCapabilities(EnemyArchetypeId id);
EnemyFieldPolicy DescribeEnemyFields(const EnemyTemplate& tpl);

EnemyIconKind ResolveEnemyIcon(const EnemyTemplate& tpl);
const char* EnemyIconKindKey(EnemyIconKind kind);
const char* EnemyTierKey(EnemyTier tier);
const char* EnemyIconGlyph(EnemyIconKind kind);
const char* EnemyIconLabel(EnemyIconKind kind);

enum class SpawnSourceType : int {
    Ground = 0,
    Air = 1,
    Airdrop = 2,
};

enum class SpawnPathMode : int {
    FlowField = 0,
    Waypoints = 1,
};

struct PathWaypoint {
    TileCoord cell{0, 0};
    float waitSeconds = 0.0F;
};

struct SpawnEvent {
    float spawnTime = 0.5F;
    int count = 1;
    float interval = 1.2F;
    SpawnSourceType spawnType = SpawnSourceType::Ground;
    int spawnIndex = 0;
    TileCoord dropCell{0, 0};
    int templateIndex = 0;
    SpawnPathMode pathMode = SpawnPathMode::FlowField;
    int targetGoalIndex = -1; // -1 = nearest goal
    std::vector<PathWaypoint> waypoints;
};

// ---------------------------------------------------------------------------
// Structured wave authoring. A level either authors `waves` (the modern path)
// or keeps the legacy flat `spawnEvents` timeline, which is expanded into one
// equivalent wave on demand so both paths share the exact same spawn schedule.
// ---------------------------------------------------------------------------
enum class WaveTriggerType : int {
    AfterTime = 0,          // delay after the previous wave started (first wave: after wave phase start)
    PreviousWaveCleared = 1, // all enemies belonging to the previous wave are dead / entered a goal
    RemainingAtMost = 2,     // live enemy count on the field <= remainingThreshold
    TargetDefeated = 3,      // every isKeyTarget enemy of the previous wave has been defeated
    ObstacleDestroyed = 4,   // the authored breakable obstacle is gone (Batch 3)
    // Extend new trigger types here (mechanism / pillar / water level). Unknown
    // runtime types fall back to AfterTime so JSON authored by a newer build
    // still loads instead of soft-locking.
    Count,
};

struct WaveTrigger {
    WaveTriggerType type = WaveTriggerType::AfterTime;
    float delaySeconds = 0.0F;       // Grace period after the condition becomes true.
    int remainingThreshold = 0;      // Only used by RemainingAtMost.
    float maxWaitSeconds = 0.0F;     // 0 = disabled; > 0 forces the wave after this long.
    TileCoord obstacleCell = kInvalidCell; // Only used by ObstacleDestroyed.
};

struct WaveSpawnGroup {
    float offsetSeconds = 0.0F;      // Relative to the owning wave start.
    int count = 1;
    float intervalSeconds = 1.2F;
    int enemyTemplateId = 0;         // Index into LevelConfig::enemyTemplates.
    SpawnSourceType spawnType = SpawnSourceType::Ground;
    int spawnIndex = 0;
    TileCoord dropCell{0, 0};
    SpawnPathMode pathMode = SpawnPathMode::FlowField;
    int targetGoalIndex = -1;
    std::vector<PathWaypoint> waypoints;
    bool isKeyTarget = false;        // Elite / Boss checkpoints for TargetDefeated.
    // Batch 1: independent activation times, all measured against the level clock
    // (m_waveClock). A negative value means "active as soon as the enemy spawns".
    float moveActivationTime = -1.0F;
    float attackActivationTime = -1.0F;
    float abilityActivationTime = -1.0F;
    // Batch 3: authored unloading waypoint for E10 carriers (kInvalidCell = on death / goal).
    TileCoord unloadCell = kInvalidCell;
};

struct Wave {
    std::string name;
    WaveTrigger trigger;
    std::vector<WaveSpawnGroup> groups;

    int EnemyCount() const;
};

// Expands the legacy flat timeline into a single equivalent wave (trigger
// AfterTime 0s). Returns an empty vector when the level has no custom timeline.
std::vector<Wave> BuildEffectiveWaves(const LevelConfig& config);

struct LevelAtmosphere {
    float sunElevation = 42.0F;
    float sunAzimuth = 32.0F;
    EnvironmentState environment = EnvironmentState::Normal;
    bool springsEnabled = false;
    bool overrideFogDensity = false;
    float fogDensity = 0.12F;
    AtmospherePreset preset = AtmospherePreset::Legacy;
    std::optional<float> tideLevel = std::nullopt;
};

LevelAtmosphere MakeAtmospherePreset(AtmospherePreset preset);

enum class ScenePropKind { Searchlight, Container, Barricade, OriginiumCrystal, IceCrystal, BoulderCluster, BeaconTower, Count };
enum class SurfaceDecalKind { HazardStripe, Crack, ScorchCrater, OriginiumMark, TacticalArrow, Count };

struct ScenePropSpec {
    ScenePropKind kind = ScenePropKind::Searchlight;
    TileCoord cell{};
    float yawDegrees = 0.0F;
    float scale = 1.0F;
    glm::vec3 color{1.0F};
    bool mirrored = false;
};

struct SurfaceDecalSpec {
    SurfaceDecalKind kind = SurfaceDecalKind::HazardStripe;
    TileCoord cell{};
    float yawDegrees = 0.0F;
    float scale = 1.0F;
    bool mirrored = false;
};

bool SupportsDecoration(TileKind kind);
bool RemoveDecorations(LevelConfig& config, TileCoord cell);

struct BreachableRockSpec {
    TileCoord cell;
    int maxHp = 6;
};

enum class TimelineSource { Empty, Flat, Structured };

struct LevelConfig {
    LevelId id = LevelId::Classic;
    std::string name = "Classic";
    std::string displayName;
    std::string customId;
    int initialCost = 10;
    int initialBaseHp = 30;
    TileCoord entryCell = kEntryCell;
    TileCoord goalCell = kGoalCell;
    std::vector<TileCoord> groundSpawns;
    std::vector<TileCoord> airSpawns;
    std::vector<TileCoord> goals;
    std::vector<EnemyTemplate> enemyTemplates;
    std::vector<SpawnEvent> spawnEvents; // Legacy flat timeline (still fully supported).
    // Immutable parse baseline for disambiguating edits to two legacy timeline views.
    std::shared_ptr<const std::vector<SpawnEvent>> originalSpawnEvents;
    std::vector<Wave> waves;             // Modern structured timeline; takes precedence.
    std::vector<TileCoord> pillarCells;
    std::vector<float> pillarYawDegrees;
    std::vector<TileCoord> resonanceSeeds;
    std::array<TileCoord, 2> springCells{{{-1, -1}, {-1, -1}}};
    std::vector<FungiPropSpec> fungiProps;
    std::vector<ScenePropSpec> sceneProps;
    std::vector<SurfaceDecalSpec> surfaceDecals;
    std::vector<PortalPair> portals;
    LevelAtmosphere defaultAtmosphere;
    std::vector<BreachableRockSpec> breachableRocks;
    TimelineSource SelectTimeline() const;
    bool UseFlatTimeline() const { return SelectTimeline() == TimelineSource::Flat; }
    void NormalizeTimeline();
    void ValidateEnemyTemplates() const;
    void ValidateObstacles(const MapGrid& grid) const;

    const std::string& EffectiveDisplayName() const { return displayName.empty() ? name : displayName; }
    bool UsesCustomTimeline() const { return !waves.empty() || !spawnEvents.empty(); }
    int TotalEnemyCount() const;
    int WaveEnemyCount() const;
    std::vector<Wave> EffectiveWaves() const { return BuildEffectiveWaves(*this); }
    float PillarYawAt(std::size_t index) const;
    float PillarYawFor(TileCoord cell) const;
    void SyncPillarYaws();
    bool AddPillar(TileCoord cell, float yawDegrees = 0.0F);
    bool RemovePillar(TileCoord cell);
    bool RotatePillar(TileCoord cell, float deltaDegrees);
    bool HasPlayableSpawn() const;
    std::vector<TileCoord> EffectiveGroundSpawns() const;
    std::vector<TileCoord> EffectiveGoals() const;
};

bool TryRemoveEnemyTemplate(LevelConfig& config, int index, std::string* errorOut = nullptr);

struct LevelData {
    LevelConfig config;
    MapGrid grid;
};

struct SmartDeleteResult {
    bool clearedObjects = false;
    bool deletedTerrain = false;
    bool Changed() const { return clearedObjects || deletedTerrain; }
};

void SyncLevelSpawnsAndGoals(LevelData& level);
bool RemoveEditorPillar(LevelData& level, TileCoord cell);
SmartDeleteResult SmartDeleteCells(LevelData& level, const std::vector<TileCoord>& cells);

std::vector<EnemyTemplate> DefaultEnemyTemplates();
EnemyTemplate MakeEnemyTemplate(EnemyTemplateId id);
LevelConfig GetLevelConfig(LevelId id);
MapGrid CreateLevelMap();
MapGrid CreateLevelMap(LevelId id);
