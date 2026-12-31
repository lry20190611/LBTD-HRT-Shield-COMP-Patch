#include "Config.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

bool EqualsNoCase(std::string_view a, std::string_view b)
{
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        unsigned char ca = static_cast<unsigned char>(a[i]);
        unsigned char cb = static_cast<unsigned char>(b[i]);
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb - 'A' + 'a');
        if (ca != cb) {
            return false;
        }
    }
    return true;
}

std::string Trim(std::string_view text)
{
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && (text[begin] == ' ' || text[begin] == '\t' || text[begin] == '\r' || text[begin] == '\n')) {
        ++begin;
    }
    while (end > begin &&
           (text[end - 1] == ' ' || text[end - 1] == '\t' || text[end - 1] == '\r' || text[end - 1] == '\n')) {
        --end;
    }
    return std::string(text.substr(begin, end - begin));
}

std::string LowerAscii(std::string text)
{
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return text;
}

std::string Unquote(std::string text)
{
    text = Trim(text);
    if (text.size() >= 2 && ((text.front() == '"' && text.back() == '"') ||
                             (text.front() == '\'' && text.back() == '\''))) {
        text = text.substr(1, text.size() - 2);
    }
    return text;
}

bool ParseBool(const std::string& text, bool fallback)
{
    const std::string value = LowerAscii(Trim(text));
    if (value == "1" || value == "on" || value == "yes" || value == "true") {
        return true;
    }
    if (value == "0" || value == "off" || value == "no" || value == "false") {
        return false;
    }
    return fallback;
}

float ClampOffset(float value, float min, float max)
{
    return std::clamp(value, min, max);
}

bool ParseOffset(std::string_view text, ShieldOffset& offset)
{
    const std::string value = Unquote(std::string(text));
    const char* p = value.c_str();
    auto skipSpaces = [&]() {
        while (*p == ' ' || *p == '\t') ++p;
    };
    float values[3] = {};
    for (int i = 0; i < 3; ++i) {
        if (i > 0) {
            skipSpaces();
            if (*p != ',') {
                return false;
            }
            ++p;
        }
        const char* begin = p;
        char* end = nullptr;
        values[i] = std::strtof(begin, &end);
        if (end == begin) {
            return false;
        }
        p = end;
    }
    skipSpaces();
    if (*p != '\0') {
        return false;
    }
    const float height = values[0];
    const float back = values[1];
    const float side = values[2];
    if (!std::isfinite(height) || !std::isfinite(back) || !std::isfinite(side)) {
        return false;
    }
    offset.heightCm = ClampOffset(height, kShieldHeightMinCm, kShieldHeightMaxCm);
    offset.backCm = ClampOffset(back, kShieldBackMinCm, kShieldBackMaxCm);
    offset.sideCm = ClampOffset(side, kShieldSideMinCm, kShieldSideMaxCm);
    return true;
}

float ParseStoredFloat(std::string_view text, float fallback, float min, float max)
{
    const std::string value = Unquote(std::string(text));
    const char* begin = value.c_str();
    char* end = nullptr;
    const float parsed = std::strtof(begin, &end);
    if (end == begin || !std::isfinite(parsed)) {
        return fallback;
    }
    while (*end == ' ' || *end == '\t') {
        ++end;
    }
    if (*end != '\0') {
        return fallback;
    }
    return ClampOffset(parsed, min, max);
}

bool ParseBeamEntry(std::string_view text, int& count, float& spacingCm)
{
    const std::string value = Unquote(std::string(text));
    const char* p = value.c_str();
    char* end = nullptr;
    const long parsedCount = std::strtol(p, &end, 10);
    if (end == p) {
        return false;
    }
    p = end;
    while (*p == ' ' || *p == '\t') ++p;
    if (*p != ',') {
        return false;
    }
    ++p;
    while (*p == ' ' || *p == '\t') ++p;
    char* spacingEnd = nullptr;
    const float parsedSpacing = std::strtof(p, &spacingEnd);
    if (spacingEnd == p || !std::isfinite(parsedSpacing)) {
        return false;
    }
    p = spacingEnd;
    while (*p == ' ' || *p == '\t') ++p;
    if (*p != '\0') {
        return false;
    }
    count = parsedCount < kShieldBeamCountMin ? kShieldBeamCountMin
           : parsedCount > kShieldBeamCountMax ? kShieldBeamCountMax
                                               : static_cast<int>(parsedCount);
    spacingCm = ClampOffset(parsedSpacing, kShieldBeamSpacingMinCm, kShieldBeamSpacingMaxCm);
    return true;
}

