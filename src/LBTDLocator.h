#pragma once

#include <windows.h>
#include <cstdint>

struct LBTDLocateResult {
    void* address = nullptr;
    uint32_t rva = 0;
    const char* method = nullptr;

    explicit operator bool() const { return address != nullptr; }
};

// Locates Light Blind - Tactical Dazzle's Lights_Show function inside the loaded dk2_lightblind.dll.
// The search uses section contents and PDATA function boundaries, never a hard-coded RVA or absolute address.
LBTDLocateResult LocateLBTDLightsShow(HMODULE module);
