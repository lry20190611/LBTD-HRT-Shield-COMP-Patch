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

#include "Config.h"
#include "LBTDLocator.h"
#include "ShieldXml.h"
#include "dk2ml.hpp"

#ifndef PLUGIN_VERSION
#define PLUGIN_VERSION "1.0.0"
#endif

DK2ML_PLUGIN_MANIFEST(3, "LBTD&HRT Shield COMP Patch", PLUGIN_VERSION, "20190611", "", 116);

namespace {

struct Vec3 {
    float x, y, z;
};

struct Matrix3 {
    Vec3 m[3];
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
    int32_t aimDirectionOffset = -1;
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
    bool extraBeamsReady = false;
};

struct ShieldUse {
    const ShieldBinding* binding = nullptr;
    int slot = -1;
    const void* node = nullptr;
};

constexpr int kMaxLoggedHumans = 64;
constexpr int kQuadVertices = 4;
constexpr int kLbtdLightStyleSize = 60;
constexpr int kLbtdStyleColorOffset = 0;
constexpr int kLbtdStyleRedOffset = 4;
constexpr int kLbtdStyleGreenOffset = 8;
constexpr int kLbtdStyleBlueOffset = 12;
constexpr int kLbtdStyleBrightnessOffset = 16;
constexpr int kLbtdStyleRangeOffset = 20;
constexpr int kLbtdStyleWidthOffset = 24;
constexpr int kLbtdStyleFlickerOffset = 28;
constexpr int kLbtdStyleGlowOffset = 32;
constexpr int kLbtdStyleGlowSizeOffset = 36;
constexpr int kLbtdStyleGlowAngleOffset = 40;
constexpr int kLbtdStyleConeOffset = 44;
constexpr int kLbtdStyleConeLengthOffset = 48;
constexpr int kLbtdStyleConeStrengthOffset = 52;
constexpr int kLbtdStyleOnOffset = 56;

// This mirrors the internal LBTD LightStyle field order at the time this integration was written. The runtime checks
// below reject the layout if a future LBTD build changes it, and only the shield-origin override remains active then.
struct LbtdLightStyleMirror {
    int color, red, green, blue;
    float brightness, rangeM, widthDeg, flicker;
    bool glow;
    float glowSize, glowAngleDeg;
    bool cone;
    float coneLengthM, coneStrength;
    bool on;
};
static_assert(sizeof(LbtdLightStyleMirror) == kLbtdLightStyleSize);
static_assert(offsetof(LbtdLightStyleMirror, rangeM) == kLbtdStyleRangeOffset);
static_assert(offsetof(LbtdLightStyleMirror, widthDeg) == kLbtdStyleWidthOffset);
static_assert(offsetof(LbtdLightStyleMirror, coneLengthM) == kLbtdStyleConeLengthOffset);
static_assert(offsetof(LbtdLightStyleMirror, on) == kLbtdStyleOnOffset);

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
bool g_updateHookReady = false;
std::unordered_map<void*, const ShieldBinding*> g_lastShownBinding;
std::unordered_set<void*> g_loggedGunAssist;
std::unordered_set<std::string> g_loggedMissingHelpers;
std::unordered_set<void*> g_loggedOriginFailures;
std::unordered_set<void*> g_loggedLightsShowCalls;

thread_local Vec3 g_threadLightFrom;
thread_local Vec3 g_threadLightForward;
thread_local void* g_tlsUpdateHuman = nullptr;
thread_local bool g_tlsSawShieldLight = false;

constexpr int kExtraBeamsMax = kShieldBeamCountMax - 1;

struct ExtraSprite {
    uint32_t id = 0;
    void* entity = nullptr;
};

struct ExtraBeamSprites {
    ExtraSprite glow;
    ExtraSprite cone;
};

struct ExtraBeamSet {
    ExtraBeamSprites beams[kExtraBeamsMax];
};

std::unordered_map<void*, ExtraBeamSet> g_extraBeamSets;
bool g_extraGlowTemplateFailed = false;
bool g_extraConeTemplateFailed = false;
bool g_loggedExtraTemplateFailure = false;
bool g_extraDestructorHookReady = false;

bool g_uiReady = false;
bool g_uiOpen = false;
int g_uiSelected = 0;
bool g_uiCapturing = false;
bool g_uiDirty = false;
DWORD g_uiLastChange = 0;
bool g_loggedInvalidLightStyle = false;
bool g_loggedBeamStyle = false;
bool g_loggedHorizontalAim = false;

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
dk2ml::Field<Vec3> HumanClientAimDirection{"Human_Client", "m_aimDirection", dk2ml::Optional};
dk2ml::Field<float> EntityScale{"Entity_Common", "m_scale", dk2ml::Optional};

dk2ml::Field<void*> HumanClientLaserRay{"Human_Client", "m_pLaserRay", dk2ml::Optional};
dk2ml::Field<void*> HumanClientLaserLight{"Human_Client", "m_pLaserLight", dk2ml::Optional};
dk2ml::Field<uint8_t> RenderObject2DQuad{"RenderObject2D", "quad", dk2ml::Optional};
dk2ml::Field<uint8_t> Render2DQuadV{"Render2D::Quad", "v", dk2ml::Optional};
dk2ml::TypeSize Vertex3DSize{"Render::Vertex3D", dk2ml::Optional};
dk2ml::Field<uint32_t> Vertex3DColor{"Render::Vertex3D", "color", dk2ml::Optional};
dk2ml::Field<bool> LightClientDataChanged{"Light_Client", "m_dataChanged", dk2ml::Optional};
dk2ml::Field<bool> LightClientDisabled{"Light_Client", "m_isLightDisabled", dk2ml::Optional};

dk2ml::Fn<void*(void*, const char*, const void*, bool)> GameClientCreateRuntimeEntity{
    "GameClient::CreateRuntimeEntity", dk2ml::Optional};
dk2ml::Fn<void(void*)> LightClientInit{"Light_Client::Init", dk2ml::Optional};
dk2ml::Fn<void(void*, const Vec3*, const Matrix3*, float)> EntityCommonSetTransform{
    "?SetTransform@Entity_Common@@QEAAXAEBVVector3@@AEBVMatrix3@@M@Z", dk2ml::Optional};
dk2ml::Global<void*> GameClient{"g_pGameClient", dk2ml::Optional};
dk2ml::Global<Vec3> BillboardCameraOrigin{"?s_billboardCameraOrigin@RenderObject2D@@2VVector3@@A", dk2ml::Optional};
dk2ml::Field<uint8_t> GameCommonEntityPool{"GameCommon", "m_entityPool", dk2ml::Optional};
dk2ml::Field<int32_t> GameCommonGameTime{"GameCommon", "m_gameTime", dk2ml::Optional};
dk2ml::Field<void*> EntityClientRenderObject2D{"Entity_Client", "m_pRenderObject2D", dk2ml::Optional};
dk2ml::Field<uint8_t> RenderObject2DSize{"RenderObject2D", "size", dk2ml::Optional};
dk2ml::Field<float> Vector2X{"Vector2", "x", dk2ml::Optional};
dk2ml::Field<float> Vector2Y{"Vector2", "y", dk2ml::Optional};
dk2ml::Field<bool> RenderObject2DNeedsUpdate{"RenderObject2D", "bNeedsUpdate", dk2ml::Optional};
dk2ml::Field<uint32_t> EntityFlags{"Entity_Common", "m_flags", dk2ml::Optional};
dk2ml::Enum EntityDeleteMe{"Entity_Common::eEntityFlags", "EF_DELETE_ME", dk2ml::Optional};
dk2ml::Field<uint8_t> LightClientLight{"Light_Client", "m_light", dk2ml::Optional};
dk2ml::Field<uint8_t> LightClientLightCurrent{"Light_Client", "m_lightCurrent", dk2ml::Optional};
dk2ml::Field<int32_t> LightParamsLimitType{"sLightParams", "limitType", dk2ml::Optional};
dk2ml::Enum LightLimitNone{"eLightLimitType", "LIGHT_LIMIT_NONE", dk2ml::Optional};
dk2ml::Fn<void*(void*, unsigned)> HumanClientDeletingDestructor{"??_EHuman_Client@@UEAAPEAXI@Z", dk2ml::Optional};

dk2ml::Field<uint8_t> SkeletonNodeMatGlobal{"KHM::sSkeletonNode", "matGlobal", dk2ml::Optional};
dk2ml::Field<uint8_t> Matrix3x4Rows{"Matrix3x4", "m", dk2ml::Optional};
dk2ml::Field<float> Vector4W{"Vector4", "w", dk2ml::Optional};
dk2ml::TypeSize Vector4Size{"Vector4", dk2ml::Optional};

dk2ml::Enum HumanGoodguy{"eHumanType", "HUMAN_GOODGUY", dk2ml::Optional};
dk2ml::Enum EquipmentShield{"EquipmentType::eType", "SHIELD", dk2ml::Optional};
dk2ml::Enum EquipmentFirearm{"EquipmentType::eType", "FIREARM", dk2ml::Optional};
dk2ml::Enum EquipmentEquipped{"eEquipmentState", "EQUIPMENT_STATE_EQUIPPED", dk2ml::Optional};
dk2ml::Enum InventoryCount{"Inventory::eType", "NUM_VALUES", dk2ml::Optional};
dk2ml::Enum GameStateRunning{"GameClient::eCGameState", "CGAMESTATE_RUNNING", dk2ml::Optional};

dk2ml::Global<void*> Editor{"g_pEditor", dk2ml::Optional};

namespace imgui {

struct ImVec2 {
    float x, y;
};

dk2ml::Fn<bool(const char*, bool*, int)> Begin{"ImGui::Begin", dk2ml::Optional};
dk2ml::Fn<void()> End{"ImGui::End", dk2ml::Optional};
dk2ml::Fn<bool(const char*, int, void*, const void*, const void*, const char*, int)> SliderScalar{
    "ImGui::SliderScalar", dk2ml::Optional};
dk2ml::Fn<bool(const char*, const ImVec2&)> Button{"ImGui::Button", dk2ml::Optional};
dk2ml::Fn<bool(const char*, const ImVec2&, int)> ButtonEx{"ImGui::ButtonEx", dk2ml::Optional};
dk2ml::Fn<void(const char*, ...)> Text{"ImGui::Text", dk2ml::Optional};
dk2ml::Fn<void(const char*, ...)> TextDisabled{"ImGui::TextDisabled", dk2ml::Optional};
dk2ml::Fn<void()> Separator{"ImGui::Separator", dk2ml::Optional};
dk2ml::Fn<void(int)> SeparatorEx{"ImGui::SeparatorEx", dk2ml::Optional};
dk2ml::Fn<void()> Spacing{"ImGui::Spacing", dk2ml::Optional};
dk2ml::Fn<bool(const char*, int*, bool (*)(void*, int, const char**), void*, int, int)> Combo{
    "?Combo@ImGui@@YA_NPEBDPEAHP6A_NPEAXHPEAPEBD@Z2HH@Z", dk2ml::Optional};
dk2ml::Global<void*> GImGui{"GImGui", dk2ml::Optional};
dk2ml::Field<uint8_t> ImGuiContextIO{"ImGuiContext", "IO", dk2ml::Optional};
dk2ml::Field<bool> ImGuiIOWantCaptureMouse{"ImGuiIO", "WantCaptureMouse", dk2ml::Optional};
dk2ml::Field<bool> ImGuiIOWantCaptureKeyboard{"ImGuiIO", "WantCaptureKeyboard", dk2ml::Optional};
dk2ml::Enum DataTypeFloat{"ImGuiDataType_", "ImGuiDataType_Float", dk2ml::Optional};
dk2ml::Enum DataTypeS32{"ImGuiDataType_", "ImGuiDataType_S32", dk2ml::Optional};
dk2ml::Enum WindowFlagsNoCollapse{"ImGuiWindowFlags_", "ImGuiWindowFlags_NoCollapse", dk2ml::Optional};
dk2ml::Enum WindowFlagsAlwaysAutoResize{"ImGuiWindowFlags_", "ImGuiWindowFlags_AlwaysAutoResize",
                                        dk2ml::Optional};
dk2ml::Enum ButtonFlagsAlignTextBaseLine{"ImGuiButtonFlagsPrivate_", "ImGuiButtonFlags_AlignTextBaseLine",
                                         dk2ml::Optional};
dk2ml::Enum SeparatorFlagsHorizontal{"ImGuiSeparatorFlags_", "ImGuiSeparatorFlags_Horizontal", dk2ml::Optional};

} // namespace imgui

} // namespace game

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