bool ParseBeamStyleEntry(std::string_view text, ShieldLightStyle& style)
{
    const std::string value = Unquote(std::string(text));
    const char* p = value.c_str();
    float values[3] = {};
    for (int i = 0; i < 3; ++i) {
        if (i > 0) {
            while (*p == ' ' || *p == '\t') ++p;
            if (*p != ',') {
                return false;
            }
            ++p;
        }
        while (*p == ' ' || *p == '\t') ++p;
        char* end = nullptr;
        values[i] = std::strtof(p, &end);
        if (end == p || !std::isfinite(values[i])) {
            return false;
        }
        p = end;
    }
    while (*p == ' ' || *p == '\t') ++p;
    if (*p != '\0') {
        return false;
    }
    style.rangeScale = ClampOffset(values[0], kShieldRangeScaleMin, kShieldRangeScaleMax);
    style.widthScale = ClampOffset(values[1], kShieldWidthScaleMin, kShieldWidthScaleMax);
    style.coneLengthScale = ClampOffset(values[2], kShieldConeLengthScaleMin, kShieldConeLengthScaleMax);
    return true;
}

std::string ReplaceSection(std::string_view existingConfig, std::string_view wantedSection,
                           const std::vector<std::string>& bodyLines)
{
    const std::string wanted = LowerAscii(std::string(wantedSection));
    std::vector<std::string> kept;
    bool skipping = false;
    size_t position = 0;
    while (position <= existingConfig.size()) {
        size_t end = existingConfig.find('\n', position);
        if (end == std::string_view::npos) {
            end = existingConfig.size();
        }
        size_t lineEnd = end;
        if (lineEnd > position && existingConfig[lineEnd - 1] == '\r') {
            --lineEnd;
        }
        const std::string line(existingConfig.substr(position, lineEnd - position));
        position = end == existingConfig.size() ? existingConfig.size() + 1 : end + 1;
        const std::string trimmed = Trim(line);
        if (trimmed.size() >= 2 && trimmed.front() == '[' && trimmed.back() == ']') {
            const std::string section = LowerAscii(Trim(std::string_view(trimmed).substr(1, trimmed.size() - 2)));
            skipping = section == wanted;
        }
        if (!skipping) {
            kept.push_back(line);
        }
    }
    while (!kept.empty() && Trim(kept.back()).empty()) {
        kept.pop_back();
    }
    if (!kept.empty()) {
        kept.push_back({});
    }
    kept.push_back("[" + std::string(wantedSection) + "]");
    kept.insert(kept.end(), bodyLines.begin(), bodyLines.end());

    std::string out;
    out.reserve(existingConfig.size() + 512);
    for (const std::string& keptLine : kept) {
        out += keptLine;
        out += "\r\n";
    }
    return out;
}

