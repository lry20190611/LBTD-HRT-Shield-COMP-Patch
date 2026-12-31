#include "../src/LBTDLocator.h"

#include <cstdio>
#include <windows.h>

int wmain(int argc, wchar_t** argv)
{
    if (argc < 2) {
        fwprintf(stderr, L"usage: locate_test <dk2_lightblind.dll>\n");
        return 2;
    }
    HMODULE module = LoadLibraryW(argv[1]);
    if (!module) {
        fwprintf(stderr, L"LoadLibrary failed: %lu\n", GetLastError());
        return 3;
    }
    const LBTDLocateResult result = LocateLBTDLightsShow(module);
    if (result) {
        wprintf(L"found: address=%p rva=0x%X method=%hs\n", result.address, result.rva, result.method);
    } else {
        wprintf(L"not found\n");
    }
    FreeLibrary(module);
    return result ? 0 : 1;
}