std::filesystem::path GameRootDirectory()
{
    wchar_t path[4096] = {};
    const DWORD length = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
    if (length == 0 || length >= std::size(path)) {
        return {};
    }
    return std::filesystem::path(std::wstring(path, length)).parent_path();
}

void AddEquipmentRoot(std::vector<std::filesystem::path>& roots, const std::filesystem::path& modDirectory)
{
    std::error_code error;
    const std::filesystem::path equipment = modDirectory / L"equipment";
    if (std::filesystem::is_directory(equipment, error)) {
        roots.push_back(equipment);
    }
}

void AddInstalledModsUnder(std::vector<std::filesystem::path>& roots, const std::filesystem::path& folder)
{
    std::error_code error;
    std::filesystem::directory_iterator it(folder, std::filesystem::directory_options::skip_permission_denied, error);
    const std::filesystem::directory_iterator end;
    while (!error && it != end) {
        if (it->is_directory(error)) {
            AddEquipmentRoot(roots, it->path());
        }
        it.increment(error);
        if (error) {
            error.clear();
        }
    }
}

std::vector<std::filesystem::path> InstalledEquipmentRoots()
{
    std::vector<std::filesystem::path> roots;
    const std::filesystem::path gameRoot = GameRootDirectory();
    if (gameRoot.empty()) {
        return roots;
    }
    AddEquipmentRoot(roots, gameRoot / L"data");
    AddInstalledModsUnder(roots, gameRoot / L"mods");
    AddInstalledModsUnder(roots, gameRoot / L"mods_upload");
    AddInstalledModsUnder(roots, gameRoot / L"mods_native");
    // <steamapps>/common/<game> -> <steamapps>/workshop/content/1239080
    const std::filesystem::path steamApps = gameRoot.parent_path().parent_path();
    AddInstalledModsUnder(roots, steamApps / L"workshop" / L"content" / L"1239080");
    return roots;
}

void DiscoverShieldsFromXml()
{
    if (!g_config.autoDetect) {
        return;
    }
    const std::vector<std::filesystem::path> roots = InstalledEquipmentRoots();
    const ShieldXmlDiscovery found = DiscoverShieldLightShields(roots, kDefaultHelper);
    std::vector<std::string> added;
    for (const std::string& name : found.names) {
        if (IsShieldDisabled(g_config, name) || FindBinding(g_config, name)) {
            continue;
        }
        AddOrReplaceBinding(g_config, name, kDefaultHelper, true);
        added.push_back(name);
    }
    Log("auto-detect: %zu equipment XML file(s) read, %zu shield template(s), %zu with attachSlot '%s'; %zu unique "
        "shield(s), added %zu binding(s), total %zu",
        found.xmlFilesRead, found.shieldTemplates, found.matchingTemplates, kDefaultHelper, found.names.size(),
        added.size(), g_config.bindings.size());
    if (g_config.debugLog) {
        for (const std::string& name : added) {
            Log("debug: auto-bound shield '%s' -> helper '%s'", name.c_str(), kDefaultHelper);
        }
    }
}

bool SaveEditableSettings()
{
    if (g_configFile.empty()) {
        Log("settings not saved: config path unavailable");
        return false;
    }
    const std::filesystem::path path(g_configFile);
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        Log("settings not saved: cannot read %ls", g_configFile.c_str());
        return false;
    }
    const std::string raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    std::string updated = UpdateOffsetsSection(DecodeTextFile(raw), g_config);
    updated = UpdateShieldLightSection(updated, g_config);
    updated = UpdateShieldBeamScalesSection(updated, g_config);
    updated = UpdateShieldBeamsSection(updated, g_config);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        Log("settings not saved: cannot write %ls", g_configFile.c_str());
        return false;
    }
    out.write(updated.data(), static_cast<std::streamsize>(updated.size()));
    out.close();
    if (!out) {
        Log("settings not saved: write failed for %ls", g_configFile.c_str());
        return false;
    }
    DebugLog("saved shield offsets for %zu binding(s), per-shield beam multipliers and extra light columns",
             g_config.bindings.size());
    return true;
}

