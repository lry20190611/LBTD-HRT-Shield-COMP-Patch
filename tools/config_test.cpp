#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

#include "Config.h"

namespace {

int Fail(const char* message)
{
    std::fprintf(stderr, "config self-test failed: %s\n", message);
    return 1;
}

bool Near(float a, float b)
{
    return std::fabs(a - b) < 0.001f;
}

} // namespace

int main()
{
    Config defaults;
    ParseConfigText(DefaultConfigText(), defaults);
    ApplyOffsets(defaults);
    ApplyBeamSettings(defaults);
    ApplyShieldBeamStyles(defaults);
    if (defaults.bindings.size() != 3 || !defaults.enabled || !defaults.forceGunLight || !defaults.autoDetect ||
        !defaults.debugLog) {
        return Fail("default values");
    }
    if (!Near(defaults.shieldLight.rangeScale, 1.5f) || !Near(defaults.shieldLight.widthScale, 2.0f) ||
        !Near(defaults.shieldLight.coneLengthScale, 2.0f) || !Near(kShieldBeamSpacingMaxCm, 50.0f)) {
        return Fail("default shield beam scales");
    }
    const ShieldBinding* defaultHs = FindBinding(defaults, "HRT Shield HS Lvl IIIA");
    const ShieldBinding* defaultRifle = FindBinding(defaults, "HRT Shield Rifle Lvl III++");
    const ShieldBinding* defaultFbi = FindBinding(defaults, "FBI Shield HS Lvl IIIA");
    if (!defaultHs || !Near(defaultHs->offset.heightCm, 0.60f) || !Near(defaultHs->offset.backCm, -6.70f) ||
        !Near(defaultHs->offset.sideCm, -3.80f) || !defaultRifle ||
        !Near(defaultRifle->offset.heightCm, 6.70f) || !Near(defaultRifle->offset.backCm, -7.30f) ||
        !Near(defaultRifle->offset.sideCm, -3.80f) || !defaultFbi ||
        !Near(defaultFbi->offset.heightCm, 0.60f) || !Near(defaultFbi->offset.backCm, -6.70f) ||
        !Near(defaultFbi->offset.sideCm, -3.80f)) {
        return Fail("default tuned offsets");
    }
    if (defaultHs->beamCount != 2 || !Near(defaultHs->beamSpacingCm, 36.90f) || defaultRifle->beamCount != 4 ||
        !Near(defaultRifle->beamSpacingCm, 3.70f) || defaultFbi->beamCount != 2 ||
        !Near(defaultFbi->beamSpacingCm, 36.90f)) {
        return Fail("default extra beams");
    }
    if (!Near(defaultHs->offset.heightCm, defaultFbi->offset.heightCm) ||
        !Near(defaultHs->offset.backCm, defaultFbi->offset.backCm) ||
        !Near(defaultHs->offset.sideCm, defaultFbi->offset.sideCm) ||
        defaultHs->beamCount != defaultFbi->beamCount ||
        !Near(defaultHs->beamSpacingCm, defaultFbi->beamSpacingCm) ||
        !Near(defaultHs->beamStyle.rangeScale, defaultFbi->beamStyle.rangeScale) ||
        !Near(defaultHs->beamStyle.widthScale, defaultFbi->beamStyle.widthScale) ||
        !Near(defaultHs->beamStyle.coneLengthScale, defaultFbi->beamStyle.coneLengthScale)) {
        return Fail("FBI and HRT HS defaults must match");
    }
    for (const ShieldBinding& binding : defaults.bindings) {
        if (!Near(binding.beamStyle.rangeScale, 1.5f) || !Near(binding.beamStyle.widthScale, 2.0f) ||
            !Near(binding.beamStyle.coneLengthScale, 2.0f)) {
            return Fail("default per-shield beam style");
        }
    }
    const Config builtin = BuiltinConfig();
    const ShieldBinding* builtinHs = FindBinding(builtin, "HRT Shield HS Lvl IIIA");
    const ShieldBinding* builtinRifle = FindBinding(builtin, "HRT Shield Rifle Lvl III++");
    const ShieldBinding* builtinFbi = FindBinding(builtin, "FBI Shield HS Lvl IIIA");
    if (!builtin.debugLog || !builtinHs || !Near(builtinHs->offset.backCm, -6.70f) || builtinHs->beamCount != 2 ||
        !Near(builtinHs->beamSpacingCm, 36.90f) || !builtinRifle ||
        !Near(builtinRifle->offset.backCm, -7.30f) || builtinRifle->beamCount != 4 ||
        !Near(builtinRifle->beamSpacingCm, 3.70f) || !builtinFbi ||
        !Near(builtinFbi->offset.backCm, -6.70f) || builtinFbi->beamCount != 2 ||
        !Near(builtinFbi->beamSpacingCm, 36.90f)) {
        return Fail("built-in defaults");
    }
    if (!Near(builtinHs->offset.backCm, builtinFbi->offset.backCm) ||
        builtinHs->beamCount != builtinFbi->beamCount ||
        !Near(builtinHs->beamSpacingCm, builtinFbi->beamSpacingCm)) {
        return Fail("built-in FBI and HRT HS defaults must match");
    }

    constexpr std::string_view custom = R"INI(
[general]
enabled=0
force_gun_light=0
auto_detect=0
debug_log=1

[shields]
A Shield=off
B Shield=on
C Shield=custom_helper

[shield_offsets]
B Shield=1.5,-2,3
C Shield=99,99,99

[shield_light]
range_scale=2.25
width_scale=9
cone_length_scale=9

[shield_beams]
B Shield=3,8.5
C Shield=9,99

[shield_beam_scales]
B Shield=2.25,1.5,2.75
C Shield=9,0.1,9
)INI";
    Config config;
    ParseConfigText(custom, config);
    ApplyOffsets(config);
    ApplyBeamSettings(config);
    ApplyShieldBeamStyles(config);
    if (config.enabled || config.forceGunLight || config.autoDetect || !config.debugLog) {
        return Fail("general switches");
    }
    if (config.bindings.size() != 2 || !IsShieldDisabled(config, "A Shield")) {
        return Fail("disable handling");
    }
    const ShieldBinding* b = FindBinding(config, "B Shield");
    const ShieldBinding* c = FindBinding(config, "c shield");
    if (!b || b->helper != "shield_light" || !Near(b->offset.heightCm, 1.5f) || !Near(b->offset.backCm, -2.0f) ||
        !Near(b->offset.sideCm, 3.0f)) {
        return Fail("B binding/offset");
    }
    if (!c || c->helper != "custom_helper" || !Near(c->offset.heightCm, kShieldHeightMaxCm) ||
        !Near(c->offset.backCm, kShieldBackMaxCm) || !Near(c->offset.sideCm, kShieldSideMaxCm)) {
        return Fail("C helper/offset clamp");
    }
    if (!Near(config.shieldLight.rangeScale, 2.25f) || !Near(config.shieldLight.widthScale, kShieldWidthScaleMax) ||
        !Near(config.shieldLight.coneLengthScale, kShieldConeLengthScaleMax)) {
        return Fail("shield beam scale parsing");
    }
    if (!Near(b->beamStyle.rangeScale, 2.25f) || !Near(b->beamStyle.widthScale, 1.5f) ||
        !Near(b->beamStyle.coneLengthScale, 2.75f)) {
        return Fail("per-shield beam style parsing");
    }
    if (!Near(c->beamStyle.rangeScale, kShieldRangeScaleMax) || !Near(c->beamStyle.widthScale, kShieldWidthScaleMin) ||
        !Near(c->beamStyle.coneLengthScale, kShieldConeLengthScaleMax)) {
        return Fail("per-shield beam style clamp");
    }
    if (b->beamCount != 3 || !Near(b->beamSpacingCm, 8.5f) || c->beamCount != kShieldBeamCountMax ||
        !Near(c->beamSpacingCm, kShieldBeamSpacingMaxCm)) {
        return Fail("shield extra-beam parsing");
    }

    // Offsets can belong to a shield that XML discovery will add later.
    Config pending;
    ParseConfigText("[shield_offsets]\nLate Shield=4,5,6\n", pending);
    if (FindBinding(pending, "Late Shield")) return Fail("offset section must not create a binding");
    AddOrReplaceBinding(pending, "Late Shield", "shield_light", true);
    ApplyOffsets(pending);
    ApplyShieldBeamStyles(pending);
    const ShieldBinding* late = FindBinding(pending, "Late Shield");
    if (!late || !late->autoDetected || !Near(late->offset.heightCm, 4.0f) || !Near(late->offset.backCm, 5.0f) ||
        !Near(late->offset.sideCm, 6.0f) || !Near(late->beamStyle.rangeScale, 1.5f) ||
        !Near(late->beamStyle.widthScale, 2.0f) || !Near(late->beamStyle.coneLengthScale, 2.0f)) {
        return Fail("pending offset after auto binding");
    }

    constexpr std::string_view existing = R"INI(; keep this comment
