// LBTD & HRT Shield COMP Patch
//
// Light Blind - Tactical Dazzle (LBTD) drives its tactical light and flashbang-style blindness from Lights_Show.
// This patch deliberately does not copy that code. At runtime it finds LBTD's Lights_Show in the loaded
// dk2_lightblind.dll, replaces only its light origin with the equipped shield's shield_light helper-node position, and
// lets LBTD continue to handle styles, strobe/engagement, light cones, blind stacking, sounds and stun application.
//
// For a bound shield whose operator carries a firearm without a stock light, the patch temporarily marks that
// firearm template as light-capable around Human_Client::Update. LBTD's own update then creates its light as usual.
// Only the current trooper's update sees the temporary flag; it is restored in the matching post hook.
//
// Light Blind has no exported integration API. The loader inside LBTDLocator.cpp resolves Lights_Show from the
// loaded module's implementation (the unique phase constant plus PE exception data), not from fixed module RVAs.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "LBTDLocator.h"
#include "dk2ml.hpp"

#ifndef PLUGIN_VERSION
#define PLUGIN_VERSION "1.0.0"
#endif

DK2ML_PLUGIN_MANIFEST(3, "LBTD&HRT Shield COMP Patch", PLUGIN_VERSION, "20190611", "", 116);

namespace {

struct Vec3 {
    float x, y, z;
};

struct Binding {
    std::string shield;
    std::string helper;
};

struct Config {
    bool enabled = true;
    bool forceGunLight = true;
    bool debugLog = false;
    std::vector<Binding> bindings;
};

struct GameFields {
    // Human_Client / equipment layout.
    int32_t inventoryOffset = -1;
    int32_t equippedOffset = -1;
    int32_t inventoryCount = 0;
    int32_t clientSlotSize = 0;
    int32_t pItemOffset = -1;
    int32_t slotStateOffset = -1;
    int32_t templateNameOffset = -1; // Equipment_Template::name + HashedString::m_pString
    int32_t templateTypeOffset = -1;
    int32_t hasLaserOffset = -1;
    int32_t shieldType = -1;
    int32_t firearmType = -1;
    int32_t equippedState = -1;
    int32_t goodguyType = -1;
    int32_t entityTemplateOffset = -1;
    int32_t humanTemplateTypeOffset = -1;
    int32_t entityIdOffset = -1;
    int32_t entityOriginOffset = -1;
    // The helper node's matGlobal is relative to the character. Compose it with this world transform.
    int32_t entityLeftOffset = -1;
    int32_t entityUpOffset = -1;
    int32_t entityForwardOffset = -1;
    int32_t entityScaleOffset = -1;

    // Game-level laser objects used only to undo the laser side effect of artificially setting hasLaser.
    int32_t laserRayOffset = -1;
    int32_t laserLightOffset = -1;
    int32_t renderQuadOffset = -1;
    int32_t renderQuadVOffset = -1;
    int32_t vertexSize = 0;
    int32_t vertexColorOffset = -1;
    int32_t lightDisabledOffset = -1;
    int32_t lightDataChangedOffset = -1;

    // KHM skeleton attachment used as the light origin.
    int32_t matGlobalOffset = -1;
    int32_t matrixRowsOffset = -1;
    int32_t vector4WOffset = -1;
    int32_t vector4Size = 0;

