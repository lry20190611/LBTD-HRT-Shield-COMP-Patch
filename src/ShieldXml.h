#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

struct ShieldXmlEntry {
    std::string name;
    std::vector<std::string> attachSlots;
};

// Reads <Shield name="..."> blocks in an equipment XML document and collects the attachSlot values on their
// RenderObject3D children. Comments are ignored. Values are decoded from the usual XML entities.
std::vector<ShieldXmlEntry> ParseShieldXml(std::string_view xml);

struct ShieldXmlDiscovery {
    std::vector<std::string> names; // unique, ASCII case-insensitive, sorted
    size_t xmlFilesScanned = 0;
    size_t xmlFilesRead = 0;
    size_t shieldTemplates = 0;
    size_t matchingTemplates = 0;
};

// Recursively scans every .xml under each equipment root. A template matches when any of its RenderObject3D tags has
// the requested attachSlot. Callers normally pass the game's equipment folders and the equipment folder of each
// installed mod.
ShieldXmlDiscovery DiscoverShieldLightShields(const std::vector<std::filesystem::path>& equipmentRoots,
                                              std::string_view attachSlot);
