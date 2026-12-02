#pragma once

#include <string>

namespace AssemblyVersionShellExt
{
    // Reads the AssemblyVersion (Assembly metadata table, ECMA-335 II.22.2) of a managed PE file
    // without loading it. Only a few small positioned reads are issued, so the call stays cheap on
    // network paths (UNC and mapped drives). Returns false for native images, netmodules, missing
    // or malformed files; never throws.
    bool TryReadAssemblyVersion(const wchar_t* path, std::wstring& version) noexcept;
}