    bool hasEditor = false;
    bool lookupReady = false;
    bool forceReady = false;
    bool laserSuppressReady = false;
};

struct ShieldUse {
    const Binding* binding = nullptr;
    int slot = -1;
    const void* node = nullptr;
};

constexpr const char* kDefaultHelper = "shield_light";
constexpr int kMaxLoggedHumans = 64;
constexpr int kQuadVertices = 4;

const DK2ML_API* g_api = nullptr;
Config g_config;
GameFields g_fields;
std::wstring g_configFile;

enum class Activation {
    Idle,
    Active,
    Inactive,
};
Activation g_activation = Activation::Idle;
void* g_lbtdLightsShow = nullptr;
bool g_lbtdHooked = false;
bool g_forceHookReady = false;
std::unordered_map<void*, const Binding*> g_lastShownBinding;
std::unordered_set<void*> g_loggedGunAssist;
std::unordered_set<std::string> g_loggedMissingHelpers;
std::unordered_set<void*> g_loggedOriginFailures;
std::unordered_set<void*> g_loggedLightsShowCalls;

thread_local Vec3 g_threadLightFrom;

namespace game {

// Game API resolved from DoorKickers2.pdb by name. Every binding is optional at ResolveAll time so a partial game
// update leaves this mod inactive rather than preventing other mods from loading; the code below validates what it
// actually needs.
dk2ml::Fn<void(void*, int)> HumanClientUpdate{"?Update@Human_Client@@UEAAXH@Z", dk2ml::Optional};
dk2ml::Fn<void(void*)> HumanClientUpdateLaserLight{"Human_Client::UpdateLaserLight", dk2ml::Optional};
dk2ml::Fn<const void*(void*, int, const char*)> HumanClientGetHelperNodeForEqp{
    "?GetHelperNodeForEqp@Human_Client@@AEBAPEBUsSkeletonNode@KHM@@W4eType@Inventory@@PEBD@Z", dk2ml::Optional};

dk2ml::Field<uint8_t> HumanClientInventory{"Human_Client", "m_inventory", dk2ml::Optional};
dk2ml::Field<void*> HumanClientEquippedItem{"Human_Client", "m_pEquippedItem", dk2ml::Optional};
dk2ml::TypeSize EquipmentClientSize{"Equipment_Client", dk2ml::Optional};
dk2ml::Field<void*> EquipmentClientPItem{"Equipment_Client", "pItem", dk2ml::Optional};
dk2ml::Field<int32_t> EquipmentClientState{"Equipment_Client", "state", dk2ml::Optional};
dk2ml::Field<uint8_t> EquipmentTemplateName{"Equipment_Template", "name", dk2ml::Optional};
dk2ml::Field<int32_t> EquipmentTemplateType{"Equipment_Template", "type", dk2ml::Optional};
dk2ml::Field<const char*> HashedStringString{"HashedString", "m_pString", dk2ml::Optional};
dk2ml::Field<bool> EqpFirearmHasLaser{"EqpFirearm_Template", "hasLaser", dk2ml::Optional};
dk2ml::Field<uint8_t> EntityTemplate{"Entity_Common", "m_pTemplate", dk2ml::Optional};
dk2ml::Field<int32_t> HumanTemplateType{"Human_Template", "type", dk2ml::Optional};
dk2ml::Field<uint32_t> EntityId{"Entity_Common", "m_id", dk2ml::Optional};
dk2ml::Field<Vec3> EntityOrigin{"Entity_Common", "m_origin", dk2ml::Optional};
dk2ml::Field<Vec3> EntityLeft{"Entity_Common", "m_left", dk2ml::Optional};
dk2ml::Field<Vec3> EntityUp{"Entity_Common", "m_up", dk2ml::Optional};
dk2ml::Field<Vec3> EntityForward{"Entity_Common", "m_forward", dk2ml::Optional};
dk2ml::Field<float> EntityScale{"Entity_Common", "m_scale", dk2ml::Optional};

dk2ml::Field<void*> HumanClientLaserRay{"Human_Client", "m_pLaserRay", dk2ml::Optional};
dk2ml::Field<void*> HumanClientLaserLight{"Human_Client", "m_pLaserLight", dk2ml::Optional};
dk2ml::Field<uint8_t> RenderObject2DQuad{"RenderObject2D", "quad", dk2ml::Optional};
dk2ml::Field<uint8_t> Render2DQuadV{"Render2D::Quad", "v", dk2ml::Optional};
dk2ml::TypeSize Vertex3DSize{"Render::Vertex3D", dk2ml::Optional};
dk2ml::Field<uint32_t> Vertex3DColor{"Render::Vertex3D", "color", dk2ml::Optional};
dk2ml::Field<bool> LightClientDataChanged{"Light_Client", "m_dataChanged", dk2ml::Optional};
dk2ml::Field<bool> LightClientDisabled{"Light_Client", "m_isLightDisabled", dk2ml::Optional};

dk2ml::Field<uint8_t> SkeletonNodeMatGlobal{"KHM::sSkeletonNode", "matGlobal", dk2ml::Optional};
dk2ml::Field<uint8_t> Matrix3x4Rows{"Matrix3x4", "m", dk2ml::Optional};
dk2ml::Field<float> Vector4W{"Vector4", "w", dk2ml::Optional};
dk2ml::TypeSize Vector4Size{"Vector4", dk2ml::Optional};

dk2ml::Enum HumanGoodguy{"eHumanType", "HUMAN_GOODGUY", dk2ml::Optional};
dk2ml::Enum EquipmentShield{"EquipmentType::eType", "SHIELD", dk2ml::Optional};
dk2ml::Enum EquipmentFirearm{"EquipmentType::eType", "FIREARM", dk2ml::Optional};
dk2ml::Enum EquipmentEquipped{"eEquipmentState", "EQUIPMENT_STATE_EQUIPPED", dk2ml::Optional};
dk2ml::Enum InventoryCount{"Inventory::eType", "NUM_VALUES", dk2ml::Optional};

dk2ml::Global<void*> Editor{"g_pEditor", dk2ml::Optional};

} // namespace game

bool EqualsNoCase(std::string_view a, std::string_view b)
{
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        unsigned char ca = static_cast<unsigned char>(a[i]);
        unsigned char cb = static_cast<unsigned char>(b[i]);
        if (ca >= 'A' && ca <= 'Z') {
            ca = static_cast<unsigned char>(ca - 'A' + 'a');
        }
        if (cb >= 'A' && cb <= 'Z') {
            cb = static_cast<unsigned char>(cb - 'A' + 'a');
        }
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

std::string WideToUtf8(std::wstring_view text)
{
    if (text.empty()) {
        return {};
    }
    const int count = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0,
                                          nullptr, nullptr);
    if (count <= 0) {
        return {};
    }
    std::string result(static_cast<size_t>(count), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), count, nullptr,
                        nullptr);
    return result;
}

