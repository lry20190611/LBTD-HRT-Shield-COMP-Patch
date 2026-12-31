#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <system_error>

#include "ShieldXml.h"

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
        if (ca != cb) return false;
    }
    return true;
}

bool ContainsNoCase(std::string_view haystack, std::string_view needle)
{
    if (needle.empty()) {
        return true;
    }
    for (size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        if (EqualsNoCase(haystack.substr(i, needle.size()), needle)) {
            return true;
        }
    }
    return false;
}

std::string LowerAscii(std::string text)
{
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return text;
}

void AppendUtf8(std::string& out, uint32_t cp)
{
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

std::string DecodeEntities(std::string_view value)
{
    std::string out;
    out.reserve(value.size());
    size_t p = 0;
    while (p < value.size()) {
        if (value[p] != '&') {
            out.push_back(value[p++]);
            continue;
        }
        const size_t semicolon = value.find(';', p + 1);
        if (semicolon == std::string_view::npos || semicolon - p > 16) {
            out.push_back(value[p++]);
            continue;
        }
        const std::string_view entity = value.substr(p + 1, semicolon - p - 1);
        bool decoded = true;
        if (entity == "amp") out.push_back('&');
        else if (entity == "lt") out.push_back('<');
        else if (entity == "gt") out.push_back('>');
        else if (entity == "quot") out.push_back('"');
        else if (entity == "apos") out.push_back('\'');
        else if (!entity.empty() && entity[0] == '#') {
            uint32_t cp = 0;
            const bool hex = entity.size() > 1 && (entity[1] == 'x' || entity[1] == 'X');
            const std::string_view number = entity.substr(hex ? 2 : 1);
            const auto [end, ec] = std::from_chars(number.data(), number.data() + number.size(), cp, hex ? 16 : 10);
            if (ec == std::errc{} && end == number.data() + number.size() && cp > 0 && cp <= 0x10FFFF) {
                AppendUtf8(out, cp);
            } else {
                decoded = false;
            }
        } else {
            decoded = false;
        }
        if (decoded) {
            p = semicolon + 1;
        } else {
            out.push_back(value[p++]);
        }
    }
    return out;
}

std::string StripComments(std::string_view xml)
{
    std::string out;
    out.reserve(xml.size());
    size_t p = 0;
    while (p < xml.size()) {
        const size_t open = xml.find("<!--", p);
        if (open == std::string_view::npos) {
            out.append(xml.data() + p, xml.size() - p);
            break;
        }
        out.append(xml.data() + p, open - p);
        const size_t close = xml.find("-->", open + 4);
        if (close == std::string_view::npos) {
            break;
        }
        p = close + 3;
    }
    return out;
}

struct TagView {
    std::string_view name;
    std::string_view attributes;
    size_t next = 0;
    bool closing = false;
    bool selfClosing = false;
};

bool ParseTag(std::string_view xml, size_t lt, TagView& tag)
{
    if (lt >= xml.size() || xml[lt] != '<') {
        return false;
    }
    size_t p = lt + 1;
    while (p < xml.size() && (xml[p] == ' ' || xml[p] == '\t' || xml[p] == '\r' || xml[p] == '\n')) ++p;
    if (p < xml.size() && xml[p] == '/') {
        tag.closing = true;
        ++p;
    }
    const size_t nameBegin = p;
    while (p < xml.size()) {
        const char c = xml[p];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '>' || c == '/') break;
        ++p;
    }
    tag.name = xml.substr(nameBegin, p - nameBegin);
    const size_t attrBegin = p;
    char quote = 0;
    while (p < xml.size()) {
        const char c = xml[p];
        if (quote) {
            if (c == quote) quote = 0;
        } else if (c == '"' || c == '\'') {
            quote = c;
        } else if (c == '>') {
            break;
        }
        ++p;
    }
    if (p >= xml.size()) {
        return false;
    }
    tag.attributes = xml.substr(attrBegin, p - attrBegin);
    tag.selfClosing = !tag.attributes.empty() && tag.attributes.back() == '/';
    tag.next = p + 1;
    return !tag.name.empty();
}

