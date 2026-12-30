#include "proxy/iat_hook.h"

#include <cctype>
#include <cstdint>
#include <cstring>

namespace fo4_spatial {

namespace {

bool EqualsIgnoreCaseAscii(const char* a, const char* b) noexcept {
    if (a == nullptr || b == nullptr) {
        return false;
    }
    while (*a != '\0' && *b != '\0') {
        if (std::tolower(static_cast<unsigned char>(*a)) !=
            std::tolower(static_cast<unsigned char>(*b))) {
            return false;
        }
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

} // namespace

bool PatchModuleIat(
    HMODULE targetModule,
    const char* importedDllName,
    const char* importedFuncName,
    void* replacementFunc,
    void** outOriginalFunc) noexcept {
    if (targetModule == nullptr || importedDllName == nullptr ||
        importedFuncName == nullptr || replacementFunc == nullptr) {
        return false;
    }

    auto* base = reinterpret_cast<uint8_t*>(targetModule);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return false;
    }

    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) {
        return false;
    }

    const IMAGE_DATA_DIRECTORY& importDir =
        nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (importDir.VirtualAddress == 0u || importDir.Size == 0u) {
        return false;
    }

    const auto* desc = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + importDir.VirtualAddress);
    for (; desc->Name != 0u; ++desc) {
        const char* dllName = reinterpret_cast<const char*>(base + desc->Name);
        if (!EqualsIgnoreCaseAscii(dllName, importedDllName)) {
            continue;
        }

        const DWORD origThunkRva = (desc->OriginalFirstThunk != 0u)
            ? desc->OriginalFirstThunk
            : desc->FirstThunk;
        if (origThunkRva == 0u || desc->FirstThunk == 0u) {
            continue;
        }

        const auto* intThunk = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + origThunkRva);
        auto* iatThunk = reinterpret_cast<IMAGE_THUNK_DATA*>(base + desc->FirstThunk);

        for (; intThunk->u1.AddressOfData != 0u; ++intThunk, ++iatThunk) {
            if (IMAGE_SNAP_BY_ORDINAL(intThunk->u1.Ordinal)) {
                continue;
            }
            const auto* importByName = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(
                base + intThunk->u1.AddressOfData);
            if (std::strcmp(reinterpret_cast<const char*>(importByName->Name), importedFuncName) != 0) {
                continue;
            }

            DWORD oldProtect = 0;
            if (!VirtualProtect(&iatThunk->u1.Function, sizeof(ULONG_PTR), PAGE_READWRITE, &oldProtect)) {
                return false;
            }

            if (outOriginalFunc != nullptr) {
                *outOriginalFunc = reinterpret_cast<void*>(iatThunk->u1.Function);
            }
            iatThunk->u1.Function = reinterpret_cast<ULONG_PTR>(replacementFunc);

            DWORD dummy = 0;
            VirtualProtect(&iatThunk->u1.Function, sizeof(ULONG_PTR), oldProtect, &dummy);
            return true;
        }
    }

    return false;
}

} // namespace fo4_spatial