std::string DecodeTextFile(const std::string& raw)
{
    if (raw.size() >= 3 && static_cast<unsigned char>(raw[0]) == 0xEF &&
        static_cast<unsigned char>(raw[1]) == 0xBB && static_cast<unsigned char>(raw[2]) == 0xBF) {
        return raw.substr(3);
    }
    if (raw.size() >= 2 && static_cast<unsigned char>(raw[0]) == 0xFF &&
        static_cast<unsigned char>(raw[1]) == 0xFE) {
        const size_t wideCount = (raw.size() - 2) / sizeof(wchar_t);
        std::wstring wide(wideCount, L'\0');
        if (wideCount) {
            std::memcpy(wide.data(), raw.data() + 2, wideCount * sizeof(wchar_t));
        }
        return WideToUtf8(wide);
    }
    return raw;
}

constexpr const char* kDefaultConfig =
    "; LBTD & HRT Shield COMP Patch\r\n"
    ";\r\n"
    "; [shields] lines bind a shield equipment template to the helper/attachSlot on that shield\r\n"
    "; whose world position Lights_Show should use as the tactical-light origin.\r\n"
    "; A bare name or an empty/on/1 value uses shield_light. Set a value to off to disable that line.\r\n"
    "; Restart the game after editing this file.\r\n"
    "\r\n"
    "[general]\r\n"
    "enabled=1\r\n"
    "force_gun_light=1\r\n"
    "debug_log=0\r\n"
    "\r\n"
    "[shields]\r\n"
    "HRT Shield HS Lvl IIIA=shield_light\r\n"
    "HRT Shield Rifle Lvl III++=shield_light\r\n"
    "FBI Shield HS Lvl IIIA=shield_light\r\n"
    "; Add other shields here, for example:\r\n"
    "; My Custom Shield=shield_light\r\n";

void AddOrReplaceBinding(Config& config, const std::string& shield, const std::string& helper)
{
    for (Binding& binding : config.bindings) {
        if (EqualsNoCase(binding.shield, shield)) {
            binding.helper = helper;
            return;
        }
    }
    config.bindings.push_back({shield, helper});
}

void ParseConfigText(const std::string& text, Config& config)
{
    config = Config{};
    std::string section;
    size_t position = 0;
    while (position <= text.size()) {
        size_t end = text.find('\n', position);
        if (end == std::string::npos) {
            end = text.size();
        }
        std::string line = Trim(std::string_view(text).substr(position, end - position));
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
            if (lowered == "off" || lowered == "0" || lowered == "no" || lowered == "false" || lowered == "none") {
                config.bindings.erase(
                    std::remove_if(config.bindings.begin(), config.bindings.end(),
                                   [&](const Binding& b) { return EqualsNoCase(b.shield, shield); }),
                    config.bindings.end());
                continue;
            }
            std::string helper = value;
            if (helper.empty() || lowered == "on" || lowered == "1" || lowered == "yes" ||
                lowered == "true" || lowered == "default") {
                helper = kDefaultHelper;
            }
            AddOrReplaceBinding(config, shield, helper);
        }
    }
}

Config BuiltinConfig()
{
    Config config;
    config.bindings = {
        {"HRT Shield HS Lvl IIIA", kDefaultHelper},
        {"HRT Shield Rifle Lvl III++", kDefaultHelper},
        {"FBI Shield HS Lvl IIIA", kDefaultHelper},
    };
    return config;
}

void Log(const char* format, ...)
{
    if (!g_api || !g_api->Log) {
        return;
    }
    char buffer[1024];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    g_api->Log("%s", buffer);
}

void DebugLog(const char* format, ...)
{
    if (!g_config.debugLog || !g_api || !g_api->Log) {
        return;
    }
    char buffer[1024];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    g_api->Log("%s", buffer);
}