std::optional<std::string_view> Attribute(std::string_view attributes, std::string_view wanted)
{
    size_t p = 0;
    while (p < attributes.size()) {
        while (p < attributes.size() &&
               (attributes[p] == ' ' || attributes[p] == '\t' || attributes[p] == '\r' || attributes[p] == '\n')) {
            ++p;
        }
        if (p >= attributes.size() || attributes[p] == '/') {
            break;
        }
        const size_t nameBegin = p;
        while (p < attributes.size() && attributes[p] != '=' && attributes[p] != ' ' && attributes[p] != '\t' &&
               attributes[p] != '\r' && attributes[p] != '\n' && attributes[p] != '/') {
            ++p;
        }
        const std::string_view name = attributes.substr(nameBegin, p - nameBegin);
        while (p < attributes.size() &&
               (attributes[p] == ' ' || attributes[p] == '\t' || attributes[p] == '\r' || attributes[p] == '\n')) {
            ++p;
        }
        if (p >= attributes.size() || attributes[p] != '=') {
            continue;
        }
        ++p;
        while (p < attributes.size() &&
               (attributes[p] == ' ' || attributes[p] == '\t' || attributes[p] == '\r' || attributes[p] == '\n')) {
            ++p;
        }
        if (p >= attributes.size()) {
            break;
        }
        std::string_view value;
        if (attributes[p] == '"' || attributes[p] == '\'') {
            const char quote = attributes[p++];
            const size_t valueBegin = p;
            while (p < attributes.size() && attributes[p] != quote) ++p;
            value = attributes.substr(valueBegin, p - valueBegin);
            if (p < attributes.size()) ++p;
        } else {
            const size_t valueBegin = p;
            while (p < attributes.size() && attributes[p] != ' ' && attributes[p] != '\t' && attributes[p] != '\r' &&
                   attributes[p] != '\n') {
                ++p;
            }
            value = attributes.substr(valueBegin, p - valueBegin);
        }
        if (name == wanted) {
            return value;
        }
    }
    return std::nullopt;
}

bool IsShieldOpenTagBoundary(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '>' || c == '/';
}

std::string DecodeXmlFile(const std::filesystem::path& path, bool& ok)
{
    ok = false;
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return {};
    }
    const std::string raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (raw.size() >= 3 && static_cast<unsigned char>(raw[0]) == 0xEF &&
        static_cast<unsigned char>(raw[1]) == 0xBB && static_cast<unsigned char>(raw[2]) == 0xBF) {
        ok = true;
        return raw.substr(3);
    }
    if (raw.size() >= 2 && static_cast<unsigned char>(raw[0]) == 0xFF &&
        static_cast<unsigned char>(raw[1]) == 0xFE) {
        const size_t chars = (raw.size() - 2) / sizeof(wchar_t);
        std::wstring wide(chars, L'\0');
        if (chars) {
            std::memcpy(wide.data(), raw.data() + 2, chars * sizeof(wchar_t));
        }
        const int count = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0,
                                              nullptr, nullptr);
        if (count <= 0) {
            return {};
        }
        std::string out(static_cast<size_t>(count), '\0');
        WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), count, nullptr,
                            nullptr);
        ok = true;
        return out;
    }
    ok = true;
    return raw;
}

bool XmlExtension(const std::filesystem::path& path)
{
    return _wcsicmp(path.extension().c_str(), L".xml") == 0;
}

} // namespace

