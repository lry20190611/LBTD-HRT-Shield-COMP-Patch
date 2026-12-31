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

struct ShieldOffset {
    float heightCm = 0.0f; // up positive
    float backCm = 0.0f;   // behind the light's aim direction positive
    float sideCm = 0.0f;   // right of the light's aim direction positive
};

struct ShieldBinding {
    std::string shield;
    std::string helper;
    ShieldOffset offset;
    bool autoDetected = false;
};

struct Config {
    bool enabled = true;
    bool forceGunLight = true;
    bool autoDetect = true;
    bool debugLog = false;
    std::vector<ShieldBinding> bindings;
    std::vector<std::string> disabledShields;

    struct OffsetEntry {
        std::string shield;
        ShieldOffset offset;
    };
    std::vector<OffsetEntry> offsets;
};

Config BuiltinConfig();
const char* DefaultConfigText();

// Parses the text form. [shields] entries and explicit off lines are applied immediately; [shield_offsets] entries
// are kept so ApplyOffsets can attach them after XML auto-discovery has added more bindings.
void ParseConfigText(std::string_view text, Config& config);
void ApplyOffsets(Config& config);

bool IsShieldDisabled(const Config& config, std::string_view shield);
const ShieldBinding* FindBinding(const Config& config, std::string_view shield);
void AddOrReplaceBinding(Config& config, const std::string& shield, const std::string& helper, bool autoDetected);

// Replaces only the [shield_offsets] section in the existing text. All other sections and comments are kept.
std::string UpdateOffsetsSection(std::string_view existingConfig, const Config& config);