void LoadConfig()
{
    g_config = BuiltinConfig();
    const wchar_t* base = g_api && g_api->GetConfigDir ? g_api->GetConfigDir() : L"";
    if (!base || !base[0]) {
        Log("config directory unavailable; using built-in shield bindings");
        return;
    }
    g_configFile = std::wstring(base) + L"settings.ini";
    const std::filesystem::path path(g_configFile);
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);

    if (!std::filesystem::exists(path, error)) {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (out) {
            out.write(kDefaultConfig, static_cast<std::streamsize>(std::strlen(kDefaultConfig)));
            out.close();
            g_config = BuiltinConfig();
            Log("created default config: %ls", g_configFile.c_str());
        } else {
            Log("could not create config %ls; using built-in shield bindings", g_configFile.c_str());
        }
        return;
    }

    std::ifstream in(path, std::ios::binary);
    if (!in) {
        Log("could not read config %ls; using built-in shield bindings", g_configFile.c_str());
        return;
    }
    const std::string raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const std::string decoded = DecodeTextFile(raw);
    if (decoded.empty()) {
        Log("config %ls is empty; no shield bindings loaded", g_configFile.c_str());
        g_config.bindings.clear();
        return;
    }
    ParseConfigText(decoded, g_config);
    Log("config: %ls (%u shield binding(s), enabled=%d, force_gun_light=%d, debug_log=%d)", g_configFile.c_str(),
        static_cast<unsigned>(g_config.bindings.size()), g_config.enabled ? 1 : 0, g_config.forceGunLight ? 1 : 0,
        g_config.debugLog ? 1 : 0);
}

const Binding* FindBinding(const char* name)
{
    if (!name) {
        return nullptr;
    }
    for (const Binding& binding : g_config.bindings) {
        if (EqualsNoCase(binding.shield, name)) {
            return &binding;
        }
    }
    return nullptr;
}