constexpr const char* kDefaultConfig =
    "; LBTD & HRT Shield COMP Patch\r\n"
    ";\r\n"
    "; [shields] lines bind a shield equipment template to the helper/attachSlot on that shield\r\n"
    "; whose world position Lights_Show should use as the tactical-light origin.\r\n"
    "; A bare name or an empty/on/1 value uses shield_light. Set a value to off to disable that line.\r\n"
    "; auto_detect adds shields found in equipment XML with RenderObject3D attachSlot=\"shield_light\".\r\n"
    "; Restart the game after editing this file.\r\n"
    "\r\n"
    "[general]\r\n"
    "enabled=1\r\n"
    "force_gun_light=1\r\n"
    "auto_detect=1\r\n"
    "debug_log=1\r\n"
    "\r\n"
    "[shields]\r\n"
    "HRT Shield HS Lvl IIIA=shield_light\r\n"
    "HRT Shield Rifle Lvl III++=shield_light\r\n"
    "FBI Shield HS Lvl IIIA=shield_light\r\n"
    "; Add other shields here, for example:\r\n"
    "; My Custom Shield=shield_light\r\n"
    "\r\n"
    "[shield_offsets]\r\n"
    "; Centimetres: height (up +), back (behind +), side (right +). 0,0,0 is the exact shield_light helper.\r\n"
    "HRT Shield HS Lvl IIIA=0.60,-6.70,-3.80\r\n"
    "HRT Shield Rifle Lvl III++=6.70,-7.30,-3.80\r\n"
    "FBI Shield HS Lvl IIIA=0.60,-6.70,-3.80\r\n"
    "\r\n"
    "[shield_light]\r\n"
    "; Default multipliers for shields without their own [shield_beam_scales] entry (1.0 = use LBTD's setting).\r\n"
    "; Range also controls how far this tactical light can blind.\r\n"
    "range_scale=1.50\r\n"
    "width_scale=2.00\r\n"
    "cone_length_scale=2.00\r\n"
    "\r\n"
    "[shield_beam_scales]\r\n"
    "; Per-shield multipliers on LBTD's current light style: range, beam width, cone length (1.0 = use LBTD's setting).\r\n"
    "; Range and beam width also change LBTD's blind cone for shield lights.\r\n"
    "HRT Shield HS Lvl IIIA=1.50,2.00,2.00\r\n"
    "HRT Shield Rifle Lvl III++=1.50,2.00,2.00\r\n"
    "FBI Shield HS Lvl IIIA=1.50,2.00,2.00\r\n"
    "\r\n"
    "[shield_beams]\r\n"
    "; Total light columns (1..5, including the main LBTD beam), spacing in cm (0..50) along the light's right axis.\r\n"
    "; Extra columns are visual-only; the main LBTD beam keeps blind/strobe logic.\r\n"
    "HRT Shield HS Lvl IIIA=2,36.90\r\n"
    "HRT Shield Rifle Lvl III++=4,3.70\r\n"
    "FBI Shield HS Lvl IIIA=2,36.90\r\n";

} // namespace

Config BuiltinConfig()
{
    Config config;
    config.debugLog = true;
    config.bindings = {
        {"HRT Shield HS Lvl IIIA", kDefaultHelper, {0.60f, -6.70f, -3.80f}, false, 2, 36.90f},
        {"HRT Shield Rifle Lvl III++", kDefaultHelper, {6.70f, -7.30f, -3.80f}, false, 4, 3.70f},
        {"FBI Shield HS Lvl IIIA", kDefaultHelper, {0.60f, -6.70f, -3.80f}, false, 2, 36.90f},
    };
    return config;
}

const char* DefaultConfigText()
{
    return kDefaultConfig;
}

void AddOrReplaceBinding(Config& config, const std::string& shield, const std::string& helper, bool autoDetected)
{
    config.disabledShields.erase(
        std::remove_if(config.disabledShields.begin(), config.disabledShields.end(),
                       [&](const std::string& disabled) { return EqualsNoCase(disabled, shield); }),
        config.disabledShields.end());
    for (ShieldBinding& binding : config.bindings) {
        if (EqualsNoCase(binding.shield, shield)) {
            binding.helper = helper;
            binding.autoDetected = autoDetected;
            return;
        }
    }
    config.bindings.push_back({shield, helper, {}, autoDetected});
}

