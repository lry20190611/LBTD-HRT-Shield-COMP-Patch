#include "LBTDLocator.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <vector>

// dk2_lightblind is loaded with its own PE headers at runtime. The mod has no exported light API, so this file
// recognizes Lights_Show from its implementation instead of from a fixed address:
//   1. Find the unique 0.6180339887 double used by the inlined Lights_Show flicker phase.
//   2. Find the scalar-double instruction in .text that references that constant.
//   3. Resolve the containing function through the PE exception directory (.pdata), following chained unwind
//      fragments back to the real function start.
// If a future Light Blind build changes that computation, two known prologue signatures are tried as a fallback.
// A failed lookup leaves the patch disabled; it never falls back to an unverified address.

namespace {

struct PeImage {
    const uint8_t* base = nullptr;
    const IMAGE_NT_HEADERS64* nt = nullptr;
    const IMAGE_SECTION_HEADER* sections = nullptr;
    uint16_t sectionCount = 0;
    uint32_t imageSize = 0;
};

struct SectionView {
    const uint8_t* data = nullptr;
    size_t size = 0;
    uint32_t rva = 0;
};

struct RuntimeFunction {
    uint32_t begin;
    uint32_t end;
    uint32_t unwind;
};

struct ByteSignature {
    std::vector<int16_t> bytes; // -1 is a wildcard
};

bool IsInsideImage(const PeImage& pe, uint64_t rva, uint64_t size)
{
    return rva <= pe.imageSize && size <= pe.imageSize - rva;
}

bool SectionNameIs(const IMAGE_SECTION_HEADER& section, const char* name)
{
    char actual[9] = {};
    std::memcpy(actual, section.Name, 8);
    return std::strcmp(actual, name) == 0;
}

bool ParsePe(HMODULE module, PeImage& pe)
{
    if (!module) {
        return false;
    }
    pe.base = reinterpret_cast<const uint8_t*>(module);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(pe.base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0 ||
        dos->e_lfanew > 0x10000000) {
        return false;
    }
    pe.nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(pe.base + dos->e_lfanew);
    if (pe.nt->Signature != IMAGE_NT_SIGNATURE ||
        pe.nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
        return false;
    }
    pe.sectionCount = pe.nt->FileHeader.NumberOfSections;
    if (pe.sectionCount == 0 || pe.sectionCount > 256) {
        return false;
    }
    const uint8_t* first = reinterpret_cast<const uint8_t*>(&pe.nt->OptionalHeader) +
                           pe.nt->FileHeader.SizeOfOptionalHeader;
    pe.sections = reinterpret_cast<const IMAGE_SECTION_HEADER*>(first);
    pe.imageSize = pe.nt->OptionalHeader.SizeOfImage;
    return pe.imageSize > 0;
}

const IMAGE_SECTION_HEADER* FindSection(const PeImage& pe, std::string_view name)
{
    for (uint16_t i = 0; i < pe.sectionCount; ++i) {
        char actual[9] = {};
        std::memcpy(actual, pe.sections[i].Name, 8);
        if (std::string_view(actual) == name) {
            return &pe.sections[i];
        }
    }
    return nullptr;
}

bool ViewSection(const PeImage& pe, const IMAGE_SECTION_HEADER& section, SectionView& out)
{
    uint32_t size = section.Misc.VirtualSize;
    if (size == 0) {
        size = section.SizeOfRawData;
    }
    if (!IsInsideImage(pe, section.VirtualAddress, size)) {
        return false;
    }
    out.data = pe.base + section.VirtualAddress;
    out.size = size;
    out.rva = section.VirtualAddress;
    return true;
}

uint64_t BitsOfDouble(double value)
{
    uint64_t bits = 0;
    static_assert(sizeof(bits) == sizeof(value), "unexpected double size");
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

// All 64-bit absolute constants used by Lights.cpp are read with a RIP-relative scalar-double instruction. The
// phase expression is the only one built from the golden-ratio value 0.6180339887.
std::vector<uint32_t> FindConstantRvas(const PeImage& pe, uint64_t bits)
{
    std::vector<uint32_t> result;
    for (const char* name : {".rdata", ".data"}) {
        const IMAGE_SECTION_HEADER* section = FindSection(pe, name);
        SectionView view;
        if (!section || !ViewSection(pe, *section, view) || view.size < sizeof(bits)) {
            continue;
        }
        for (size_t i = 0; i + sizeof(bits) <= view.size; i += sizeof(bits)) {
            uint64_t value = 0;
            std::memcpy(&value, view.data + i, sizeof(value));
            if (value == bits) {
                result.push_back(view.rva + static_cast<uint32_t>(i));
            }
        }
    }
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

bool ReferencesConstant(const PeImage& pe, const uint8_t* textEnd,
                        const std::vector<uint32_t>& constantRvas, uint32_t instructionRva)
{
    const uint8_t* p = pe.base + instructionRva;
    if (p + 2 > textEnd || *p != 0xF2) {
        return false;
    }
    const uint8_t* q = p + 1;
    if (q < textEnd && (*q & 0xF0) == 0x40) { // optional REX prefix
        ++q;
    }
    if (q + 7 > textEnd || q[0] != 0x0F) {
        return false;
    }
    // MOVSD/ADDSD/MULSD/SUBSD/DIVSD with a 64-bit memory operand. The phase constant appears in a MULSD.
    const uint8_t op = q[1];
    if (op != 0x10 && op != 0x58 && op != 0x59 && op != 0x5C && op != 0x5E) {
        return false;
    }
    if ((q[2] & 0xC7) != 0x05) { // ModRM: RIP-relative, no base/index register
        return false;
    }
    int32_t displacement = 0;
    std::memcpy(&displacement, q + 3, sizeof(displacement));
    const uint64_t nextRva = static_cast<uint64_t>((q + 7) - pe.base);
    const int64_t target = static_cast<int64_t>(nextRva) + displacement;
    return std::find(constantRvas.begin(), constantRvas.end(), static_cast<uint32_t>(target)) != constantRvas.end();
}

std::vector<uint32_t> FindConstantXrefs(const PeImage& pe, const std::vector<uint32_t>& constantRvas)
{
    std::vector<uint32_t> result;
    const IMAGE_SECTION_HEADER* section = FindSection(pe, ".text");
    SectionView text;
    if (!section || !ViewSection(pe, *section, text) || text.size < 16) {
        return result;
    }
    const uint8_t* begin = text.data;
    const uint8_t* end = text.data + text.size;
    for (const uint8_t* p = begin; p + 16 <= end; ++p) {
        if (*p != 0xF2) {
            continue;
        }
        const uint32_t rva = static_cast<uint32_t>(p - pe.base);
        if (ReferencesConstant(pe, end, constantRvas, rva)) {
            result.push_back(rva);
        }
    }
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

uint32_t UnwindFlags(const PeImage& pe, uint32_t unwindRva)
{
    if (!IsInsideImage(pe, unwindRva, 1)) {
        return 0;
    }
    const uint8_t first = pe.base[unwindRva];
    return (first >> 3) & 0x1F;
}

bool GetRuntimeFunctions(const PeImage& pe, const RuntimeFunction*& data, size_t& count)
{
    data = nullptr;
    count = 0;
    const IMAGE_DATA_DIRECTORY& directory =
        pe.nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    if (pe.nt->OptionalHeader.NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_EXCEPTION || directory.VirtualAddress == 0 ||
        directory.Size < sizeof(RuntimeFunction) || !IsInsideImage(pe, directory.VirtualAddress, directory.Size)) {
        return false;
    }
    data = reinterpret_cast<const RuntimeFunction*>(pe.base + directory.VirtualAddress);
    count = directory.Size / sizeof(RuntimeFunction);
    return count > 0;
}

uint32_t FunctionStartForRva(const PeImage& pe, const RuntimeFunction* functions, size_t functionCount,
                             uint32_t rva)
{
    const RuntimeFunction* current = nullptr;
    for (size_t i = 0; i < functionCount; ++i) {
        if (functions[i].begin <= rva && rva < functions[i].end) {
            current = &functions[i];
            break;
        }
    }
    // MSVC can split a function into chained unwind fragments. Walk from the fragment containing the instruction
    // back to the primary fragment, whose BeginAddress is the callable function entry.
    for (int depth = 0; current && depth < 16; ++depth) {
        const uint32_t flags = UnwindFlags(pe, current->unwind);
        if ((flags & 0x4) == 0) { // UNW_FLAG_CHAININFO
            return current->begin;
        }
        const RuntimeFunction* previous = nullptr;
        for (size_t i = 0; i < functionCount; ++i) {
            if (functions[i].end == current->begin) {
                previous = &functions[i];
                break;
            }
        }
        if (!previous || previous == current) {
            break;
        }
        current = previous;
    }
    return 0;
}

bool IsPrimaryFunctionStart(const PeImage& pe, const RuntimeFunction* functions, size_t functionCount,
                            uint32_t rva)
{
    for (size_t i = 0; i < functionCount; ++i) {
        if (functions[i].begin == rva && (UnwindFlags(pe, functions[i].unwind) & 0x4) == 0) {
            return true;
        }
    }
    return false;
}

bool ParseHexSignature(const char* text, ByteSignature& out)
{
    out.bytes.clear();
    const char* p = text;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
            ++p;
        }
        if (!*p) {
            break;
        }
        if (p[0] == '?' && p[1] == '?') {
            out.bytes.push_back(-1);
            p += 2;
            continue;
        }
        auto hex = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            return -1;
        };
        const int hi = hex(p[0]);
        const int lo = hex(p[1]);
        if (hi < 0 || lo < 0) {
            return false;
        }
        out.bytes.push_back(static_cast<int16_t>((hi << 4) | lo));
        p += 2;
    }
    return !out.bytes.empty();
}

uint32_t FindSignatureStart(const PeImage& pe, const RuntimeFunction* functions, size_t functionCount,
                            const char* signature)
{
    const IMAGE_SECTION_HEADER* section = FindSection(pe, ".text");
    SectionView text;
    ByteSignature parsed;
    if (!section || !ViewSection(pe, *section, text) || !ParseHexSignature(signature, parsed) ||
        parsed.bytes.size() > text.size) {
        return 0;
    }
    const size_t count = parsed.bytes.size();
    for (size_t i = 0; i + count <= text.size; ++i) {
        bool matches = true;
        for (size_t j = 0; j < count; ++j) {
            if (parsed.bytes[j] >= 0 && text.data[i + j] != static_cast<uint8_t>(parsed.bytes[j])) {
                matches = false;
                break;
            }
        }
        if (!matches) {
            continue;
        }
        const uint32_t rva = text.rva + static_cast<uint32_t>(i);
        if (IsPrimaryFunctionStart(pe, functions, functionCount, rva)) {
            return rva;
        }
    }
    return 0;
}

} // namespace