bool ResolveGameBindings()
{
    g_fields = GameFields{};
    dk2ml::ResolveAll(g_api);

    const bool lookup =
        game::HumanClientInventory.Resolved() && game::EquipmentClientSize.Get() > 0 &&
        game::EquipmentClientPItem.Resolved() && game::EquipmentClientState.Resolved() &&
        game::EquipmentTemplateName.Resolved() && game::EquipmentTemplateType.Resolved() &&
        game::HashedStringString.Resolved() && game::HumanClientGetHelperNodeForEqp.Resolved() &&
        game::HumanGoodguy.Resolved() && game::EquipmentShield.Resolved() && game::EquipmentEquipped.Resolved() &&
        game::InventoryCount.Resolved() && game::EntityTemplate.Resolved() && game::HumanTemplateType.Resolved() &&
        game::EntityOrigin.Resolved() && game::EntityLeft.Resolved() && game::EntityUp.Resolved() &&
        game::EntityForward.Resolved() && game::EntityScale.Resolved() && game::SkeletonNodeMatGlobal.Resolved() &&
        game::Matrix3x4Rows.Resolved() && game::Vector4W.Resolved() && game::Vector4Size.Get() > 0;
    if (!lookup) {
        Log("patch unavailable: required game fields/helper lookup are missing from this game build");
        return false;
    }

    const int64_t inventoryCount = game::InventoryCount.Get();
    if (inventoryCount <= 0 || inventoryCount > 64) {
        Log("patch unavailable: unexpected inventory slot count %lld", static_cast<long long>(inventoryCount));
        return false;
    }
    g_fields.inventoryOffset = game::HumanClientInventory.Offset();
    g_fields.inventoryCount = static_cast<int32_t>(inventoryCount);
    g_fields.clientSlotSize = static_cast<int32_t>(game::EquipmentClientSize.Get());
    g_fields.pItemOffset = game::EquipmentClientPItem.Offset();
    g_fields.slotStateOffset = game::EquipmentClientState.Offset();
    g_fields.templateNameOffset = game::EquipmentTemplateName.Offset() + game::HashedStringString.Offset();
    g_fields.templateTypeOffset = game::EquipmentTemplateType.Offset();
    g_fields.shieldType = static_cast<int32_t>(game::EquipmentShield.Get());
    g_fields.equippedState = static_cast<int32_t>(game::EquipmentEquipped.Get());
    g_fields.goodguyType = static_cast<int32_t>(game::HumanGoodguy.Get());
    g_fields.entityTemplateOffset = game::EntityTemplate.Offset();
    g_fields.humanTemplateTypeOffset = game::HumanTemplateType.Offset();
    g_fields.entityIdOffset = game::EntityId.Resolved() ? game::EntityId.Offset() : -1;
    g_fields.entityOriginOffset = game::EntityOrigin.Offset();
    g_fields.entityLeftOffset = game::EntityLeft.Offset();
    g_fields.entityUpOffset = game::EntityUp.Offset();
    g_fields.entityForwardOffset = game::EntityForward.Offset();
    g_fields.entityScaleOffset = game::EntityScale.Offset();
    g_fields.matGlobalOffset = game::SkeletonNodeMatGlobal.Offset();
    g_fields.matrixRowsOffset = game::Matrix3x4Rows.Offset();
    g_fields.vector4WOffset = game::Vector4W.Offset();
    g_fields.vector4Size = static_cast<int32_t>(game::Vector4Size.Get());
    g_fields.hasEditor = game::Editor.Resolved();
    if (g_fields.clientSlotSize <= 0 || g_fields.vector4Size <= 0 || g_fields.inventoryOffset < 0 ||
        g_fields.pItemOffset < 0 || g_fields.slotStateOffset < 0 || g_fields.templateNameOffset < 0 ||
        g_fields.templateTypeOffset < 0 || g_fields.entityTemplateOffset < 0 ||
        g_fields.humanTemplateTypeOffset < 0 || g_fields.entityOriginOffset < 0 || g_fields.entityLeftOffset < 0 ||
        g_fields.entityUpOffset < 0 || g_fields.entityForwardOffset < 0 || g_fields.entityScaleOffset < 0 ||
        g_fields.matGlobalOffset < 0 || g_fields.matrixRowsOffset < 0 || g_fields.vector4WOffset < 0) {
        Log("patch unavailable: invalid offsets resolved from DoorKickers2.pdb");
        return false;
    }
    g_fields.lookupReady = true;

    g_fields.forceReady = game::HumanClientUpdate.Resolved() && game::HumanClientEquippedItem.Resolved() &&
                          game::EqpFirearmHasLaser.Resolved() && game::EquipmentFirearm.Resolved() &&
                          game::HumanClientEquippedItem.Offset() >= 0 && game::EqpFirearmHasLaser.Offset() >= 0;
    if (g_fields.forceReady) {
        g_fields.equippedOffset = game::HumanClientEquippedItem.Offset();
        g_fields.hasLaserOffset = game::EqpFirearmHasLaser.Offset();
        g_fields.firearmType = static_cast<int32_t>(game::EquipmentFirearm.Get());
    }
    if (!game::HumanClientUpdateLaserLight.Resolved()) {
        Log("warning: Human_Client::UpdateLaserLight is not present; gun-light assist may be limited on this game build");
    }
    g_fields.laserSuppressReady =
        game::HumanClientLaserRay.Resolved() && game::HumanClientLaserLight.Resolved() &&
        game::RenderObject2DQuad.Resolved() && game::Render2DQuadV.Resolved() && game::Vertex3DSize.Resolved() &&
        game::Vertex3DColor.Resolved() && game::LightClientDataChanged.Resolved() &&
        game::LightClientDisabled.Resolved() && game::Vertex3DSize.Get() > 0;
    if (g_fields.laserSuppressReady) {
        g_fields.laserRayOffset = game::HumanClientLaserRay.Offset();
        g_fields.laserLightOffset = game::HumanClientLaserLight.Offset();
        g_fields.renderQuadOffset = game::RenderObject2DQuad.Offset() + game::Render2DQuadV.Offset();
        g_fields.vertexSize = static_cast<int32_t>(game::Vertex3DSize.Get());
        g_fields.vertexColorOffset = game::Vertex3DColor.Offset();
        g_fields.lightDisabledOffset = game::LightClientDisabled.Offset();
        g_fields.lightDataChangedOffset = game::LightClientDataChanged.Offset();
        g_fields.laserSuppressReady =
            g_fields.laserRayOffset >= 0 && g_fields.laserLightOffset >= 0 && g_fields.renderQuadOffset >= 0 &&
            g_fields.vertexSize > 0 && g_fields.vertexColorOffset >= 0 && g_fields.lightDisabledOffset >= 0 &&
            g_fields.lightDataChangedOffset >= 0;
    }
    return true;
}

bool Editing()
{
    return g_fields.hasEditor && *game::Editor != nullptr;
}

bool IsGoodguy(void* human)
{
    if (!human) {
        return false;
    }
    void* humanTemplate = dk2ml::At<void*>(human, g_fields.entityTemplateOffset);
    if (!humanTemplate) {
        return false;
    }
    return dk2ml::At<int32_t>(humanTemplate, g_fields.humanTemplateTypeOffset) == g_fields.goodguyType;
}

const char* EquipmentName(void* equipmentTemplate)
{
    if (!equipmentTemplate) {
        return nullptr;
    }
    const char* name = dk2ml::At<const char*>(equipmentTemplate, g_fields.templateNameOffset);
    return name && name[0] ? name : nullptr;
}

uint32_t HumanId(void* human)
{
    if (!human || g_fields.entityIdOffset < 0) {
        return 0;
    }
    return dk2ml::At<uint32_t>(human, g_fields.entityIdOffset);
}

