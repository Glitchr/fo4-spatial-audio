#pragma once

#include <windows.h>

namespace fo4_spatial {

// Pure in-memory PE Import Address Table (IAT) patcher.
// Performs zero LoadLibrary, zero COM, and zero heap allocations — safe in DllMain.
// Returns true if the target import slot was located and patched.
bool PatchModuleIat(
    HMODULE targetModule,
    const char* importedDllName,
    const char* importedFuncName,
    void* replacementFunc,
    void** outOriginalFunc) noexcept;

} // namespace fo4_spatial
