#include "LevelMap.h"

#include <stdexcept>
#include <cmath>

namespace {
using A = EnemyArchetypeId;
using T = EnemyTemplateId;
constexpr std::string_view kKeys[] = {
    "B1","B2","B3","B4","B5","B6","E1","E2","E3","E4","E5","E6","E7","E8","E9","E10","E11"
};
constexpr EnemyTemplateDescriptor kCatalog[] = {
    {T::B1, A::B1, "B1", "近战步兵"},
    {T::B2, A::B2, "B2", "高速突击兽"},
    {T::B3, A::B3, "B3", "重装盾卫"},
    {T::B4, A::B4, "B4", "远距狙击兵"},
    {T::B5, A::B5, "B5", "集群无人机"},
    {T::B6, A::B6, "B6", "空降突袭兵"},
    {T::E1_Split, A::E1, "E1_Split", "分裂母体"},
    {T::E1_Explode, A::E1, "E1_Explode", "自爆者"},
    {T::E2, A::E2, "E2", "自损狂战士"},
    {T::E3, A::E3, "E3", "定点掷矛手"},
    {T::E4, A::E4, "E4", "隐匿刺客"},
    {T::E5, A::E5, "E5", "处刑者"},
    {T::E6, A::E6, "E6", "折射卫士"},
    {T::E7, A::E7, "E7", "破障大锤"},
    {T::E8, A::E8, "E8", "过载机甲"},
    {T::E9, A::E9, "E9", "晶体护卫"},
    {T::E10, A::E10, "E10", "重型运兵车"},
    {T::E11_Haste, A::E11, "E11_Haste", "疾行图腾"},
    {T::E11_Stealth, A::E11, "E11_Stealth", "匿踪图腾"},
    {T::E11_Deflect, A::E11, "E11_Deflect", "偏折图腾"}
};
static_assert(std::size(kKeys) == 17 && static_cast<int>(A::Count) == 17);
static_assert(std::size(kCatalog) == 20 && static_cast<int>(T::Count) == 20);

void ValidateIdentity(const EnemyTemplate& e, std::size_t index) {
    if (!e.archetypeId && !e.baseTemplateId) return; // Legacy free-form configuration.
    const auto base = e.baseTemplateId;
    const A a = base ? ArchetypeOf(*base) : *e.archetypeId;
    const auto require = [index](bool ok, const char* reason) {
        if (!ok) throw std::invalid_argument("enemyTemplates[" + std::to_string(index) + "] " + reason);
    };
    require(a < A::Count && (!e.archetypeId || *e.archetypeId == a), "invalid or mismatched identity");
    const EnemyTemplate d;
    const bool ranged = a == A::B4 || a == A::E3;
    require(ranged ? e.attackRange > 0 && e.attackInterval >= 0.1F :
            e.attackRange == 0 && e.attackInterval == d.attackInterval, "ranged attack");
    require(e.isFlying == (a == A::B5) && (e.isFlying ? e.flightHeight >= 0 : e.flightHeight == 0), "flight");
    require(!e.transportable || a <= A::B4 || a == A::E1 || a == A::E9, "transportable");
    const bool split = e.deathrattle == DeathrattleKind::Split;
    const bool explode = e.deathrattle == DeathrattleKind::Explode;
    require(a == A::E1 ? split || explode : e.deathrattle == DeathrattleKind::None, "deathrattle");
    require(!base || a != A::E1 || (*base == T::E1_Split) == split, "wrong E1 variant");
    require(split ? e.splitCount >= 0 && e.splitCount <= 16 :
            e.splitCount == 0 && e.splitTemplateIndex == -1, "split configuration");
    require(explode ? e.explodeRadius > 0 && e.explodeDamage >= 0 &&
            ((e.burnDps == 0 && e.burnDuration == 0) || (e.burnDps > 0 && e.burnDuration > 0)) &&
            (e.explodeDamage > 0 || e.burnDps > 0) :
            e.explodeRadius == d.explodeRadius && !e.explodeDamage && !e.burnDps && !e.burnDuration, "explosion");
    require(a == A::E2 ? e.selfBleedPctPerSec > 0 && e.selfBleedPctPerSec <= 1 :
            e.selfBleedPctPerSec == 0, "self bleed");
    require(a == A::E4 ? e.intrinsicStealth && e.openingStrikeMultiplier > 1 :
            !e.intrinsicStealth && e.openingStrikeMultiplier == 1, "stealth or opening strike");
    require(a == A::E5 ? e.executeChargeSeconds > 0 && e.executeDamage > 0 && e.executeCooldown >= 0.5F :
            !e.executeChargeSeconds && !e.executeDamage && e.executeCooldown == d.executeCooldown, "execution");
    require(a == A::E6 ? e.refractionResistBonus > 0 && e.refractionResistBonus <= 95 :
            !e.refractionResistBonus, "refraction");
    require(a == A::E7 ? e.canBreachObstacles && e.meleeSplashOrthogonal && e.meleeSplashMaxDeltaY > 0 :
            !e.canBreachObstacles && !e.meleeSplashOrthogonal && e.meleeSplashMaxDeltaY == d.meleeSplashMaxDeltaY,
            "breach or splash");
    require(a == A::E8 ? e.overloadWarmupSeconds > 0 && e.overloadSpeedMult >= 1 && e.overloadAttackSpeedMult >= 1 :
            !e.overloadWarmupSeconds && e.overloadSpeedMult == d.overloadSpeedMult &&
            e.overloadAttackSpeedMult == d.overloadAttackSpeedMult, "overload");
    require(a == A::E9 ? e.hitCountHp > 0 : e.hitCountHp == 0, "hit count");
    require(a == A::E10 ? e.unblockable && e.carrierCapacity > 0 && e.carrierCapacity <= 4 &&
            e.carrierPickupRadius >= 0.2F : !e.unblockable && !e.carrierCapacity &&
            e.carrierPickupRadius == d.carrierPickupRadius, "carrier");
    const bool haste = e.totemAura == TotemAuraKind::Haste;
    const bool stealth = e.totemAura == TotemAuraKind::Stealth;
    const bool deflect = e.totemAura == TotemAuraKind::Deflect;
    require(a == A::E11 ? (haste || stealth || deflect) && (haste ? e.auraRadius >= 0 : e.auraRadius > 0) :
            e.totemAura == TotemAuraKind::None && !e.auraRadius, "totem aura");
    require(!base || a != A::E11 || *base == (haste ? T::E11_Haste : stealth ? T::E11_Stealth : T::E11_Deflect),
            "wrong E11 variant");
    require(haste ? e.auraHasteBonus > 0 : e.auraHasteBonus == d.auraHasteBonus, "haste");
    require(deflect ? e.deflectDistance >= 0.5F && e.deflectReduction > 0 && e.deflectReduction <= 0.95F :
            e.deflectDistance == d.deflectDistance && e.deflectReduction == d.deflectReduction, "deflection");
}
} // namespace