bool ReadShieldOrigin(void* human, const void* node, Vec3& origin)
{
    if (!node) {
        return false;
    }
    const auto* matrix = static_cast<const uint8_t*>(node) + g_fields.matGlobalOffset + g_fields.matrixRowsOffset;
    const Vec3 local{dk2ml::At<float>(matrix, g_fields.vector4WOffset),
                     dk2ml::At<float>(matrix, g_fields.vector4Size + g_fields.vector4WOffset),
                     dk2ml::At<float>(matrix, 2 * g_fields.vector4Size + g_fields.vector4WOffset)};
    // GetHelperNodeForEqp returns a skeleton node in the character's model space. The game's own muzzle lookup
    // multiplies matGlobal by the character matrix (left/up/forward, scale, origin) before using it. Do the same.
    const Vec3& body = dk2ml::At<Vec3>(human, g_fields.entityOriginOffset);
    const Vec3& left = dk2ml::At<Vec3>(human, g_fields.entityLeftOffset);
    const Vec3& up = dk2ml::At<Vec3>(human, g_fields.entityUpOffset);
    const Vec3& forward = dk2ml::At<Vec3>(human, g_fields.entityForwardOffset);
    const float scale = dk2ml::At<float>(human, g_fields.entityScaleOffset);
    origin.x = body.x + scale * (left.x * local.x + up.x * local.y + forward.x * local.z);
    origin.y = body.y + scale * (left.y * local.x + up.y * local.y + forward.y * local.z);
    origin.z = body.z + scale * (left.z * local.x + up.z * local.y + forward.z * local.z);
    if (!std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(origin.z)) {
        if (g_loggedOriginFailures.insert(human).second) {
            Log("shield light origin rejected: human %u, non-finite helper transform; keeping the original light origin",
                HumanId(human));
        }
        return false;
    }
    const float dx = origin.x - body.x;
    const float dy = origin.y - body.y;
    const float dz = origin.z - body.z;
    const float distanceSq = dx * dx + dy * dy + dz * dz;
    // A shield light helper is on the carried shield. Reject an uninitialised/zero transform or an unrelated node.
    if (!std::isfinite(distanceSq) || distanceSq > 25.0f) {
        if (g_loggedOriginFailures.insert(human).second) {
            Log("shield light origin rejected: human %u, helper local (%.3f, %.3f, %.3f), world (%.3f, %.3f, %.3f), "
                "body (%.3f, %.3f, %.3f), distance %.2f m; keeping the original light origin",
                HumanId(human), local.x, local.y, local.z, origin.x, origin.y, origin.z, body.x, body.y, body.z,
                std::sqrt(distanceSq));
        }
        return false;
    }
    return true;
}

// Finds an equipped shield whose template is bound in settings.ini. This deliberately does not query the helper
// node: the gun-light assist must still work while a shield's render skeleton is not ready yet.
bool FindBoundShield(void* human, ShieldUse& out)
{
    out = ShieldUse{};
    if (!human || !g_fields.lookupReady || Editing() || !IsGoodguy(human)) {
        return false;
    }
    const auto* inventory = static_cast<const uint8_t*>(human) + g_fields.inventoryOffset;
    for (int slot = 0; slot < g_fields.inventoryCount; ++slot) {
        const uint8_t* equipment = inventory + slot * g_fields.clientSlotSize;
        void* item = dk2ml::At<void*>(equipment, g_fields.pItemOffset);
        if (!item || dk2ml::At<int32_t>(item, g_fields.templateTypeOffset) != g_fields.shieldType) {
            continue;
        }
        if (dk2ml::At<int32_t>(equipment, g_fields.slotStateOffset) != g_fields.equippedState) {
            continue;
        }
        const char* name = EquipmentName(item);
        const Binding* binding = FindBinding(name);
        if (!binding) {
            continue;
        }
        out.binding = binding;
        out.slot = slot;
        return true;
    }
    return false;
}

bool FindShield(void* human, ShieldUse& out)
{
    if (!FindBoundShield(human, out) || !out.binding) {
        return false;
    }
    const void* node =
        game::HumanClientGetHelperNodeForEqp(human, out.slot, out.binding->helper.c_str());
    if (!node) {
        const std::string key = out.binding->shield + "|" + out.binding->helper;
        if (g_loggedMissingHelpers.insert(key).second) {
            Log("shield helper not found: human %u, shield '%s', slot %d, helper '%s'; keeping the original LBTD "
                "light origin until the helper exists",
                HumanId(human), out.binding->shield.c_str(), out.slot, out.binding->helper.c_str());
        }
        return false;
    }
    out.node = node;
    return true;
}

