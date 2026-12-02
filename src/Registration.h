#pragma once

#include <windows.h>

namespace AssemblyVersionShellExt
{
    // DllRegisterServer: registers the COM class and property schema, chains in front of the
    // current .dll property handler and adds our property to the .dll FullDetails list.
    HRESULT Register() noexcept;

    // DllUnregisterServer: restores the previous handler and FullDetails list, removes the rest.
    HRESULT Unregister() noexcept;
}