void LoadConfig()
{
    g_config = BuiltinConfig();
    g_configFile.clear();
    const wchar_t* base = g_api && g_api->GetConfigDir ? g_api->GetConfigDir() : L"";
    if (base && base[0]) {
        g_configFile = std::wstring(base) + L"settings.ini";
        const std::filesystem::path path(g_configFile);
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        if (!std::filesystem::exists(path, error)) {
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            if (out) {
                const char* defaults = DefaultConfigText();
                out.write(defaults, static_cast<std::streamsize>(std::strlen(defaults)));
                out.close();
                g_config = BuiltinConfig();
                Log("created default config: %ls", g_configFile.c_str());
            } else {
                Log("could not create config %ls; using built-in shield bindings", g_configFile.c_str());
            }
        } else {
            std::ifstream in(path, std::ios::binary);
            if (!in) {
                Log("could not read config %ls; using built-in shield bindings", g_configFile.c_str());
            } else {
                const std::string raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                const std::string decoded = DecodeTextFile(raw);
                if (decoded.empty()) {
                    Log("config %ls is empty; no manual shield bindings", g_configFile.c_str());
                    g_config.bindings.clear();
                } else {
                    ParseConfigText(decoded, g_config);
                }
            }
        }
    } else {
        Log("config directory unavailable; using built-in shield bindings");
    }

    Log("config: %ls (%u manual shield binding(s), enabled=%d, force_gun_light=%d, auto_detect=%d, debug_log=%d)",
        g_configFile.empty() ? L"(memory)" : g_configFile.c_str(), static_cast<unsigned>(g_config.bindings.size()),
        g_config.enabled ? 1 : 0, g_config.forceGunLight ? 1 : 0, g_config.autoDetect ? 1 : 0,
        g_config.debugLog ? 1 : 0);
    Log("shield light beam defaults: range %.2fx, width %.2fx, cone length %.2fx", g_config.shieldLight.rangeScale,
        g_config.shieldLight.widthScale, g_config.shieldLight.coneLengthScale);
    DiscoverShieldsFromXml();
    ApplyOffsets(g_config);
    ApplyBeamSettings(g_config);
    ApplyShieldBeamStyles(g_config);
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
    g_fields.aimDirectionOffset =
        game::HumanClientAimDirection.Resolved() ? game::HumanClientAimDirection.Offset() : -1;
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
    g_fields.extraBeamsReady =
        g_fields.laserSuppressReady && game::HumanClientUpdate.Resolved() &&
        game::GameClientCreateRuntimeEntity.Resolved() && game::LightClientInit.Resolved() &&
        game::EntityCommonSetTransform.Resolved() && game::GameClient.Resolved() &&
        game::BillboardCameraOrigin.Resolved() && game::GameCommonEntityPool.Resolved() &&
        game::GameCommonGameTime.Resolved() && game::EntityClientRenderObject2D.Resolved() &&
        game::RenderObject2DSize.Resolved() && game::Vector2X.Resolved() && game::Vector2Y.Resolved() &&
        game::RenderObject2DNeedsUpdate.Resolved() && game::EntityFlags.Resolved() &&
        game::EntityDeleteMe.Resolved() && game::LightClientLight.Resolved() &&
        game::LightClientLightCurrent.Resolved() && game::LightParamsLimitType.Resolved() &&
        game::LightLimitNone.Resolved() && game::HumanClientDeletingDestructor.Resolved() && game::EntityId.Resolved();
    return true;
}

bool Editing()
{
    return g_fields.hasEditor && *game::Editor != nullptr;
}

bool MissionRunning()
{
    return g_api && g_api->GetGameState && game::GameStateRunning.Resolved() &&
           g_api->GetGameState() == game::GameStateRunning.Get();
}

bool UiBindingsAvailable()
{
    namespace imgui = game::imgui;
    const bool button = imgui::Button.Resolved() ||
                        (imgui::ButtonEx.Resolved() && imgui::ButtonFlagsAlignTextBaseLine.Resolved());
    return imgui::Begin.Resolved() && imgui::End.Resolved() && imgui::SliderScalar.Resolved() && button &&
           imgui::Text.Resolved() && imgui::TextDisabled.Resolved() && imgui::Spacing.Resolved() &&
           imgui::Combo.Resolved() && imgui::GImGui.Resolved() && imgui::ImGuiContextIO.Resolved() &&
           imgui::ImGuiIOWantCaptureMouse.Resolved() && imgui::ImGuiIOWantCaptureKeyboard.Resolved() &&
           imgui::DataTypeFloat.Resolved() && imgui::DataTypeS32.Resolved() && imgui::WindowFlagsNoCollapse.Resolved() &&
           imgui::WindowFlagsAlwaysAutoResize.Resolved();
}

bool UiWantsInput()
{
    if (!g_uiOpen || !game::imgui::GImGui.Resolved()) {
        return false;
    }
    void* context = *game::imgui::GImGui;
    if (!context) {
        return false;
    }
    const int io = game::imgui::ImGuiContextIO.Offset();
    return dk2ml::At<bool>(context, io + game::imgui::ImGuiIOWantCaptureMouse.Offset()) ||
           dk2ml::At<bool>(context, io + game::imgui::ImGuiIOWantCaptureKeyboard.Offset());
}

void UiSetCapture(bool capture)
{
    if (capture == g_uiCapturing) {
        return;
    }
    if (dk2ml::CaptureInput(g_api, capture)) {
        g_uiCapturing = capture;
    }
}

bool UiButton(const char* label)
{
    if (game::imgui::Button.Resolved()) {
        return game::imgui::Button(label, game::imgui::ImVec2{0.0f, 0.0f});
    }
    if (game::imgui::ButtonEx.Resolved() && game::imgui::ButtonFlagsAlignTextBaseLine.Resolved()) {
        return game::imgui::ButtonEx(label, game::imgui::ImVec2{0.0f, 0.0f},
                                     static_cast<int>(game::imgui::ButtonFlagsAlignTextBaseLine.Get()));
    }
    return false;
}

void UiSeparator()
{
    if (game::imgui::Separator.Resolved()) {
        game::imgui::Separator();
    } else if (game::imgui::SeparatorEx.Resolved() && game::imgui::SeparatorFlagsHorizontal.Resolved()) {
        game::imgui::SeparatorEx(static_cast<int>(game::imgui::SeparatorFlagsHorizontal.Get()));
    }
}

bool UiSlider(const char* label, float* value, float minValue, float maxValue, const char* format)
{
    float min = minValue;
    float max = maxValue;
    const bool changed = game::imgui::SliderScalar(label, static_cast<int>(game::imgui::DataTypeFloat.Get()), value,
                                                   &min, &max, format, 0);
    *value = std::clamp(*value, minValue, maxValue);
    return changed;
}

bool UiIntSlider(const char* label, int* value, int minValue, int maxValue, const char* format)
{
    int min = minValue;
    int max = maxValue;
    const bool changed =
        game::imgui::SliderScalar(label, static_cast<int>(game::imgui::DataTypeS32.Get()), value, &min, &max, format, 0);
    *value = std::clamp(*value, minValue, maxValue);
    return changed;
}

bool BindingItemGetter(void* data, int index, const char** text)
{
    const auto* bindings = static_cast<const std::vector<ShieldBinding>*>(data);
    if (!bindings || !text || index < 0 || index >= static_cast<int>(bindings->size())) {
        return false;
    }
    *text = (*bindings)[static_cast<size_t>(index)].shield.c_str();
    return true;
}

void UiSaveSoon()
{
    g_uiDirty = true;
    g_uiLastChange = GetTickCount();
}

void UiSaveNow()
{
    if (!g_uiDirty) {
        return;
    }
    g_uiDirty = false;
    SaveEditableSettings();
}

