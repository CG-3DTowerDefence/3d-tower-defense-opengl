#include "editor_fixture.h"

using namespace editor_test;

int main() {
    using F = EnemyField;
    using C = EnemyCapability;
    std::array<unsigned, 17> counts{};
    CHECK(EnemyTemplateCatalog().size() == 20);
    auto level = Fixture();
    auto& cfg = level.config;
    for (const auto& spec : EnemyTemplateCatalog()) {
        ++counts.at(static_cast<std::size_t>(spec.archetype));
        auto& value = cfg.enemyTemplates.front();
        value = MakeEnemyTemplate(spec.id);
        const auto fields = DescribeEnemyFields(value);
        const auto caps = AllowedCapabilities(spec.archetype);
        CHECK(!spec.displayName.empty() && value.archetypeId == spec.archetype && value.baseTemplateId == spec.id);
        CHECK(!(fields.required & ~fields.allowed) && !(fields.locked & ~fields.allowed));
        CHECK(fields.Locks(F::archetypeId) && fields.Locks(F::baseTemplateId));
        for (auto pair : {std::pair{C::Flying, F::flightHeight}, {C::Transportable,F::transportable},
                          {C::Ranged,F::attackRange}, {C::Deathrattle,F::deathrattle}, {C::Bleed,F::selfBleedPctPerSec},
                          {C::Stealth,F::intrinsicStealth}, {C::Execute,F::executeDamage}, {C::Refraction,F::refractionResistBonus},
                          {C::Breach,F::canBreachObstacles}, {C::Overload,F::overloadSpeedMult}, {C::HitCount,F::hitCountHp},
                          {C::Carrier,F::carrierCapacity}, {C::Aura,F::totemAura}}) {
            CHECK(fields.Allows(pair.second) == ((caps & static_cast<EnemyCapabilityMask>(pair.first)) != 0));
        }
        CHECK(fields.Allows(F::splitTemplateIndex) == (spec.id == T::E1_Split));
        CHECK(fields.Allows(F::explodeDamage) == (spec.id == T::E1_Explode));
        CHECK(fields.Allows(F::auraHasteBonus) == (spec.id == T::E11_Haste));
        CHECK(fields.Allows(F::deflectDistance) == (spec.id == T::E11_Deflect));
        CHECK(RoundTrip(level).config.enemyTemplates.front().baseTemplateId == spec.id);
        value.canBreachObstacles = !value.canBreachObstacles;
        CHECK(Rejected([&] { cfg.ValidateEnemyTemplates(); }));
    }
    for (auto count : counts) CHECK(count > 0);
    cfg.enemyTemplates.clear();
    for (int i = 1; i < 4; ++i) cfg.waves.front().groups.emplace_back().enemyTemplateId = i;
    LevelEditor editor;
    CHECK(editor.Load(level, "editor", false));
    const auto& legacy = LevelEditorData::Templates(editor.Draft().config);
    CHECK(legacy.size() == 4 && legacy[3].isFlying && !editor.IsDirty());
    CHECK(editor.Draft().config.enemyTemplates.empty() && editor.UndoDepth() == 0);
    editor.AppendTemplate(MakeEnemyTemplate(T::E1_Split));
    const auto& edited = editor.Draft().config;
    CHECK(edited.enemyTemplates.size() == 5 && editor.UndoDepth() == 1);
    for (std::size_t i = 0; i < 4; ++i) {
        CHECK(edited.enemyTemplates[i].name == legacy[i].name && !edited.enemyTemplates[i].archetypeId);
        CHECK(edited.waves[0].groups[i].enemyTemplateId == static_cast<int>(i));
    }
    editor.Undo();
    CHECK(edited.enemyTemplates.empty() && editor.RedoDepth() == 1);
    editor.Redo();
    CHECK(edited.enemyTemplates.size() == 5);
    editor.AppendTemplate(edited.enemyTemplates.back(), true);
    CHECK(edited.enemyTemplates.size() == 6 && edited.enemyTemplates[5].baseTemplateId == T::E1_Split);
    auto saved = editor.Draft();
    auto& c = saved.config;
    c.enemyTemplates.emplace_back();
    c.enemyTemplates[4].splitTemplateIndex = 6;
    c.waves.front().groups.emplace_back().enemyTemplateId = 6;
    CHECK(!TryRemoveEnemyTemplate(c, 0));
    CHECK(TryRemoveEnemyTemplate(c, 5));
    CHECK(c.enemyTemplates[4].splitTemplateIndex == 5 && c.waves[0].groups.back().enemyTemplateId == 5);
    c.waves[0].groups.pop_back();
    CHECK(!TryRemoveEnemyTemplate(c, 5));
    auto& last = c.enemyTemplates.back();
    last.name.clear();
    for (int i = 0; i < 100; ++i) last.name += "长名称";
    last.tags.assign(8, "一二三四五六七八九十ab");
    CHECK(last.tags[0].size() == 32);
    for (int weight = 0; weight <= 5; ++weight) {
        last.baseWeight = weight;
        const auto result = RoundTrip(saved).config.enemyTemplates.back();
        CHECK(result.name == last.name && result.tags == last.tags && result.baseWeight == weight);
    }
    for (int weight : {-1, 6}) {
        last.baseWeight = weight;
        CHECK(Rejected([&] { c.ValidateEnemyTemplates(); }));
    }
    return Finish();
}