void ParseConfigText(std::string_view text, Config& config)
{
    config = Config{};
    std::string section;
    size_t position = 0;
    while (position <= text.size()) {
        size_t end = text.find('\n', position);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        std::string line = Trim(text.substr(position, end - position));
        position = end == text.size() ? text.size() + 1 : end + 1;
        if (line.empty() || line[0] == ';' || line[0] == '#') {
            continue;
        }
        if (line.size() >= 2 && line.front() == '[' && line.back() == ']') {
            section = LowerAscii(Trim(std::string_view(line).substr(1, line.size() - 2)));
            continue;
        }
        const size_t equals = line.find('=');
        if (section == "general") {
            if (equals == std::string::npos) {
                continue;
            }
            const std::string key = LowerAscii(Trim(std::string_view(line).substr(0, equals)));
            const std::string value = Unquote(line.substr(equals + 1));
            if (key == "enabled") {
                config.enabled = ParseBool(value, config.enabled);
            } else if (key == "force_gun_light") {
                config.forceGunLight = ParseBool(value, config.forceGunLight);
            } else if (key == "auto_detect") {
                config.autoDetect = ParseBool(value, config.autoDetect);
            } else if (key == "debug_log") {
                config.debugLog = ParseBool(value, config.debugLog);
            }
        } else if (section == "shields") {
            std::string shield = Unquote(equals == std::string::npos ? line : line.substr(0, equals));
            std::string value = equals == std::string::npos ? std::string{} : Unquote(line.substr(equals + 1));
            if (shield.empty()) {
                continue;
            }
            const std::string lowered = LowerAscii(value);
            if (lowered == "off" || lowered == "0" || lowered == "no" || lowered == "false" ||
                lowered == "none") {
                config.bindings.erase(
                    std::remove_if(config.bindings.begin(), config.bindings.end(),
                                   [&](const ShieldBinding& binding) {
                                       return EqualsNoCase(binding.shield, shield);
                                   }),
                    config.bindings.end());
                const bool alreadyDisabled =
                    std::any_of(config.disabledShields.begin(), config.disabledShields.end(),
                                [&](const std::string& disabled) { return EqualsNoCase(disabled, shield); });
                if (!alreadyDisabled) {
                    config.disabledShields.push_back(shield);
                }
                continue;
            }
            std::string helper = value;
            if (helper.empty() || lowered == "on" || lowered == "1" || lowered == "yes" ||
                lowered == "true" || lowered == "default") {
                helper = kDefaultHelper;
            }
            AddOrReplaceBinding(config, shield, helper, false);
        } else if (section == "shield_offsets") {
            if (equals == std::string::npos) {
                continue;
            }
            const std::string shield = Unquote(line.substr(0, equals));
            ShieldOffset offset;
            if (shield.empty() || !ParseOffset(line.substr(equals + 1), offset)) {
                continue;
            }
            bool replaced = false;
            for (Config::OffsetEntry& entry : config.offsets) {
                if (EqualsNoCase(entry.shield, shield)) {
                    entry.shield = shield;
                    entry.offset = offset;
                    replaced = true;
                    break;
                }
            }
            if (!replaced) {
                config.offsets.push_back({shield, offset});
            }
        } else if (section == "shield_light") {
            if (equals == std::string::npos) {
                continue;
            }
            const std::string key = LowerAscii(Trim(std::string_view(line).substr(0, equals)));
            const std::string value = line.substr(equals + 1);
            if (key == "range_scale") {
                config.shieldLight.rangeScale =
                    ParseStoredFloat(value, config.shieldLight.rangeScale, kShieldRangeScaleMin, kShieldRangeScaleMax);
            } else if (key == "width_scale") {
                config.shieldLight.widthScale =
                    ParseStoredFloat(value, config.shieldLight.widthScale, kShieldWidthScaleMin, kShieldWidthScaleMax);
            } else if (key == "cone_length_scale") {
                config.shieldLight.coneLengthScale = ParseStoredFloat(
                    value, config.shieldLight.coneLengthScale, kShieldConeLengthScaleMin, kShieldConeLengthScaleMax);
            }
        } else if (section == "shield_beams") {
            if (equals == std::string::npos) {
                continue;
            }
            const std::string shield = Unquote(line.substr(0, equals));
            int count = kShieldBeamCountMin;
            float spacingCm = kDefaultShieldBeamSpacingCm;
            if (shield.empty() || !ParseBeamEntry(line.substr(equals + 1), count, spacingCm)) {
                continue;
            }
            bool replaced = false;
            for (Config::BeamEntry& entry : config.beams) {
                if (EqualsNoCase(entry.shield, shield)) {
                    entry.shield = shield;
                    entry.count = count;
                    entry.spacingCm = spacingCm;
                    replaced = true;
                    break;
                }
            }
            if (!replaced) {
                config.beams.push_back({shield, count, spacingCm});
            }
        } else if (section == "shield_beam_scales") {
            if (equals == std::string::npos) {
                continue;
            }
            const std::string shield = Unquote(line.substr(0, equals));
            ShieldLightStyle style;
            if (shield.empty() || !ParseBeamStyleEntry(line.substr(equals + 1), style)) {
                continue;
            }
            bool replaced = false;
            for (Config::BeamStyleEntry& entry : config.beamStyles) {
                if (EqualsNoCase(entry.shield, shield)) {
                    entry.shield = shield;
                    entry.style = style;
                    replaced = true;
                    break;
                }
            }
            if (!replaced) {
                config.beamStyles.push_back({shield, style});
            }
        }
    }
}

void ApplyOffsets(Config& config)
{
    for (ShieldBinding& binding : config.bindings) {
        for (const Config::OffsetEntry& entry : config.offsets) {
            if (EqualsNoCase(entry.shield, binding.shield)) {
                binding.offset = entry.offset;
            }
        }
    }
}