const EnemyTemplateDescriptor& DescribeEnemyTemplate(EnemyTemplateId id) {
    if (id >= T::Count) throw std::invalid_argument("invalid baseTemplateId");
    return kCatalog[static_cast<std::size_t>(id)];
}

EnemyArchetypeId ArchetypeOf(EnemyTemplateId id) { return DescribeEnemyTemplate(id).archetype; }

std::string_view ArchetypeKey(EnemyArchetypeId id) {
    if (id >= A::Count) throw std::invalid_argument("invalid archetypeId");
    return kKeys[static_cast<std::size_t>(id)];
}

void LevelConfig::ValidateEnemyTemplates() const {
    const auto range = [](auto value, double low, double high, const char* field) {
        if (!std::isfinite(static_cast<double>(value)) || value < static_cast<decltype(value)>(low) ||
            value > static_cast<decltype(value)>(high)) throw std::invalid_argument(field);
    };
    range(static_cast<int>(defaultAtmosphere.environment), 0, 4, "environment");
    range(static_cast<int>(defaultAtmosphere.preset), 0, 5, "atmosphere preset");
    range(defaultAtmosphere.sunElevation, -5, 90, "sunElevation");
    range(defaultAtmosphere.sunAzimuth, 0, 360, "sunAzimuth");
    range(defaultAtmosphere.fogDensity, 0, 5, "fogDensity");
    if (defaultAtmosphere.tideLevel) range(*defaultAtmosphere.tideLevel, -0.18, 0.80, "tideLevel");
    range(initialCost, 0, 99, "initialCost");
    range(initialBaseHp, 1, 999, "initialBaseHp");
    if (waves.size() > 64) throw std::invalid_argument("too many waves");
    for (const auto& wave : waves) {
        const auto& t = wave.trigger;
        if (wave.groups.size() > 128 || t.type < WaveTriggerType::AfterTime || t.type >= WaveTriggerType::Count)
            throw std::invalid_argument("invalid waves.trigger or groups");
        range(t.delaySeconds, 0, 3600, "delaySeconds");
        range(t.maxWaitSeconds, 0, 3600, "maxWaitSeconds");
        range(t.remainingThreshold, 0, 999, "remainingThreshold");
        for (const auto& g : wave.groups) {
            range(g.offsetSeconds, 0, 3600, "offsetSeconds");
            range(g.count, 1, 200, "waves.groups.count");
            range(g.intervalSeconds, 0.05, 120, "intervalSeconds");
            range(g.enemyTemplateId, 0, 127, "enemyTemplateId");
            range(g.spawnIndex, 0, 127, "spawnIndex");
            range(g.targetGoalIndex, -1, 127, "targetGoalIndex");
            range(static_cast<int>(g.spawnType), 0, 2, "spawnType");
            range(static_cast<int>(g.pathMode), 0, 1, "pathMode");
            range(g.moveActivationTime, -1, 3600, "moveActivationTime");
            range(g.attackActivationTime, -1, 3600, "attackActivationTime");
            range(g.abilityActivationTime, -1, 3600, "abilityActivationTime");
            for (const auto& wp : g.waypoints) range(wp.waitSeconds, 0, 60, "waitSeconds");
        }
    }
    if (enemyTemplates.empty()) return; // Preserve implicit four-template fallback.
    const auto valid = [&](int i) { return i >= 0 && static_cast<std::size_t>(i) < enemyTemplates.size(); };
    for (std::size_t i = 0; i < enemyTemplates.size(); ++i) {
        const auto& e = enemyTemplates[i];
        if (e.splitTemplateIndex != -1 && !valid(e.splitTemplateIndex))
            throw std::invalid_argument("invalid splitTemplateIndex");
        range(e.scale, 0.5, 2.0, "enemyTemplates.scale");
        range(e.maxHp, 1, 10000, "enemyTemplates.maxHp");
        range(e.moveSpeed, 0.25, 8.0, "enemyTemplates.moveSpeed");
        range(e.attackDamage, 1, 999, "enemyTemplates.attackDamage");
        range(e.baseWeight, 0, 5, "enemyTemplates.baseWeight");
        range(e.goalDamage, 1, 99, "enemyTemplates.goalDamage");
        range(e.defense, 0, 9999, "enemyTemplates.defense");
        range(e.artsResist, 0, 95, "enemyTemplates.artsResist");
        range(e.hitCountHp, 0, 999, "enemyTemplates.hitCountHp");
        range(e.attackRange, 0.0, 20.0, "enemyTemplates.attackRange");
        range(e.attackInterval, 0.1, 30.0, "enemyTemplates.attackInterval");
        range(e.flightHeight, 0.0, 20.0, "enemyTemplates.flightHeight");
        range(e.splitCount, 0, 16, "enemyTemplates.splitCount");
        range(e.splitTemplateIndex, -1, 127, "enemyTemplates.splitTemplateIndex");
        range(e.explodeRadius, 0.1, 10.0, "enemyTemplates.explodeRadius");
        range(e.explodeDamage, 0, 9999, "enemyTemplates.explodeDamage");
        range(e.burnDps, 0.0, 999.0, "enemyTemplates.burnDps");
        range(e.burnDuration, 0.0, 60.0, "enemyTemplates.burnDuration");
        range(e.selfBleedPctPerSec, 0.0, 1.0, "enemyTemplates.selfBleedPctPerSec");
        range(e.openingStrikeMultiplier, 1.0, 10.0, "enemyTemplates.openingStrikeMultiplier");
        range(e.executeChargeSeconds, 0.0, 30.0, "enemyTemplates.executeChargeSeconds");
        range(e.executeDamage, 0, 9999, "enemyTemplates.executeDamage");
        range(e.executeCooldown, 0.5, 60.0, "enemyTemplates.executeCooldown");
        range(e.refractionResistBonus, 0, 95, "enemyTemplates.refractionResistBonus");
        range(e.overloadWarmupSeconds, 0.0, 10.0, "enemyTemplates.overloadWarmupSeconds");
        range(e.overloadSpeedMult, 1.0, 5.0, "enemyTemplates.overloadSpeedMult");
        range(e.overloadAttackSpeedMult, 1.0, 5.0, "enemyTemplates.overloadAttackSpeedMult");
        range(e.auraRadius, 0.0, 32.0, "enemyTemplates.auraRadius");
        range(e.auraHasteBonus, 0.0, 3.0, "enemyTemplates.auraHasteBonus");
        range(e.deflectDistance, 0.5, 20.0, "enemyTemplates.deflectDistance");
        range(e.deflectReduction, 0.0, 0.95, "enemyTemplates.deflectReduction");
        range(e.meleeSplashMaxDeltaY, 0.1, 10.0, "enemyTemplates.meleeSplashMaxDeltaY");
        range(e.carrierCapacity, 0, 4, "enemyTemplates.carrierCapacity");
        range(e.carrierPickupRadius, 0.2, 3.0, "enemyTemplates.carrierPickupRadius");
        if (e.name.empty() || e.tags.size() > 8) throw std::invalid_argument("invalid enemy name or tags");
        for (const auto& tag : e.tags)
            if (tag.empty() || tag.size() > 32) throw std::invalid_argument("invalid enemy tag");
        for (int c = 0; c < 3; ++c) range(e.colorTint[c], 0, 1, "colorTint");
        range(static_cast<int>(e.visualVariant), 0, 3, "visualVariant");
        range(static_cast<int>(e.iconKind), 0, 5, "iconKind");
        range(static_cast<int>(e.tier), 0, 2, "tier");
        range(static_cast<int>(e.deathrattle), 0, 2, "deathrattle");
        range(static_cast<int>(e.totemAura), 0, 3, "totemAura");
        ValidateIdentity(e, i);
    }
    for (const auto& wave : waves) {
        for (const auto& group : wave.groups) {
            if (!valid(group.enemyTemplateId)) throw std::invalid_argument("invalid waves.groups.enemyTemplateId");
        }
    }
    for (const auto& event : spawnEvents)
        if (!valid(event.templateIndex)) throw std::invalid_argument("invalid spawnEvents.templateIndex");
}

