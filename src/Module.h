#pragma once

#include <windows.h>

namespace AssemblyVersionShellExt
{
    extern HMODULE g_module;

    void ModuleAddRef() noexcept;
    void ModuleRelease() noexcept;
    bool ModuleCanUnload() noexcept;
}