int LightsShowPre(DK2ML_Regs* regs, void*)
{
    if (g_activation != Activation::Active || !g_lbtdHooked || !g_config.enabled) {
        return DK2ML_CALL_ORIGINAL;
    }
    void* human = reinterpret_cast<void*>(DK2ML_Arg(regs, 0));
    void* from = reinterpret_cast<void*>(DK2ML_Arg(regs, 2));
    if (!human || !from) {
        return DK2ML_CALL_ORIGINAL;
    }
    if (g_config.debugLog && g_loggedLightsShowCalls.size() < kMaxLoggedHumans &&
        g_loggedLightsShowCalls.insert(human).second) {
        Log("debug: LBTD Lights_Show reached for human %u", HumanId(human));
    }
    // Resolve the equipped, configured shield and the helper node whose world position replaces the light origin.
    ShieldUse use;
    if (!FindShield(human, use)) {
        return DK2ML_CALL_ORIGINAL;
    }
    Vec3 origin{};
    if (!ReadShieldOrigin(human, use.node, origin)) {
        return DK2ML_CALL_ORIGINAL;
    }
    // LBTD keeps the caller's light-style and aiming direction; only the origin moves to the shield helper. The local
    // copy lives for the whole hooked call (main thread), and reaches both the light sprites and Blind_AddLight.
    g_threadLightFrom = origin;
    DK2ML_SetArg(regs, 2, reinterpret_cast<uint64_t>(&g_threadLightFrom));
    bool logFirstUse = false;
    const auto found = g_lastShownBinding.find(human);
    if (found == g_lastShownBinding.end()) {
        if (g_lastShownBinding.size() < kMaxLoggedHumans) {
            g_lastShownBinding.emplace(human, use.binding);
            logFirstUse = true;
        }
    } else if (found->second != use.binding) {
        found->second = use.binding;
        logFirstUse = true;
    }
    if (logFirstUse) {
        Log("shield light active: human %u, shield '%s', helper '%s', origin (%.2f, %.2f, %.2f)", HumanId(human),
            use.binding->shield.c_str(), use.binding->helper.c_str(), origin.x, origin.y, origin.z);
    }
    return DK2ML_CALL_ORIGINAL;
}

int HumanUpdatePre(DK2ML_Regs* regs, void*)
{
    regs->scratch[0] = 0;
    regs->scratch[1] = 0;
    if (g_activation != Activation::Active || !g_lbtdHooked || !g_forceHookReady || !g_config.enabled ||
        !g_config.forceGunLight || Editing()) {
        return DK2ML_CALL_ORIGINAL;
    }
    void* human = reinterpret_cast<void*>(DK2ML_Arg(regs, 0));
    if (!human) {
        return DK2ML_CALL_ORIGINAL;
    }
    // Only the equipped, configured shield matters here. The helper node is resolved later in Lights_Show.
    ShieldUse use;
    if (!FindBoundShield(human, use)) {
        return DK2ML_CALL_ORIGINAL;
    }
    void* item = dk2ml::At<void*>(human, g_fields.equippedOffset);
    if (!item || dk2ml::At<int32_t>(item, g_fields.templateTypeOffset) != g_fields.firearmType) {
        return DK2ML_CALL_ORIGINAL;
    }
    bool& hasLaser = dk2ml::At<bool>(item, g_fields.hasLaserOffset);
    if (hasLaser) {
        return DK2ML_CALL_ORIGINAL;
    }
    hasLaser = true;
    regs->scratch[0] = reinterpret_cast<uint64_t>(item);
    regs->scratch[1] = reinterpret_cast<uint64_t>(human);
    if (g_loggedGunAssist.insert(human).second && g_loggedGunAssist.size() <= kMaxLoggedHumans) {
        Log("gun-light assist: human %u uses shield '%s'; firearm '%s' is treated as light-capable for this update",
            HumanId(human), use.binding->shield.c_str(), EquipmentName(item) ? EquipmentName(item) : "?");
    }
    return DK2ML_CALL_ORIGINAL;
}

// hasLaser is also LBTD's stock-laser flag. Forcing it on a gun without a stock laser therefore lets LBTD's normal
// NVG behavior draw a beam the weapon never had. After the outer Update (and LBTD's UpdateLaserLight post) finishes,
// zero just the weapon laser ray/light, exactly as LBTD's own HideLaser does. LBTD's tactical-light entities are
// separate objects and are not touched.
void HideArtificialLaser(void* human)
{
    if (!human || !g_fields.laserSuppressReady) {
        return;
    }
    if (void* ray = dk2ml::At<void*>(human, g_fields.laserRayOffset)) {
        for (int vertex = 0; vertex < kQuadVertices; ++vertex) {
            dk2ml::At<uint32_t>(ray, g_fields.renderQuadOffset + vertex * g_fields.vertexSize +
                                         g_fields.vertexColorOffset) = 0;
        }
    }
    if (void* light = dk2ml::At<void*>(human, g_fields.laserLightOffset)) {
        dk2ml::At<bool>(light, g_fields.lightDisabledOffset) = true;
        dk2ml::At<bool>(light, g_fields.lightDataChangedOffset) = true;
    }
}