void ApplyBeamSettings(Config& config)
{
    for (ShieldBinding& binding : config.bindings) {
        for (const Config::BeamEntry& entry : config.beams) {
            if (EqualsNoCase(entry.shield, binding.shield)) {
                binding.beamCount = entry.count;
                binding.beamSpacingCm = entry.spacingCm;
            }
        }
    }
}

void ApplyShieldBeamStyles(Config& config)
{
    for (ShieldBinding& binding : config.bindings) {
        binding.beamStyle = config.shieldLight;
        for (const Config::BeamStyleEntry& entry : config.beamStyles) {
            if (EqualsNoCase(entry.shield, binding.shield)) {
                binding.beamStyle = entry.style;
            }
        }
    }
}

bool IsShieldDisabled(const Config& config, std::string_view shield)
{
    return std::any_of(config.disabledShields.begin(), config.disabledShields.end(),
                       [&](const std::string& disabled) { return EqualsNoCase(disabled, shield); });
}

const ShieldBinding* FindBinding(const Config& config, std::string_view shield)
{
    for (const ShieldBinding& binding : config.bindings) {
        if (EqualsNoCase(binding.shield, shield)) {
            return &binding;
        }
    }
    return nullptr;
}

std::string UpdateOffsetsSection(std::string_view existingConfig, const Config& config)
{
    std::vector<std::string> body;
    body.emplace_back("; Centimetres: height (up +), back (behind +), side (right +). 0,0,0 is the exact "
                      "shield_light helper.");
    char line[1024];
    for (const ShieldBinding& binding : config.bindings) {
        std::snprintf(line, sizeof(line), "%s=%.2f,%.2f,%.2f", binding.shield.c_str(), binding.offset.heightCm,
                      binding.offset.backCm, binding.offset.sideCm);
        body.emplace_back(line);
    }
    return ReplaceSection(existingConfig, "shield_offsets", body);
}

std::string UpdateShieldLightSection(std::string_view existingConfig, const Config& config)
{
    char range[64] = {};
    char width[64] = {};
    char coneLength[64] = {};
    std::snprintf(range, sizeof(range), "range_scale=%.2f", config.shieldLight.rangeScale);
    std::snprintf(width, sizeof(width), "width_scale=%.2f", config.shieldLight.widthScale);
    std::snprintf(coneLength, sizeof(coneLength), "cone_length_scale=%.2f", config.shieldLight.coneLengthScale);
    const std::vector<std::string> body = {
        "; Default multipliers for shields without their own [shield_beam_scales] entry (1.0 = use LBTD's setting).",
        "; Range also controls how far this tactical light can blind.",
        range,
        width,
        coneLength,
    };
    return ReplaceSection(existingConfig, "shield_light", body);
}

std::string UpdateShieldBeamScalesSection(std::string_view existingConfig, const Config& config)
{
    std::vector<std::string> body = {
        "; Per-shield multipliers on LBTD's current light style: range, beam width, cone length (1.0 = use LBTD's "
        "setting).",
        "; Range and beam width also change LBTD's blind cone for shield lights.",
    };
    char line[512] = {};
    for (const ShieldBinding& binding : config.bindings) {
        std::snprintf(line, sizeof(line), "%s=%.2f,%.2f,%.2f", binding.shield.c_str(),
                      binding.beamStyle.rangeScale, binding.beamStyle.widthScale, binding.beamStyle.coneLengthScale);
        body.emplace_back(line);
    }
    return ReplaceSection(existingConfig, "shield_beam_scales", body);
}

std::string UpdateShieldBeamsSection(std::string_view existingConfig, const Config& config)
{
    std::vector<std::string> body = {
        "; Total light columns (1..5, including the main LBTD beam), spacing in cm (0..50) along the light's right "
        "axis.",
        "; Extra columns are visual-only; the main LBTD beam keeps blind/strobe logic.",
    };
    char line[512] = {};
    for (const ShieldBinding& binding : config.bindings) {
        std::snprintf(line, sizeof(line), "%s=%d,%.2f", binding.shield.c_str(), binding.beamCount,
                      binding.beamSpacingCm);
        body.emplace_back(line);
    }
    return ReplaceSection(existingConfig, "shield_beams", body);
}
