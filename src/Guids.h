#pragma once

#include <windows.h>
#include <propsys.h>

namespace AssemblyVersionShellExt
{
    // COM class of our wrapping property handler.
    // {AC2AC8B6-BCA6-4744-88A3-C5CE01F6E9F9}
    inline constexpr CLSID CLSID_AssemblyVersionPropertyHandler =
        { 0xac2ac8b6, 0xbca6, 0x4744, { 0x88, 0xa3, 0xc5, 0xce, 0x01, 0xf6, 0xe9, 0xf9 } };
    inline constexpr wchar_t CLSID_AssemblyVersionPropertyHandlerString[] = L"{AC2AC8B6-BCA6-4744-88A3-C5CE01F6E9F9}";

    // Built-in shell32 version-resource handler that .dll uses out of the box; fallback inner handler.
    inline constexpr wchar_t CLSID_DefaultDllPropertyHandlerString[] = L"{66742402-F9B9-11D1-A202-0000F81FEDEE}";

    // AssemblyVersionShellExt.AssemblyVersion - must match AssemblyVersion.propdesc.
    // formatID {4207AE6F-9D83-4AB1-8832-54945EDA0343}, propID 2
    inline constexpr PROPERTYKEY PKEY_AssemblyVersion =
        { { 0x4207ae6f, 0x9d83, 0x4ab1, { 0x88, 0x32, 0x54, 0x94, 0x5e, 0xda, 0x03, 0x43 } }, 2 };
    inline constexpr wchar_t PKEY_AssemblyVersionName[] = L"AssemblyVersionShellExt.AssemblyVersion";

    inline constexpr wchar_t ProductKey[] = L"SOFTWARE\\AssemblyVersionShellExt";
    inline constexpr wchar_t ChainedHandlerValue[] = L"ChainedHandler";
}
