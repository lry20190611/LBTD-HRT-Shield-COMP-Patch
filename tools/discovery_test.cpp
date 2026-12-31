#include <cstdio>
#include <string_view>
#include <vector>

#include "ShieldXml.h"

namespace {

int Fail(const char* message)
{
    std::fprintf(stderr, "%s\n", message);
    return 1;
}

int SelfTest()
{
    constexpr std::string_view xml = R"XML(
<Equipment>
  <!-- <Shield name="Commented Out"><RenderObject3D attachSlot="shield_light"/></Shield> -->
  <Shield name="Plain Shield">
    <RenderObject3D model="a.khm" attachSlot="shield_light"/>
  </Shield>
  <Shield name="Second &amp; Shield">
    <RenderObject3D model="b.khm" attachSlot="other"/>
    <RenderObject3D model="c.khm" attachSlot="shield_light"/>
  </Shield>
  <Shield name="No Light"><RenderObject3D model="d.khm" attachSlot="shield_glass"/></Shield>
</Equipment>
)XML";
    const auto entries = ParseShieldXml(xml);
    if (entries.size() != 3) return Fail("self-test: wrong Shield count");
    if (entries[0].name != "Plain Shield" || entries[0].attachSlots.size() != 1 ||
        entries[0].attachSlots[0] != "shield_light") {
        return Fail("self-test: self-closing RenderObject3D failed");
    }
    if (entries[1].name != "Second & Shield" || entries[1].attachSlots.size() != 2 ||
        entries[1].attachSlots[1] != "shield_light") {
        return Fail("self-test: entity decoding or multi-model shield failed");
    }
    if (entries[2].attachSlots.size() != 1 || entries[2].attachSlots[0] != "shield_glass") {
        return Fail("self-test: unrelated attach slot was not collected correctly");
    }
    std::puts("self-test: ok");
    return 0;
}

} // namespace

int wmain(int argc, wchar_t** argv)
{
    if (argc >= 2 && std::wstring_view(argv[1]) == L"--selftest") {
        return SelfTest();
    }
    if (argc < 2) {
        std::fprintf(stderr, "usage: discovery_test <equipment-dir> [...] | --selftest\n");
        return 2;
    }
    std::vector<std::filesystem::path> roots;
    for (int i = 1; i < argc; ++i) {
        roots.emplace_back(argv[i]);
    }
    const ShieldXmlDiscovery result = DiscoverShieldLightShields(roots, "shield_light");
    std::printf("files scanned=%zu read=%zu shield templates=%zu matching=%zu unique names=%zu\n",
                result.xmlFilesScanned, result.xmlFilesRead, result.shieldTemplates, result.matchingTemplates,
                result.names.size());
    for (const std::string& name : result.names) {
        std::printf("  %s\n", name.c_str());
    }
    return 0;
}
