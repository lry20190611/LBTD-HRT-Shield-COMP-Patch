#pragma once

#include <string>
#include <string_view>
#include <vector>

constexpr const char* kDefaultHelper = "shield_light";

constexpr float kShieldHeightMinCm = -20.0f;
constexpr float kShieldHeightMaxCm = 20.0f;
constexpr float kShieldBackMinCm = -20.0f;
constexpr float kShieldBackMaxCm = 50.0f;
constexpr float kShieldSideMinCm = -20.0f;
constexpr float kShieldSideMaxCm = 20.0f;

constexpr float kShieldRangeScaleMin = 0.5f;
constexpr float kShieldRangeScaleMax = 3.0f;
constexpr float kShieldWidthScaleMin = 0.5f;
constexpr float kShieldWidthScaleMax = 4.0f;
constexpr float kShieldConeLengthScaleMin = 0.5f;
constexpr float kShieldConeLengthScaleMax = 3.0f;

constexpr int kShieldBeamCountMin = 1;
constexpr int kShieldBeamCountMax = 5;
constexpr float kShieldBeamSpacingMinCm = 0.0f;
constexpr float kShieldBeamSpacingMaxCm = 50.0f;
constexpr float kDefaultShieldBeamSpacingCm = 5.0f;

struct ShieldOffset {
    float heightCm = 0.0f; // up positive
    float backCm = 0.0f;   // behind the light's aim direction positive
    float sideCm = 0.0f;   // right of the light's aim direction positive
};

struct ShieldLightStyle {
    float rangeScale = 1.5f;       // LBTD light range; shield lights reach farther than gun lights by default
    float widthScale = 2.0f;       // LBTD beam/spot width
    float coneLengthScale = 2.0f;  // LBTD visible beam-cone length
};

struct ShieldBinding {
    std::string shield;
    std::string helper;
    ShieldOffset offset;
    bool autoDetected = false;
    int beamCount = kShieldBeamCountMin;
    float beamSpacingCm = kDefaultShieldBeamSpacingCm;
    ShieldLightStyle beamStyle; // effective multipliers: global default with an optional per-shield override
};

struct Config {
    bool enabled = true;
    bool forceGunLight = true;
    bool autoDetect = true;
    bool debugLog = false;
    ShieldLightStyle shieldLight;
    std::vector<ShieldBinding> bindings;
    std::vector<std::string> disabledShields;

    struct OffsetEntry {
        std::string shield;
        ShieldOffset offset;
    };
    struct BeamEntry {
        std::string shield;
        int count = kShieldBeamCountMin;
        float spacingCm = kDefaultShieldBeamSpacingCm;
    };
    struct BeamStyleEntry {
        std::string shield;
        ShieldLightStyle style;
    };
    std::vector<OffsetEntry> offsets;
    std::vector<BeamEntry> beams;
    std::vector<BeamStyleEntry> beamStyles;
};

Config BuiltinConfig();
const char* DefaultConfigText();

// Parses the text form. [shields] entries and explicit off lines are applied immediately; [shield_offsets] entries
// are kept so ApplyOffsets can attach them after XML auto-discovery has added more bindings.
void ParseConfigText(std::string_view text, Config& config);
void ApplyOffsets(Config& config);
void ApplyBeamSettings(Config& config);
void ApplyShieldBeamStyles(Config& config);

bool IsShieldDisabled(const Config& config, std::string_view shield);
const ShieldBinding* FindBinding(const Config& config, std::string_view shield);
void AddOrReplaceBinding(Config& config, const std::string& shield, const std::string& helper, bool autoDetected);

// Replaces only the [shield_offsets] section in the existing text. All other sections and comments are kept.
std::string UpdateOffsetsSection(std::string_view existingConfig, const Config& config);

// Replaces only the [shield_light] section, keeping all other text.
std::string UpdateShieldLightSection(std::string_view existingConfig, const Config& config);

// Replaces only the [shield_beam_scales] section, keeping all other text.
std::string UpdateShieldBeamScalesSection(std::string_view existingConfig, const Config& config);

// Replaces only the [shield_beams] section, keeping all other text.
std::string UpdateShieldBeamsSection(std::string_view existingConfig, const Config& config);