void HumanUpdatePost(DK2ML_Regs* regs, void*)
{
    void* item = reinterpret_cast<void*>(regs->scratch[0]);
    void* human = reinterpret_cast<void*>(regs->scratch[1]);
    regs->scratch[0] = 0;
    regs->scratch[1] = 0;
    if (!item) {
        return;
    }
    // We only set the flag when it was false before the call, so restore exactly that state.
    dk2ml::At<bool>(item, g_fields.hasLaserOffset) = false;
    HideArtificialLaser(human);
}

void Activate()
{
    if (g_activation != Activation::Idle) {
        return;
    }
    g_activation = Activation::Inactive;
    if (!g_config.enabled) {
        Log("disabled in config; no hooks installed");
        return;
    }
    if (g_config.bindings.empty()) {
        Log("no shield bindings configured; no hooks installed");
        return;
    }
    if (!g_fields.lookupReady) {
        Log("game bindings unavailable; no hooks installed");
        return;
    }

    HMODULE lbtd = GetModuleHandleW(L"dk2_lightblind.dll");
    if (!lbtd) {
        Log("Light Blind - Tactical Dazzle (dk2_lightblind.dll) is not loaded; patch inactive");
        return;
    }
    const LBTDLocateResult lightsShow = LocateLBTDLightsShow(lbtd);
    if (!lightsShow) {
        Log("could not locate LBTD Lights_Show in dk2_lightblind.dll; LBTD may have changed its light "
            "implementation - patch inactive");
        return;
    }
    if (g_api->CreateSafeHook(lightsShow.address, LightsShowPre, nullptr, nullptr) != DK2ML_OK) {
        Log("could not create the LBTD Lights_Show hook; patch inactive");
        return;
    }
    if (g_api->EnableHook(lightsShow.address) != DK2ML_OK) {
        Log("could not enable the LBTD Lights_Show hook; patch inactive");
        return;
    }
    g_lbtdLightsShow = lightsShow.address;
    g_lbtdHooked = true;

    if (g_config.forceGunLight) {
        if (g_fields.forceReady) {
            g_forceHookReady = dk2ml::Hook(g_api, game::HumanClientUpdate, HumanUpdatePre, HumanUpdatePost);
            if (!g_forceHookReady) {
                Log("could not hook Human_Client::Update; shield light will only work on firearms that already have "
                    "an LBTD light");
            } else if (!g_fields.laserSuppressReady) {
                Log("warning: game laser fields are unavailable; the gun-light assist may also show a weapon laser "
                    "on a firearm without a stock laser");
            }
        } else {
            Log("gun-light assist unavailable on this game build; shield light will only work on firearms that "
                "already have an LBTD light");
        }
    }

    g_activation = Activation::Active;
    Log("ready: LBTD Lights_Show RVA 0x%X via %s; %u shield binding(s); force_gun_light=%d; shield origin has priority "
        "over the firearm light",
        lightsShow.rva, lightsShow.method, static_cast<unsigned>(g_config.bindings.size()),
        g_config.forceGunLight ? 1 : 0);
    if (g_config.debugLog) {
        for (const Binding& binding : g_config.bindings) {
            Log("debug: binding '%s' -> helper '%s'", binding.shield.c_str(), binding.helper.c_str());
        }
    }
}

void OnPluginsLoaded(const DK2ML_Event*, void*)
{
    Activate();
}

void OnFrame(const DK2ML_Event*, void*)
{
    // PLUGINS_LOADED is the normal activation point. This one-shot fallback covers loaders that do not deliver it.
    if (g_activation == Activation::Idle) {
        Activate();
    }
}

} // namespace

DK2ML_EXPORT int DK2ML_PluginInit(const DK2ML_API* api, const DK2ML_PluginInfo*)
{
    if (!api || api->structSize < offsetof(DK2ML_API, GetConfigDir)) {
        return 1;
    }
    g_api = api;
    LoadConfig();
    if (!ResolveGameBindings()) {
        return 2;
    }

    // PLUGINS_LOADED fires after every plugin's init, so dk2_lightblind.dll is present no matter which mod loaded first.
    const bool pluginsLoaded = dk2ml::On(api, DK2ML_EVENT_PLUGINS_LOADED, OnPluginsLoaded);
    const bool frameFallback = dk2ml::On(api, DK2ML_EVENT_FRAME, OnFrame);
    if (!pluginsLoaded && !frameFallback) {
        Log("could not subscribe to PLUGINS_LOADED or FRAME; patch inactive");
        return 3;
    }
    return 0;
}
