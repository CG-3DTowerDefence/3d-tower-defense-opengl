#include "Game.h"
#include <array>
#include <cstdio>
#include <cstdlib>

#define CHECK(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "registry:%d %s\n", __LINE__, #__VA_ARGS__); std::exit(1); } } while (false)

using A = EnemyArchetypeId;
using T = EnemyTemplateId;

int main() {
    auto level = LevelData{GetLevelConfig(LevelId::Classic), CreateLevelMap(LevelId::Classic)};
    auto& cfg = level.config;
    cfg.waves.resize(1);
    auto& groups = cfg.waves.front().groups;
    std::array<int, 17> counts{};
    for (int i = 0; i < 20; ++i) {
        const auto id = static_cast<T>(i);
        const auto& spec = DescribeEnemyTemplate(id);
        const auto e = MakeEnemyTemplate(id);
        CHECK(spec.id == id && !spec.jsonKey.empty() && !e.name.empty());
        CHECK(e.archetypeId == spec.archetype && e.baseTemplateId == id);
        CHECK(ArchetypeOf(id) == spec.archetype);
        CHECK(&EnemyTemplateCatalog().at(static_cast<std::size_t>(i)) == &spec);
        const auto fields = DescribeEnemyFields(e);
        const auto caps = AllowedCapabilities(spec.archetype);
        using C = EnemyCapability;
        using F = EnemyField;
        const auto has = [caps](C c) { return (caps & static_cast<EnemyCapabilityMask>(c)) != 0; };
        CHECK((fields.required & ~fields.allowed) == 0 && (fields.locked & ~fields.allowed) == 0);
        CHECK(fields.Locks(F::archetypeId) && fields.Locks(F::baseTemplateId));
        CHECK(fields.Allows(F::baseWeight) && !fields.Locks(F::baseWeight));
        CHECK(has(C::Transportable) == fields.Allows(F::transportable));
        CHECK(has(C::Ranged) == (e.attackRange > 0) && has(C::Ranged) == fields.Allows(F::attackInterval));
        CHECK(has(C::Flying) == e.isFlying && e.isFlying == fields.Locks(F::isFlying));
        CHECK(has(C::Deathrattle) == fields.Locks(F::deathrattle));
        CHECK(fields.Allows(F::splitTemplateIndex) == (id == T::E1_Split));
        CHECK(fields.Allows(F::burnDps) == (id == T::E1_Explode));
        CHECK(has(C::Bleed) == fields.Allows(F::selfBleedPctPerSec));
        CHECK(has(C::Stealth) == fields.Locks(F::intrinsicStealth));
        CHECK(has(C::Execute) == fields.Allows(F::executeDamage));
        CHECK(has(C::Refraction) == fields.Allows(F::refractionResistBonus));
        CHECK(has(C::Breach) == fields.Locks(F::canBreachObstacles));
        CHECK(has(C::Overload) == fields.Allows(F::overloadSpeedMult));
        CHECK(has(C::HitCount) == fields.Allows(F::hitCountHp));
        CHECK(has(C::Carrier) == fields.Locks(F::unblockable));
        CHECK(has(C::Aura) == fields.Locks(F::totemAura));
        CHECK(fields.Allows(F::auraHasteBonus) == (id == T::E11_Haste));
        CHECK(fields.Allows(F::deflectReduction) == (id == T::E11_Deflect));
        auto partial = e;
        partial.archetypeId.reset();
        CHECK(DescribeEnemyFields(partial).allowed == fields.allowed);
        partial = e;
        partial.baseTemplateId.reset();
        CHECK(DescribeEnemyFields(partial).allowed == fields.allowed);
        CHECK(!DescribeEnemyFields(partial).Locks(F::deathrattle));
        CHECK(!DescribeEnemyFields(partial).Locks(F::totemAura));
        ++counts.at(static_cast<std::size_t>(spec.archetype));
        for (int j = 0; j < i; ++j)
            CHECK(DescribeEnemyTemplate(static_cast<T>(j)).jsonKey != spec.jsonKey);
        cfg.enemyTemplates.push_back(e);
        groups.emplace_back().enemyTemplateId = i;
    }
    for (int i = 0; i < 17; ++i) {
        const auto a = static_cast<A>(i);
        CHECK(counts[static_cast<std::size_t>(i)] == (a == A::E1 ? 2 : a == A::E11 ? 3 : 1));
        for (int j = 0; j < i; ++j) CHECK(ArchetypeKey(a) != ArchetypeKey(static_cast<A>(j)));
    }
    Game game;
    CHECK(game.TrySetLevel(level));
    game.StartWave();
    game.Update(1.0F / 60);
    CHECK(game.Enemies().size() == 20);
    const auto legacy = DefaultEnemyTemplates();
    CHECK(legacy.size() == 4 && legacy[0].maxHp == 4 && legacy[1].maxHp == 9 &&
          legacy[2].moveSpeed == 2.45F && legacy[3].isFlying);
    for (const auto& e : legacy) {
        CHECK(!e.archetypeId && !e.baseTemplateId);
        CHECK(DescribeEnemyFields(e).allowed == FieldBit(EnemyField::Count) - 1);
    }
    for (int i = 0; i < 4; ++i) CHECK(cfg.enemyTemplates[i].transportable);
    CHECK(MakeEnemyTemplate(T::B2).baseWeight == 0 && MakeEnemyTemplate(T::B3).artsResist == 0);
    CHECK(MakeEnemyTemplate(T::B4).attackRange == 3.75F && MakeEnemyTemplate(T::B5).isFlying);
    CHECK(MakeEnemyTemplate(T::B6).baseWeight == 2 && MakeEnemyTemplate(T::E3).attackDamage > MakeEnemyTemplate(T::B4).attackDamage);
    CHECK(MakeEnemyTemplate(T::E4).openingStrikeMultiplier == 2 && MakeEnemyTemplate(T::E5).executeChargeSeconds == 5);
    CHECK(MakeEnemyTemplate(T::E6).refractionResistBonus == 70);
    const auto hammer = MakeEnemyTemplate(T::E7);
    CHECK(hammer.baseWeight == 4 && hammer.artsResist == 0 && hammer.meleeSplashMaxDeltaY == 0.75F);
    const auto mech = MakeEnemyTemplate(T::E8);
    CHECK(mech.baseWeight == 5 && mech.overloadWarmupSeconds == 1.5F &&
          mech.overloadSpeedMult == 2.5F && mech.overloadAttackSpeedMult == 2);
    CHECK(MakeEnemyTemplate(T::E9).hitCountHp == 15);
    CHECK(MakeEnemyTemplate(T::E10).unblockable && MakeEnemyTemplate(T::E10).carrierCapacity == 4);
    CHECK(MakeEnemyTemplate(T::E11_Haste).auraHasteBonus == 0.5F && MakeEnemyTemplate(T::E11_Stealth).auraRadius == 2);
    CHECK(MakeEnemyTemplate(T::E11_Deflect).deflectDistance == 3 && MakeEnemyTemplate(T::E11_Deflect).deflectReduction == 0.75F);

    const auto generation = game.LevelGeneration();
    const auto reject = [&](EnemyTemplate e) {
        cfg.enemyTemplates.front() = e;
        std::string error;
        CHECK(!game.TrySetLevel(level, &error) && !error.empty());
        CHECK(game.LevelGeneration() == generation && game.LogicTick() == 1 && game.Enemies().size() == 20);
    };
    for (int i = 0; i < 20; ++i) {
        auto e = MakeEnemyTemplate(static_cast<T>(i));
        e.canBreachObstacles = !e.canBreachObstacles;
        reject(e);
    }
    auto e = MakeEnemyTemplate(T::E1_Split);
    e.explodeDamage = 1;
    reject(e);
    e = MakeEnemyTemplate(T::E1_Explode);
    e.burnDuration = 0;
    reject(e);
    e = MakeEnemyTemplate(T::E11_Haste);
    e.totemAura = TotemAuraKind::Stealth;
    e.auraRadius = 2;
    reject(e);
    e = MakeEnemyTemplate(T::E5);
    e.executeChargeSeconds = 0;
    reject(e);
    e = MakeEnemyTemplate(T::B1);
    e.archetypeId = A::E2;
    reject(e);
    e.baseTemplateId = T::Count;
    reject(e);
    for (auto id : {T::E10, T::B5, T::E3}) {
        e = MakeEnemyTemplate(id);
        e.transportable = true;
        reject(e);
    }
    for (auto id : {T::E1_Split, T::E1_Explode, T::E9}) {
        e = MakeEnemyTemplate(id);
        e.transportable = true;
        e.maxHp = 123;
        cfg.enemyTemplates.front() = e;
        CHECK(game.TrySetLevel(level));
    }
    groups.front().enemyTemplateId = 20;
    CHECK(!game.TrySetLevel(level));
    groups.front().enemyTemplateId = -1;
    CHECK(!game.TrySetLevel(level));
    groups.front().enemyTemplateId = 0;
    e.baseTemplateId.reset();
    e.archetypeId.reset();
    e.intrinsicStealth = e.canBreachObstacles = true;
    cfg.enemyTemplates.front() = e;
    CHECK(game.TrySetLevel(level));
}