// Initial combat panels for Phase 4 tuning. Existing maps keep DefaultEnemyTemplates().
EnemyTemplate MakeEnemyTemplate(EnemyTemplateId id) {
    const auto& spec = DescribeEnemyTemplate(id);
    EnemyTemplate e;
    e.name = spec.displayName;
    e.archetypeId = spec.archetype;
    e.baseTemplateId = id;
    if (spec.archetype >= A::E1) e.tier = EnemyTier::Elite;
    e.transportable = spec.archetype <= A::B4;
    const auto panel = [&](int hp, int attack, float speed, int weight, int defense = 0, int resist = 0) {
        e.maxHp = hp;
        e.attackDamage = attack;
        e.moveSpeed = speed;
        e.baseWeight = weight;
        e.defense = defense;
        e.artsResist = resist;
    };
    switch (id) {
    case T::B1: panel(8, 2, 1.5F, 1); break;
    case T::B2: panel(4, 1, 2.6F, 0); e.visualVariant = EnemyVisualVariant::Lamb; break;
    case T::B3: panel(24, 2, 0.95F, 3, 5); e.visualVariant = EnemyVisualVariant::FurMonster; break;
    case T::B4: panel(5, 2, 1.25F, 1); e.attackRange = 3.75F; break;
    case T::B5: panel(4, 1, 1.9F, 1); e.isFlying = true; break;
    case T::B6: panel(12, 3, 1.6F, 2); break;
    case T::E1_Split: panel(14, 2, 1.3F, 2); e.deathrattle = DeathrattleKind::Split; e.splitCount = 3; break;
    case T::E1_Explode:
        panel(10, 2, 1.6F, 1);
        e.deathrattle = DeathrattleKind::Explode;
        e.explodeDamage = 4;
        e.burnDps = 1;
        e.burnDuration = 3;
        break;
    case T::E2: panel(30, 4, 1.7F, 2); e.selfBleedPctPerSec = 0.03F; break;
    case T::E3: panel(14, 6, 0.95F, 2); e.attackRange = 4; e.attackInterval = 3; break;
    case T::E4: panel(12, 3, 1.8F, 1); e.intrinsicStealth = true; e.openingStrikeMultiplier = 2; break;
    case T::E5: panel(24, 3, 1.1F, 3); e.executeChargeSeconds = 5; e.executeDamage = 10; break;
    case T::E6: panel(20, 3, 1.2F, 2); e.refractionResistBonus = 70; break;
    case T::E7: panel(36, 4, 0.9F, 4, 6); e.canBreachObstacles = e.meleeSplashOrthogonal = true; break;
    case T::E8: panel(45, 4, 0.8F, 5, 6, 60); e.overloadWarmupSeconds = 1.5F; break;
    case T::E9: panel(15, 2, 1.2F, 2); e.hitCountHp = 15; break;
    case T::E10: panel(40, 2, 1.05F, 4, 4); e.unblockable = true; e.carrierCapacity = 4; break;
    case T::E11_Haste: panel(12, 1, 1, 2); e.totemAura = TotemAuraKind::Haste; break;
    case T::E11_Stealth: panel(12, 1, 1, 2); e.totemAura = TotemAuraKind::Stealth; e.auraRadius = 2; break;
    case T::E11_Deflect: panel(12, 1, 1, 2); e.totemAura = TotemAuraKind::Deflect; e.auraRadius = 3; break;
    default: throw std::invalid_argument("invalid baseTemplateId");
    }
    return e;
}