bool UiDrawContent()
{
    bool changed = false;
    game::imgui::Text("Shield light position");
    game::imgui::TextDisabled("Choose a shield, then correct its shield_light helper point.");
    game::imgui::Spacing();
    if (g_config.bindings.empty()) {
        game::imgui::TextDisabled("No shield bindings. Check [shields] and auto_detect.");
        return false;
    }
    if (g_uiSelected < 0 || g_uiSelected >= static_cast<int>(g_config.bindings.size())) {
        g_uiSelected = 0;
    }
    game::imgui::Combo("Shield##lbt_shield_select", &g_uiSelected, BindingItemGetter, &g_config.bindings,
                       static_cast<int>(g_config.bindings.size()), -1);
    ShieldBinding& binding = g_config.bindings[static_cast<size_t>(g_uiSelected)];
    game::imgui::Text("Helper: %s%s", binding.helper.c_str(), binding.autoDetected ? " (auto-detected)" : "");
    UiSeparator();
    changed |= UiSlider("Up (+) / down (-) (cm)##lbt_height", &binding.offset.heightCm, kShieldHeightMinCm,
                        kShieldHeightMaxCm, "%.1f cm");
    changed |= UiSlider("Behind (+) / forward (-) (cm)##lbt_back", &binding.offset.backCm, kShieldBackMinCm,
                        kShieldBackMaxCm, "%.1f cm");
    changed |= UiSlider("Right (+) / left (-) (cm)##lbt_side", &binding.offset.sideCm, kShieldSideMinCm,
                        kShieldSideMaxCm, "%.1f cm");
    game::imgui::TextDisabled("0, 0, 0 is the exact helper point; changes apply immediately.");
    game::imgui::TextDisabled("Changes save automatically after 0.5 s.");
    game::imgui::Spacing();
    if (UiButton("Reset this shield to 0, 0, 0")) {
        binding.offset = ShieldOffset{};
        changed = true;
    }
    UiSeparator();
    game::imgui::Text("Extra light columns (this shield)");
    game::imgui::TextDisabled("Count includes the main LBTD beam; the row is centered on the tuned shield point.");
    changed |= UiIntSlider("Beam count##lbt_extra_count", &binding.beamCount, kShieldBeamCountMin, kShieldBeamCountMax,
                           "%d");
    changed |= UiSlider("Beam spacing (cm)##lbt_extra_spacing", &binding.beamSpacingCm, kShieldBeamSpacingMinCm,
                        kShieldBeamSpacingMaxCm, "%.1f cm");
    game::imgui::TextDisabled("Spacing runs along the light's horizontal right axis. Extra columns are visual-only.");
    if (!g_fields.extraBeamsReady) {
        game::imgui::TextDisabled("Extra columns are unavailable on this game build (missing symbols).");
    }
    if (UiButton("Reset extra columns")) {
        binding.beamCount = kShieldBeamCountMin;
        binding.beamSpacingCm = kDefaultShieldBeamSpacingCm;
        changed = true;
    }
    UiSeparator();
    game::imgui::Text("Shield light beam (this shield)");
    game::imgui::TextDisabled("Multipliers on LBTD's current light style; 1.0x keeps LBTD's gun-light value.");
    changed |= UiSlider("Range multiplier##lbt_beam_range", &binding.beamStyle.rangeScale, kShieldRangeScaleMin,
                        kShieldRangeScaleMax, "%.2fx");
    changed |= UiSlider("Beam width multiplier##lbt_beam_width", &binding.beamStyle.widthScale,
                        kShieldWidthScaleMin, kShieldWidthScaleMax, "%.2fx");
    changed |= UiSlider("Cone length multiplier##lbt_beam_cone", &binding.beamStyle.coneLengthScale,
                        kShieldConeLengthScaleMin, kShieldConeLengthScaleMax, "%.2fx");
    game::imgui::TextDisabled("Range and beam width also change LBTD's blind cone for shield lights.");
    game::imgui::TextDisabled("Saved per shield in [shield_beam_scales]; [shield_light] is the fallback.");
    if (UiButton("Reset this shield's beam multipliers")) {
        binding.beamStyle = g_config.shieldLight;
        changed = true;
    }
    game::imgui::Spacing();
    if (UiButton("Close")) {
        g_uiOpen = false;
    }
    return changed;
}

void UiMenuButtonClicked(void*, float, float, void*)
{
    if (!g_uiReady || g_activation != Activation::Active || Editing()) {
        return;
    }
    g_uiOpen = !g_uiOpen;
    if (!g_uiOpen) {
        UiSaveNow();
    }
}

void UiRegisterMenuButton()
{
    DK2ML_MenuButton button = {sizeof(button)};
    button.label = "SHLD";
    button.tooltip = "LBTD Shield COMP Patch - adjust shield light positions";
    button.onClick = UiMenuButtonClicked;
    if (!dk2ml::gui::AddMenuButton(g_api, button)) {
        Log("warning: could not register the SHLD Esc-menu button");
    }
}