LBTDLocateResult LocateLBTDLightsShow(HMODULE module)
{
    LBTDLocateResult result;
    PeImage pe;
    const RuntimeFunction* functions = nullptr;
    size_t functionCount = 0;
    if (!ParsePe(module, pe) || !GetRuntimeFunctions(pe, functions, functionCount)) {
        return result;
    }

    const std::vector<uint32_t> constants = FindConstantRvas(pe, BitsOfDouble(0.6180339887));
    if (!constants.empty()) {
        for (uint32_t xref : FindConstantXrefs(pe, constants)) {
            const uint32_t functionRva = FunctionStartForRva(pe, functions, functionCount, xref);
            if (functionRva != 0) {
                result.address = const_cast<uint8_t*>(pe.base + functionRva);
                result.rva = functionRva;
                result.method = "phase constant xref + pdata";
                return result;
            }
        }
    }

    // Fallbacks for builds whose compiler materialises the phase constant differently. Both signatures include
    // only the Lights_Show prologue; wildcards cover link-time RIP-relative fields and frame relocation values that
    // differ between game/compiler builds. The candidate must also be a primary PDATA function entry.
    static const char* const kFallbackSignatures[] = {
        "4C 8B DC 53 56 57 48 81 EC 10 01 00 00 48 8B 05 ?? ?? ?? ?? 48 33 C4 "
        "48 89 84 24 B8 00 00 00 48 8B 05 ?? ?? ?? ?? 49 8B D9 48 89 4C 24 30 "
        "49 8B F0 48 8B FA 48 83 38 00 0F 85 ?? ?? ?? ??",
        "4C 8B DC 53 55 57 48 81 EC 20 01 00 00 48 8B 05 ?? ?? ?? ?? 48 33 C4 "
        "48 89 84 24 A8 00 00 00 48 8B 05 ?? ?? ?? ?? 49 8B F9 48 89 4C 24 30 "
        "49 8B E8 48 8B DA 48 83 38 00 0F 85 ?? ?? ?? ??",
    };
    for (const char* signature : kFallbackSignatures) {
        const uint32_t functionRva = FindSignatureStart(pe, functions, functionCount, signature);
        if (functionRva != 0) {
            result.address = const_cast<uint8_t*>(pe.base + functionRva);
            result.rva = functionRva;
            result.method = "known prologue signature";
            return result;
        }
    }
    return result;
}