[general]
auto_detect=1

[shield_offsets]
Late Shield=99,99,99

[shield_light]
range_scale=9
width_scale=9
cone_length_scale=9

[shield_beams]
Late Shield=9,99

[shield_beam_scales]
Late Shield=9,9,9

[extra]
keep=1
)INI";
    Config saved;
    ParseConfigText(existing, saved);
    AddOrReplaceBinding(saved, "Late Shield", "shield_light", true);
    ShieldBinding* savedBinding = nullptr;
    for (ShieldBinding& binding : saved.bindings) {
        if (binding.shield == "Late Shield") savedBinding = &binding;
    }
    if (!savedBinding) return Fail("save binding");
    savedBinding->offset = {1.25f, -3.5f, 7.75f};
    savedBinding->beamCount = 4;
    savedBinding->beamSpacingCm = 7.25f;
    savedBinding->beamStyle = {2.0f, 1.25f, 2.5f};
    saved.shieldLight = {2.0f, 1.25f, 2.5f};
    std::string updated = UpdateOffsetsSection(existing, saved);
    updated = UpdateShieldLightSection(updated, saved);
    updated = UpdateShieldBeamScalesSection(updated, saved);
    updated = UpdateShieldBeamsSection(updated, saved);
    if (updated.find("; keep this comment") == std::string::npos || updated.find("[extra]") == std::string::npos ||
        updated.find("keep=1") == std::string::npos) {
        return Fail("preserve existing sections/comments");
    }
    Config reparsed;
    ParseConfigText(updated, reparsed);
    AddOrReplaceBinding(reparsed, "Late Shield", "shield_light", true); // what XML auto-discovery does
    ApplyOffsets(reparsed);
    ApplyBeamSettings(reparsed);
    ApplyShieldBeamStyles(reparsed);
    const ShieldBinding* roundTrip = FindBinding(reparsed, "Late Shield");
    if (!roundTrip || !Near(roundTrip->offset.heightCm, 1.25f) || !Near(roundTrip->offset.backCm, -3.5f) ||
        !Near(roundTrip->offset.sideCm, 7.75f)) {
        return Fail("offsets round trip");
    }
    if (!Near(reparsed.shieldLight.rangeScale, 2.0f) || !Near(reparsed.shieldLight.widthScale, 1.25f) ||
        !Near(reparsed.shieldLight.coneLengthScale, 2.5f)) {
        return Fail("shield beam scale round trip");
    }
    if (!roundTrip || roundTrip->beamCount != 4 || !Near(roundTrip->beamSpacingCm, 7.25f)) {
        return Fail("shield extra-beam round trip");
    }
    if (!roundTrip || !Near(roundTrip->beamStyle.rangeScale, 2.0f) || !Near(roundTrip->beamStyle.widthScale, 1.25f) ||
        !Near(roundTrip->beamStyle.coneLengthScale, 2.5f)) {
        return Fail("per-shield beam style round trip");
    }
    if (updated.find("Late Shield=99,99,99") != std::string::npos) {
        return Fail("old offsets section not removed");
    }
    if (updated.find("range_scale=9") != std::string::npos) {
        return Fail("old shield light section not removed");
    }
    if (updated.find("Late Shield=9,99") != std::string::npos) {
        return Fail("old shield beam section not removed");
    }
    if (updated.find("Late Shield=9,9,9") != std::string::npos) {
        return Fail("old shield beam scale section not removed");
    }

    std::puts("config self-test: ok");
    return 0;
}