std::vector<ShieldXmlEntry> ParseShieldXml(std::string_view xml)
{
    std::vector<ShieldXmlEntry> entries;
    const std::string clean = StripComments(xml);
    size_t search = 0;
    while (search < clean.size()) {
        const size_t open = clean.find("<Shield", search);
        if (open == std::string::npos) {
            break;
        }
        const size_t boundary = open + 7;
        if (boundary >= clean.size() || !IsShieldOpenTagBoundary(clean[boundary])) {
            search = boundary;
            continue;
        }
        TagView tag;
        if (!ParseTag(clean, open, tag) || tag.closing || tag.name != "Shield") {
            search = boundary;
            continue;
        }
        std::string name;
        if (const auto rawName = Attribute(tag.attributes, "name")) {
            name = DecodeEntities(*rawName);
        }
        if (name.empty()) {
            search = tag.next;
            continue;
        }

        ShieldXmlEntry entry;
        entry.name = name;
        size_t contentEnd = tag.next;
        if (!tag.selfClosing) {
            contentEnd = clean.find("</Shield", tag.next);
            if (contentEnd == std::string::npos) {
                break;
            }
            const std::string_view content(clean.data() + tag.next, contentEnd - tag.next);
            size_t p = 0;
            while (p < content.size()) {
                const size_t lt = content.find('<', p);
                if (lt == std::string_view::npos) {
                    break;
                }
                TagView child;
                if (!ParseTag(content, lt, child)) {
                    break;
                }
                if (!child.closing && child.name == "RenderObject3D") {
                    if (const auto slot = Attribute(child.attributes, "attachSlot")) {
                        const std::string decoded = DecodeEntities(*slot);
                        if (!decoded.empty()) {
                            entry.attachSlots.push_back(decoded);
                        }
                    }
                }
                p = child.next;
            }
        }
        entries.push_back(std::move(entry));
        const size_t closeEnd = clean.find('>', contentEnd);
        search = closeEnd == std::string::npos ? contentEnd + 8 : closeEnd + 1;
    }
    return entries;
}

ShieldXmlDiscovery DiscoverShieldLightShields(const std::vector<std::filesystem::path>& equipmentRoots,
                                              std::string_view attachSlot)
{
    ShieldXmlDiscovery result;
    std::vector<std::filesystem::path> files;
    for (const auto& root : equipmentRoots) {
        std::error_code error;
        if (!std::filesystem::is_directory(root, error)) {
            continue;
        }
        std::filesystem::recursive_directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied,
                                                          error);
        const std::filesystem::recursive_directory_iterator end;
        while (!error && it != end) {
            if (it->is_regular_file(error) && XmlExtension(it->path())) {
                files.push_back(it->path());
            }
            it.increment(error);
            if (error) {
                error.clear();
            }
        }
    }
    std::sort(files.begin(), files.end(),
              [](const std::filesystem::path& a, const std::filesystem::path& b) { return a.native() < b.native(); });
    files.erase(std::unique(files.begin(), files.end()), files.end());

    for (const auto& file : files) {
        ++result.xmlFilesScanned;
        bool ok = false;
        const std::string xml = DecodeXmlFile(file, ok);
        if (!ok) {
            continue;
        }
        ++result.xmlFilesRead;
        // Most equipment XML contains no shield at all; avoid parsing those files in detail.
        if (!ContainsNoCase(xml, "<Shield") || !ContainsNoCase(xml, attachSlot)) {
            continue;
        }
        for (const ShieldXmlEntry& entry : ParseShieldXml(xml)) {
            ++result.shieldTemplates;
            const bool matches =
                std::any_of(entry.attachSlots.begin(), entry.attachSlots.end(),
                            [&](const std::string& slot) { return EqualsNoCase(slot, attachSlot); });
            if (!matches) {
                continue;
            }
            ++result.matchingTemplates;
            result.names.push_back(entry.name);
        }
    }

    std::sort(result.names.begin(), result.names.end(), [](const std::string& a, const std::string& b) {
        const std::string la = LowerAscii(a);
        const std::string lb = LowerAscii(b);
        return la == lb ? a < b : la < lb;
    });
    result.names.erase(std::unique(result.names.begin(), result.names.end(),
                                   [](const std::string& a, const std::string& b) { return EqualsNoCase(a, b); }),
                       result.names.end());
    return result;
}