void UiTick()
{
    constexpr DWORD kSaveDelayMs = 500;
    const bool usable = g_uiReady && g_activation == Activation::Active && g_config.enabled && MissionRunning() &&
                        !Editing();
    if (!usable) {
        if (g_uiOpen) {
            g_uiOpen = false;
        }
        UiSetCapture(false);
        if (g_uiDirty) {
            UiSaveNow();
        }
        return;
    }
    if (!g_uiOpen) {
        UiSetCapture(false);
        if (g_uiDirty && GetTickCount() - g_uiLastChange >= kSaveDelayMs) {
            UiSaveNow();
        }
        return;
    }

    UiSetCapture(UiWantsInput());
    bool open = true;
    const int flags = static_cast<int>(game::imgui::WindowFlagsNoCollapse.Get() |
                                       game::imgui::WindowFlagsAlwaysAutoResize.Get());
    bool changed = false;
    if (game::imgui::Begin("Shield Light Positions##LBTD_HRT_Shield_COMP_Patch", &open, flags)) {
        changed = UiDrawContent();
    }
    game::imgui::End();
    if (changed) {
        UiSaveSoon();
    }
    if (!open || !g_uiOpen) {
        g_uiOpen = false;
        UiSaveNow();
        UiSetCapture(false);
    } else if (g_uiDirty && GetTickCount() - g_uiLastChange >= kSaveDelayMs) {
        UiSaveNow();
    }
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

// Applies the per-shield correction in the same axes as LBTD's gun light position: up/down in world Y, back along
// the light's aim direction, and right/left horizontally across it. Zero leaves the exact shield_light helper point.
Vec3 HorizontalRight(const Vec3& forward, const Vec3& left)
{
    const float level = std::sqrt(forward.x * forward.x + forward.z * forward.z);
    if (level <= 1e-4f) {
        return {0.0f, 0.0f, 0.0f};
    }
    Vec3 right{forward.z / level, 0.0f, -forward.x / level};
    if (right.x * left.x + right.z * left.z > 0.0f) {
        right.x = -right.x;
        right.z = -right.z;
    }
    return right;
}

// The shield light aims along the trooper's horizontal aim direction. A lowered gun tilts the weapon laser ray steeply
// down; using that ray for the shield light used to drag the beam onto the ground.
bool HorizontalAim(const Vec3& source, Vec3& out)
{
    const float levelSq = source.x * source.x + source.z * source.z;
    if (levelSq < 1e-8f) {
        return false;
    }
    const float inverse = 1.0f / std::sqrt(levelSq);
    out = {source.x * inverse, 0.0f, source.z * inverse};
    return true;
}

void ApplyShieldOffset(void* human, const Vec3& forward, const ShieldOffset& offset, Vec3& origin)
{
    if (offset.heightCm == 0.0f && offset.backCm == 0.0f && offset.sideCm == 0.0f) {
        return;
    }
    constexpr float kCm = 0.01f;
    const Vec3 right = HorizontalRight(forward, dk2ml::At<Vec3>(human, g_fields.entityLeftOffset));
    const float back = offset.backCm * kCm;
    const float side = offset.sideCm * kCm;
    origin.x += right.x * side - forward.x * back;
    origin.y += offset.heightCm * kCm - forward.y * back;
    origin.z += right.z * side - forward.z * back;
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
        const ShieldBinding* binding = FindBinding(g_config, name);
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

template <typename T> T ReadPacked(const void* base, int offset)
{
    T value{};
    std::memcpy(&value, static_cast<const uint8_t*>(base) + offset, sizeof(value));
    return value;
}

template <typename T> void WritePacked(void* base, int offset, const T& value)
{
    std::memcpy(static_cast<uint8_t*>(base) + offset, &value, sizeof(value));
}

uint32_t FloatBits(float value)
{
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

float FloatFromBits(uint32_t bits)
{
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

bool ValidLbtdLightStyle(const void* style)
{
    if (!style) {
        return false;
    }
    const int color = ReadPacked<int>(style, kLbtdStyleColorOffset);
    const int red = ReadPacked<int>(style, kLbtdStyleRedOffset);
    const int green = ReadPacked<int>(style, kLbtdStyleGreenOffset);
    const int blue = ReadPacked<int>(style, kLbtdStyleBlueOffset);
    const float brightness = ReadPacked<float>(style, kLbtdStyleBrightnessOffset);
    const float range = ReadPacked<float>(style, kLbtdStyleRangeOffset);
    const float width = ReadPacked<float>(style, kLbtdStyleWidthOffset);
    const float flicker = ReadPacked<float>(style, kLbtdStyleFlickerOffset);
    const uint8_t glow = ReadPacked<uint8_t>(style, kLbtdStyleGlowOffset);
    const float glowSize = ReadPacked<float>(style, kLbtdStyleGlowSizeOffset);
    const float glowAngle = ReadPacked<float>(style, kLbtdStyleGlowAngleOffset);
    const uint8_t cone = ReadPacked<uint8_t>(style, kLbtdStyleConeOffset);
    const float coneLength = ReadPacked<float>(style, kLbtdStyleConeLengthOffset);
    const float coneStrength = ReadPacked<float>(style, kLbtdStyleConeStrengthOffset);
    const uint8_t on = ReadPacked<uint8_t>(style, kLbtdStyleOnOffset);
    return color >= 0 && color <= 32 && red >= 0 && red <= 255 && green >= 0 && green <= 255 && blue >= 0 &&
           blue <= 255 && brightness >= 0.05f && brightness <= 32.0f && range >= 0.5f && range <= 100.0f &&
           width >= 1.0f && width <= 179.0f && flicker >= 0.0f && flicker <= 10.0f && glow <= 1 && glowSize >= 0.05f &&
           glowSize <= 8.0f && glowAngle >= 1.0f && glowAngle <= 180.0f && cone <= 1 && coneLength >= 0.05f &&
           coneLength <= 80.0f && coneStrength >= 0.01f && coneStrength <= 8.0f && on <= 1;
}

// LBTD's LightStyle is global and shared by every gun. For one shield Lights_Show call, scale only its range, width
// and visible cone length, then restore the original values in LightsShowPost. The same style is passed on to LBTD's
// blinding code, so range/width scaling also affects the tactical light's blind reach; the helper origin replacement
// remains independent and working even when this layout check rejects a future LBTD build.
bool ApplyShieldBeamStyle(DK2ML_Regs* regs, const void* style, const ShieldLightStyle& scaling)
{
    const bool neutral = std::fabs(scaling.rangeScale - 1.0f) < 0.0001f &&
                         std::fabs(scaling.widthScale - 1.0f) < 0.0001f &&
                         std::fabs(scaling.coneLengthScale - 1.0f) < 0.0001f;
    if (neutral || !style) {
        return false;
    }
    if (!ValidLbtdLightStyle(style)) {
        if (!g_loggedInvalidLightStyle) {
            g_loggedInvalidLightStyle = true;
            Log("warning: LBTD LightStyle layout was not recognized; shield light beam scaling is disabled, while the "
                "shield origin override remains active");
        }
        return false;
    }

    const float oldRange = ReadPacked<float>(style, kLbtdStyleRangeOffset);
    const float oldWidth = ReadPacked<float>(style, kLbtdStyleWidthOffset);
    const float oldConeLength = ReadPacked<float>(style, kLbtdStyleConeLengthOffset);
    const float newRange = std::clamp(oldRange * scaling.rangeScale, 2.0f, 50.0f);
    // LBTD's blind code accepts at most 179 degrees; keeping the visual width within the same bound avoids passing a
    // degenerate spot cone (> 180 degrees) to the renderer.
    const float newWidth = std::clamp(oldWidth * scaling.widthScale, 10.0f, 179.0f);
    const float newConeLength = std::clamp(oldConeLength * scaling.coneLengthScale, 0.5f, 20.0f);
    if (newRange == oldRange && newWidth == oldWidth && newConeLength == oldConeLength) {
        return false;
    }

    auto* writableStyle = const_cast<uint8_t*>(static_cast<const uint8_t*>(style));
    WritePacked(writableStyle, kLbtdStyleRangeOffset, newRange);
    WritePacked(writableStyle, kLbtdStyleWidthOffset, newWidth);
    WritePacked(writableStyle, kLbtdStyleConeLengthOffset, newConeLength);
    regs->scratch[0] = reinterpret_cast<uint64_t>(writableStyle);
    regs->scratch[1] = FloatBits(oldRange);
    regs->scratch[2] = FloatBits(oldWidth);
    regs->scratch[3] = FloatBits(oldConeLength);
    if (g_config.debugLog && !g_loggedBeamStyle) {
        g_loggedBeamStyle = true;
        Log("debug: shield light beam: range %.1f m -> %.1f m, width %.0f deg -> %.0f deg, cone %.1f m -> %.1f m",
            oldRange, newRange, oldWidth, newWidth, oldConeLength, newConeLength);
    }
    return true;
}

constexpr float kExtraPi = 3.14159265f;
constexpr float kExtraTiltDeg = 8.0f;
constexpr float kExtraGlowSizeM = 0.3f;
constexpr float kExtraGlowFadeDeg = 20.0f;
constexpr float kExtraConeAlpha = 128.0f;
constexpr float kExtraMinConeM = 0.1f;
constexpr float kExtraConeOverscan = 1.3f;
constexpr float kExtraFlickerAmount = 0.05f;
constexpr double kExtraFlickerHz = 3.0;
constexpr uint32_t kEntityPoolSize = 12000;
constexpr int kExtraGlowPart = 0;
constexpr int kExtraConePart = 1;
constexpr const char* kExtraTemplateNames[2] = {"dk2ml_vlasers_glow", "dk2ml_vlasers_cone"};

struct LightRgbPreset {
    int red, green, blue;
};
constexpr LightRgbPreset kLightRgbPresets[11] = {
    {255, 0, 0},   {0, 255, 0},   {0, 64, 255},   {0, 255, 255},  {255, 0, 255}, {255, 255, 0},
    {255, 128, 0}, {160, 32, 255}, {255, 255, 255}, {255, 105, 180}, {0, 0, 0},
};

Vec3 NormalizedVec(const Vec3& value)
{
    const float lengthSq = value.x * value.x + value.y * value.y + value.z * value.z;
    if (lengthSq < 1e-12f) {
        return {0.0f, 0.0f, 0.0f};
    }
    const float inverse = 1.0f / std::sqrt(lengthSq);
    return {value.x * inverse, value.y * inverse, value.z * inverse};
}

Vec3 CrossVec(const Vec3& a, const Vec3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

bool IsZeroVec(const Vec3& value)
{
    return value.x == 0.0f && value.y == 0.0f && value.z == 0.0f;
}

Matrix3 FromAxes(const Vec3& left, const Vec3& up, const Vec3& forward)
{
    Matrix3 result{};
    result.m[0] = {left.x, up.x, forward.x};
    result.m[1] = {left.y, up.y, forward.y};
    result.m[2] = {left.z, up.z, forward.z};
    return result;
}

Vec3 TiltedDirection(const Vec3& forward)
{
    const float level = std::sqrt(forward.x * forward.x + forward.z * forward.z);
    if (level < 1e-4f) {
        return forward;
    }
    const float pitch = std::atan2(forward.y, level) - kExtraTiltDeg * kExtraPi / 180.0f;
    const float across = std::cos(pitch) / level;
    return {forward.x * across, std::sin(pitch), forward.z * across};
}

Matrix3 FacingRotation(const Vec3& forward)
{
    const Vec3 f = NormalizedVec(forward);
    Vec3 left = NormalizedVec(CrossVec({0.0f, 1.0f, 0.0f}, f));
    if (IsZeroVec(left)) {
        left = {1.0f, 0.0f, 0.0f};
    }
    return FromAxes(left, CrossVec(f, left), f);
}

Matrix3 AlongRotation(const Vec3& direction)
{
    const Vec3 left = NormalizedVec(direction);
    Vec3 forward = NormalizedVec(CrossVec(left, {0.0f, 1.0f, 0.0f}));
    if (IsZeroVec(forward)) {
        forward = {0.0f, 0.0f, 1.0f};
    }
    return FromAxes(left, CrossVec(forward, left), forward);
}

float WobbleValue(double t, double phase)
{
    constexpr double kTau = 2.0 * 3.14159265358979;
    const double sum = std::sin(kTau * (t + phase)) + 0.5 * std::sin(kTau * (2.3 * t + 2.17 * phase + 0.31)) +
                       0.25 * std::sin(kTau * (4.1 * t + 3.41 * phase + 0.73));
    return static_cast<float>(sum / 1.75);
}

double HumanPhase(void* human, double offset)
{
    const double phase = dk2ml::At<uint32_t>(human, g_fields.entityIdOffset) * 0.6180339887 + offset;
    return phase - std::floor(phase);
}

float SmoothstepValue(float edge0, float edge1, float x)
{
    const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

float GlowSeenValue(const void* style, const Vec3& from, const Vec3& aim)
{
    const float glowAngle = ReadPacked<float>(style, kLbtdStyleGlowAngleOffset);
    if (glowAngle >= 180.0f) {
        return 1.0f;
    }
    const Vec3 camera = *game::BillboardCameraOrigin;
    const Vec3 toCamera = NormalizedVec({camera.x - from.x, camera.y - from.y, camera.z - from.z});
    const Vec3 direction = NormalizedVec(aim);
    const float cosine = toCamera.x * direction.x + toCamera.y * direction.y + toCamera.z * direction.z;
    const float angle = std::acos(std::clamp(cosine, -1.0f, 1.0f)) * 180.0f / kExtraPi;
    return 1.0f - SmoothstepValue(glowAngle, glowAngle + kExtraGlowFadeDeg, angle);
}

uint32_t StyleRgbFromMemory(const void* style)
{
    const int color = ReadPacked<int>(style, kLbtdStyleColorOffset);
    const int index = std::clamp(color, 0, 10);
    const bool custom = index == 10;
    const uint32_t red =
        static_cast<uint32_t>(custom ? ReadPacked<int>(style, kLbtdStyleRedOffset) : kLightRgbPresets[index].red);
    const uint32_t green =
        static_cast<uint32_t>(custom ? ReadPacked<int>(style, kLbtdStyleGreenOffset) : kLightRgbPresets[index].green);
    const uint32_t blue =
        static_cast<uint32_t>(custom ? ReadPacked<int>(style, kLbtdStyleBlueOffset) : kLightRgbPresets[index].blue);
    return (blue << 16) | (green << 8) | red;
}

void* ExtraRenderObject(void* entity)
{
    if (!entity || !game::EntityClientRenderObject2D.Resolved()) {
        return nullptr;
    }
    return dk2ml::At<void*>(entity, game::EntityClientRenderObject2D.Offset());
}

void SetExtraSpriteColor(void* entity, uint32_t color)
{
    void* sprite = ExtraRenderObject(entity);
    if (!sprite) {
        return;
    }
    for (int vertex = 0; vertex < kQuadVertices; ++vertex) {
        dk2ml::At<uint32_t>(sprite, g_fields.renderQuadOffset + vertex * g_fields.vertexSize +
                                         g_fields.vertexColorOffset) = color;
    }
}

void SetExtraSpriteSize(void* entity, float length, float width)
{
    void* sprite = ExtraRenderObject(entity);
    if (!sprite) {
        return;
    }
    dk2ml::At<float>(sprite, game::RenderObject2DSize.Offset() + game::Vector2X.Offset()) = length;
    dk2ml::At<float>(sprite, game::RenderObject2DSize.Offset() + game::Vector2Y.Offset()) = width;
    dk2ml::At<bool>(sprite, game::RenderObject2DNeedsUpdate.Offset()) = true;
}

void SetExtraSpriteTransform(void* entity, const Vec3& origin, const Matrix3& rotation)
{
    if (!entity || !game::EntityCommonSetTransform.Resolved()) {
        return;
    }
    const float scale = dk2ml::At<float>(entity, g_fields.entityScaleOffset);
    game::EntityCommonSetTransform(entity, &origin, &rotation, scale);
}

void DisableExtraLight(void* entity)
{
    dk2ml::At<bool>(entity, g_fields.lightDisabledOffset) = true;
    for (const dk2ml::Field<uint8_t>* params : {&game::LightClientLight, &game::LightClientLightCurrent}) {
        dk2ml::At<int32_t>(entity, params->Offset() + game::LightParamsLimitType.Offset()) =
            static_cast<int32_t>(game::LightLimitNone.Get());
    }
    dk2ml::At<bool>(entity, g_fields.lightDataChangedOffset) = true;
}

void* LiveExtraEntity(ExtraSprite& piece)
{
    if (!piece.entity || piece.id == 0 || piece.id >= kEntityPoolSize) {
        piece = {};
        return nullptr;
    }
    if (!game::GameClient.Resolved() || !game::GameCommonEntityPool.Resolved()) {
        return nullptr;
    }
    void* client = *game::GameClient;
    if (!client) {
        return nullptr;
    }
    void* const* pool = &dk2ml::At<void*>(client, game::GameCommonEntityPool.Offset());
    if (pool[piece.id] != piece.entity) {
        piece = {};
        return nullptr;
    }
    return piece.entity;
}

void* CreateExtraSprite(int part, ExtraSprite& piece)
{
    if (!g_fields.extraBeamsReady || (part != kExtraGlowPart && part != kExtraConePart)) {
        return nullptr;
    }
    bool& failed = part == kExtraGlowPart ? g_extraGlowTemplateFailed : g_extraConeTemplateFailed;
    if (failed) {
        return nullptr;
    }
    void* client = *game::GameClient;
    if (!client) {
        return nullptr;
    }
    void* entity = game::GameClientCreateRuntimeEntity(client, kExtraTemplateNames[part], nullptr, true);
    if (!entity) {
        failed = true;
        if (!g_loggedExtraTemplateFailure) {
            g_loggedExtraTemplateFailure = true;
            Log("could not create LBTD sprite template \"%s\" for extra shield light columns; extra columns are "
                "disabled until the next mission",
                kExtraTemplateNames[part]);
        }
        return nullptr;
    }
    game::LightClientInit(entity);
    DisableExtraLight(entity);
    SetExtraSpriteColor(entity, 0);
    const uint32_t id = dk2ml::At<uint32_t>(entity, g_fields.entityIdOffset);
    if (id == 0 || id >= kEntityPoolSize) {
        return nullptr;
    }
    piece.id = id;
    piece.entity = entity;
    return entity;
}

bool EnsureExtraSprite(int part, ExtraSprite& piece)
{
    if (LiveExtraEntity(piece)) {
        return true;
    }
    piece = {};
    return CreateExtraSprite(part, piece) != nullptr;
}

void HideExtraBeamsForHuman(void* human)
{
    const auto found = g_extraBeamSets.find(human);
    if (found == g_extraBeamSets.end()) {
        return;
    }
    for (ExtraBeamSprites& beam : found->second.beams) {
        if (void* glow = LiveExtraEntity(beam.glow)) {
            SetExtraSpriteColor(glow, 0);
        }
        if (void* cone = LiveExtraEntity(beam.cone)) {
            SetExtraSpriteColor(cone, 0);
        }
    }
}

void MarkExtraSpriteDeleted(ExtraSprite& piece)
{
    if (void* entity = LiveExtraEntity(piece)) {
        if (game::EntityFlags.Resolved() && game::EntityDeleteMe.Resolved()) {
            dk2ml::At<uint32_t>(entity, game::EntityFlags.Offset()) |=
                static_cast<uint32_t>(game::EntityDeleteMe.Get());
        }
    }
    piece = {};
}

void DeleteExtraBeamsForHuman(void* human)
{
    const auto found = g_extraBeamSets.find(human);
    if (found == g_extraBeamSets.end()) {
        return;
    }
    for (ExtraBeamSprites& beam : found->second.beams) {
        MarkExtraSpriteDeleted(beam.glow);
        MarkExtraSpriteDeleted(beam.cone);
    }
    g_extraBeamSets.erase(found);
}

void DeleteAllExtraBeams()
{
    for (auto& entry : g_extraBeamSets) {
        for (ExtraBeamSprites& beam : entry.second.beams) {
            MarkExtraSpriteDeleted(beam.glow);
            MarkExtraSpriteDeleted(beam.cone);
        }
    }
    g_extraBeamSets.clear();
    g_extraGlowTemplateFailed = false;
    g_extraConeTemplateFailed = false;
    g_loggedExtraTemplateFailure = false;
}

int ExtraBeamDestructorPre(DK2ML_Regs* regs, void*)
{
    DeleteExtraBeamsForHuman(reinterpret_cast<void*>(DK2ML_Arg(regs, 0)));
    return DK2ML_CALL_ORIGINAL;
}

void UpdateExtraBeamsForShield(void* human, const ShieldBinding& binding, const Vec3& center, const Vec3& forward,
                               float reachM, const void* style)
{
    const int total = std::clamp(binding.beamCount, kShieldBeamCountMin, kShieldBeamCountMax);
    if (!g_fields.extraBeamsReady || !style || !ValidLbtdLightStyle(style) || total <= kShieldBeamCountMin ||
        Editing()) {
        HideExtraBeamsForHuman(human);
        return;
    }
    const bool glowEnabled = ReadPacked<uint8_t>(style, kLbtdStyleGlowOffset) != 0;
    const bool coneEnabled = ReadPacked<uint8_t>(style, kLbtdStyleConeOffset) != 0;
    if (!glowEnabled && !coneEnabled) {
        HideExtraBeamsForHuman(human);
        return;
    }

    ExtraBeamSet& set = g_extraBeamSets[human];
    HideExtraBeamsForHuman(human);

    const float flicker = ReadPacked<float>(style, kLbtdStyleFlickerOffset);
    const float glowSize = ReadPacked<float>(style, kLbtdStyleGlowSizeOffset);
    const float coneLength = ReadPacked<float>(style, kLbtdStyleConeLengthOffset);
    const float coneStrength = ReadPacked<float>(style, kLbtdStyleConeStrengthOffset);
    const float widthDeg = ReadPacked<float>(style, kLbtdStyleWidthOffset);
    const float spacingM = std::clamp(binding.beamSpacingCm, kShieldBeamSpacingMinCm, kShieldBeamSpacingMaxCm) * 0.01f;
    const float halfSpan = (total - 1) * 0.5f;
    const int primaryIndex = (total - 1) / 2;
    const Vec3 aim = TiltedDirection(forward);
    const Vec3 right = HorizontalRight(forward, dk2ml::At<Vec3>(human, g_fields.entityLeftOffset));
    const uint32_t rgb = StyleRgbFromMemory(style);
    const float level = 1.0f + flicker * kExtraFlickerAmount * WobbleValue(
        (*game::GameClient ? dk2ml::At<int32_t>(*game::GameClient, game::GameCommonGameTime.Offset()) / 1000.0 : 0.0),
        HumanPhase(human, 0.61));
    const float length = std::min(coneLength, reachM);
    const bool canCone = coneEnabled && length >= kExtraMinConeM;
    const float coneWidth = kExtraConeOverscan * 2.0f * length * std::tan(widthDeg * 0.5f * kExtraPi / 180.0f);

    int extraIndex = 0;
    for (int i = 0; i < total && extraIndex < kExtraBeamsMax; ++i) {
        if (i == primaryIndex) {
            continue;
        }
        const float lateral = (i - halfSpan) * spacingM;
        const Vec3 position{center.x + right.x * lateral, center.y + right.y * lateral, center.z + right.z * lateral};
        ExtraBeamSprites& sprites = set.beams[extraIndex++];

        if (glowEnabled) {
            if (void* glow = LiveExtraEntity(sprites.glow) ? sprites.glow.entity
                                                           : (EnsureExtraSprite(kExtraGlowPart, sprites.glow)
                                                                  ? sprites.glow.entity
                                                                  : nullptr)) {
                const float seen = std::min(GlowSeenValue(style, position, aim) * level, 1.0f);
                if (seen <= 0.0f) {
                    SetExtraSpriteColor(glow, 0);
                } else {
                    const Matrix3 rotation = FacingRotation({0.0f, 0.0f, 1.0f});
                    SetExtraSpriteTransform(glow, position, rotation);
                    const float size = kExtraGlowSizeM * glowSize;
                    SetExtraSpriteSize(glow, size, size);
                    uint32_t color = static_cast<uint32_t>(std::lround(255.0f * seen)) << 24;
                    for (int shift = 0; shift < 24; shift += 8) {
                        color |= static_cast<uint32_t>(
                                     std::lround(static_cast<float>((rgb >> shift) & 0xFF) * seen))
                                 << shift;
                    }
                    SetExtraSpriteColor(glow, color);
                }
            }
        }

        if (canCone) {
            if (void* cone = LiveExtraEntity(sprites.cone) ? sprites.cone.entity
                                                           : (EnsureExtraSprite(kExtraConePart, sprites.cone)
                                                                  ? sprites.cone.entity
                                                                  : nullptr)) {
                const Vec3 middle{position.x + aim.x * length * 0.5f, position.y + aim.y * length * 0.5f,
                                  position.z + aim.z * length * 0.5f};
                const Matrix3 rotation = AlongRotation(aim);
                SetExtraSpriteTransform(cone, middle, rotation);
                SetExtraSpriteSize(cone, length, coneWidth);
                const uint32_t alpha =
                    static_cast<uint32_t>(std::clamp(kExtraConeAlpha * coneStrength * level, 1.0f, 255.0f));
                SetExtraSpriteColor(cone, (alpha << 24) | rgb);
            }
        }
    }
}

int LightsShowPre(DK2ML_Regs* regs, void*)
{
    regs->scratch[0] = 0;
    regs->scratch[1] = 0;
    regs->scratch[2] = 0;
    regs->scratch[3] = 0;
    if (g_activation != Activation::Active || !g_lbtdHooked || !g_config.enabled) {
        return DK2ML_CALL_ORIGINAL;
    }
    void* human = reinterpret_cast<void*>(DK2ML_Arg(regs, 0));
    const void* style = reinterpret_cast<const void*>(DK2ML_Arg(regs, 1));
    void* from = reinterpret_cast<void*>(DK2ML_Arg(regs, 2));
    void* forwardRef = reinterpret_cast<void*>(DK2ML_Arg(regs, 3));
    if (!human || !style || !from || !forwardRef) {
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
    const Vec3 rawForward = *static_cast<const Vec3*>(forwardRef);
    Vec3 forward = rawForward;
    bool horizontal = false;
    if (g_fields.aimDirectionOffset >= 0) {
        horizontal = HorizontalAim(dk2ml::At<Vec3>(human, g_fields.aimDirectionOffset), forward);
    }
    if (!horizontal) {
        horizontal = HorizontalAim(dk2ml::At<Vec3>(human, g_fields.entityForwardOffset), forward);
    }
    if (!horizontal) {
        horizontal = HorizontalAim(rawForward, forward);
    }
    if (!horizontal) {
        forward = rawForward;
    }
    if (g_config.debugLog && !g_loggedHorizontalAim && rawForward.y < -0.15f) {
        g_loggedHorizontalAim = true;
        Log("debug: shield light kept horizontal for a lowered gun: weapon ray (%.2f, %.2f, %.2f) -> shield aim "
            "(%.2f, %.2f, %.2f)",
            rawForward.x, rawForward.y, rawForward.z, forward.x, forward.y, forward.z);
    }
    ApplyShieldOffset(human, forward, use.binding->offset, origin);
    const Vec3 center = origin;
    const int totalBeams = std::clamp(use.binding->beamCount, kShieldBeamCountMin, kShieldBeamCountMax);
    const float spacingM = std::clamp(use.binding->beamSpacingCm, kShieldBeamSpacingMinCm, kShieldBeamSpacingMaxCm) *
                           0.01f;
    const int primaryIndex = (totalBeams - 1) / 2;
    const Vec3 right = HorizontalRight(forward, dk2ml::At<Vec3>(human, g_fields.entityLeftOffset));
    const float primaryLateral = (static_cast<float>(primaryIndex) - (totalBeams - 1) * 0.5f) * spacingM;
    origin.x = center.x + right.x * primaryLateral;
    origin.y = center.y + right.y * primaryLateral;
    origin.z = center.z + right.z * primaryLateral;
    // LBTD receives the shield helper origin and the horizontal shield aim direction. The local copies live for the
    // whole hooked call and reach the sprites and Blind_AddLight.
    g_threadLightFrom = origin;
    DK2ML_SetArg(regs, 2, reinterpret_cast<uint64_t>(&g_threadLightFrom));
    g_threadLightForward = forward;
    DK2ML_SetArg(regs, 3, reinterpret_cast<uint64_t>(&g_threadLightForward));
    ApplyShieldBeamStyle(regs, style, use.binding->beamStyle);
    UpdateExtraBeamsForShield(human, *use.binding, center, forward, dk2ml::Arg<float>(regs, 4), style);
    if (g_tlsUpdateHuman == human) {
        g_tlsSawShieldLight = true;
    }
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
        Log("shield light active: human %u, shield '%s', helper '%s', origin (%.2f, %.2f, %.2f), offset "
            "(up %.2f, back %.2f, right %.2f) cm",
            HumanId(human), use.binding->shield.c_str(), use.binding->helper.c_str(), origin.x, origin.y, origin.z,
            use.binding->offset.heightCm, use.binding->offset.backCm, use.binding->offset.sideCm);
    }
    return DK2ML_CALL_ORIGINAL;
}

void LightsShowPost(DK2ML_Regs* regs, void*)
{
    void* style = reinterpret_cast<void*>(regs->scratch[0]);
    if (style) {
        WritePacked(style, kLbtdStyleRangeOffset, FloatFromBits(static_cast<uint32_t>(regs->scratch[1])));
        WritePacked(style, kLbtdStyleWidthOffset, FloatFromBits(static_cast<uint32_t>(regs->scratch[2])));
        WritePacked(style, kLbtdStyleConeLengthOffset, FloatFromBits(static_cast<uint32_t>(regs->scratch[3])));
    }
    regs->scratch[0] = 0;
    regs->scratch[1] = 0;
    regs->scratch[2] = 0;
    regs->scratch[3] = 0;
}

int HumanUpdatePre(DK2ML_Regs* regs, void*)
{
    regs->scratch[0] = 0;
    regs->scratch[1] = 0;
    void* human = reinterpret_cast<void*>(DK2ML_Arg(regs, 0));
    g_tlsUpdateHuman = human;
    g_tlsSawShieldLight = false;
    if (g_activation != Activation::Active || !g_lbtdHooked || !g_updateHookReady || !g_config.enabled || !human) {
        return DK2ML_CALL_ORIGINAL;
    }
    if (!g_config.forceGunLight || !g_fields.forceReady || Editing()) {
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
    if (item) {
        // We only set the flag when it was false before the call, so restore exactly that state.
        dk2ml::At<bool>(item, g_fields.hasLaserOffset) = false;
        HideArtificialLaser(human);
    }
    void* updateHuman = g_tlsUpdateHuman;
    const bool sawShieldLight = g_tlsSawShieldLight;
    g_tlsUpdateHuman = nullptr;
    g_tlsSawShieldLight = false;
    if (updateHuman && !sawShieldLight) {
        HideExtraBeamsForHuman(updateHuman);
    }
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
    if (g_api->CreateSafeHook(lightsShow.address, LightsShowPre, LightsShowPost, nullptr) != DK2ML_OK) {
        Log("could not create the LBTD Lights_Show hook; patch inactive");
        return;
    }
    if (g_api->EnableHook(lightsShow.address) != DK2ML_OK) {
        Log("could not enable the LBTD Lights_Show hook; patch inactive");
        return;
    }
    g_lbtdLightsShow = lightsShow.address;
    g_lbtdHooked = true;

    if (g_fields.extraBeamsReady) {
        g_extraDestructorHookReady =
            dk2ml::Hook(g_api, game::HumanClientDeletingDestructor, ExtraBeamDestructorPre);
        if (!g_extraDestructorHookReady) {
            g_fields.extraBeamsReady = false;
            Log("extra shield light columns unavailable: could not hook Human_Client destructor for cleanup");
        }
    }
    if ((g_config.forceGunLight && g_fields.forceReady) || g_fields.extraBeamsReady) {
        g_updateHookReady = dk2ml::Hook(g_api, game::HumanClientUpdate, HumanUpdatePre, HumanUpdatePost);
        if (!g_updateHookReady) {
            g_fields.extraBeamsReady = false;
            Log("could not hook Human_Client::Update; gun-light assist and extra shield light columns unavailable, "
                "shield light only works on firearms with an existing LBTD light");
        } else if (g_config.forceGunLight && g_fields.forceReady && !g_fields.laserSuppressReady) {
            Log("warning: game laser fields are unavailable; the gun-light assist may also show a weapon laser on a "
                "firearm without a stock laser");
        }
    } else if (g_config.forceGunLight && !g_fields.forceReady) {
        Log("gun-light assist unavailable on this game build; shield light will only work on firearms that already "
            "have an LBTD light");
    }
    if (!g_fields.extraBeamsReady) {
        Log("extra visual shield light columns are unavailable on this game build; the main LBTD shield light still "
            "works");
    }

    g_activation = Activation::Active;
    Log("ready: LBTD Lights_Show RVA 0x%X via %s; %u shield binding(s); force_gun_light=%d; extra_visual_columns=%d; "
        "shield origin has priority over the firearm light",
        lightsShow.rva, lightsShow.method, static_cast<unsigned>(g_config.bindings.size()),
        g_config.forceGunLight ? 1 : 0, g_fields.extraBeamsReady ? 1 : 0);
    if (g_config.debugLog) {
        for (const ShieldBinding& binding : g_config.bindings) {
            Log("debug: binding '%s' -> helper '%s'", binding.shield.c_str(), binding.helper.c_str());
        }
    }
}

void OnPluginsLoaded(const DK2ML_Event*, void*)
{
    Activate();
}

void OnMapLoaded(const DK2ML_Event*, void*)
{
    DeleteAllExtraBeams();
}

void OnFrame(const DK2ML_Event*, void*)
{
    // PLUGINS_LOADED is the normal activation point. This one-shot fallback covers loaders that do not deliver it.
    if (g_activation == Activation::Idle) {
        Activate();
    }
    UiTick();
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
    g_uiReady = UiBindingsAvailable();

    // PLUGINS_LOADED fires after every plugin's init, so dk2_lightblind.dll is present no matter which mod loaded first.
    const bool pluginsLoaded = dk2ml::On(api, DK2ML_EVENT_PLUGINS_LOADED, OnPluginsLoaded);
    const bool frameFallback = dk2ml::On(api, DK2ML_EVENT_FRAME, OnFrame);
    const bool mapLoaded = dk2ml::On(api, DK2ML_EVENT_MAP_LOADED, OnMapLoaded);
    if (!pluginsLoaded && !frameFallback) {
        Log("could not subscribe to PLUGINS_LOADED or FRAME; patch inactive");
        return 3;
    }
    if (!mapLoaded) {
        Log("warning: could not subscribe to MAP_LOADED; extra shield light columns may persist until their owner is "
            "destroyed");
    }
    if (g_config.enabled) {
        if (g_uiReady) {
            UiRegisterMenuButton();
        } else {
            Log("in-game shield position panel unavailable: required ImGui symbols are missing from this game build");
        }
    }
    return 0;
}
