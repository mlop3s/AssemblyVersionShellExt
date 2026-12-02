#include "Guids.h"
#include "Module.h"
#include "PropertyHandler.h"
#include "Registration.h"

#include <shlwapi.h>

#include <new>

namespace AssemblyVersionShellExt
{
    HMODULE g_module = nullptr;

    namespace
    {
        LONG g_moduleRefCount = 0;

        class ClassFactory final : public IClassFactory
        {
        public:
            ClassFactory() noexcept { ModuleAddRef(); }

            IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override
            {
                static const QITAB qit[] = { QITABENT(ClassFactory, IClassFactory), { nullptr, 0 } };
                return ::QISearch(this, qit, riid, ppv);
            }

            IFACEMETHODIMP_(ULONG) AddRef() override { return static_cast<ULONG>(::InterlockedIncrement(&m_refCount)); }

            IFACEMETHODIMP_(ULONG) Release() override
            {
                const LONG count = ::InterlockedDecrement(&m_refCount);
                if (count == 0) delete this;
                return static_cast<ULONG>(count);
            }

            IFACEMETHODIMP CreateInstance(IUnknown* outer, REFIID riid, void** ppv) override
            {
                if (ppv == nullptr) return E_POINTER;
                *ppv = nullptr;
                if (outer != nullptr) return CLASS_E_NOAGGREGATION;
                return PropertyHandler::CreateInstance(riid, ppv);
            }

            IFACEMETHODIMP LockServer(BOOL lock) override
            {
                if (lock) ModuleAddRef();
                else ModuleRelease();
                return S_OK;
            }

        private:
            ~ClassFactory() { ModuleRelease(); }

            LONG m_refCount = 1;
        };
    }

    void ModuleAddRef() noexcept { ::InterlockedIncrement(&g_moduleRefCount); }

    void ModuleRelease() noexcept { ::InterlockedDecrement(&g_moduleRefCount); }

    bool ModuleCanUnload() noexcept { return g_moduleRefCount == 0; }
}

using namespace AssemblyVersionShellExt;

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID /*reserved*/)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        g_module = module;
        ::DisableThreadLibraryCalls(module);
    }
    return TRUE;
}

_Check_return_ STDAPI DllGetClassObject(_In_ REFCLSID clsid, _In_ REFIID riid, _Outptr_ LPVOID* ppv)
{
    if (ppv == nullptr) return E_POINTER;
    *ppv = nullptr;
    if (!::IsEqualCLSID(clsid, CLSID_AssemblyVersionPropertyHandler)) return CLASS_E_CLASSNOTAVAILABLE;

    ClassFactory* factory = new (std::nothrow) ClassFactory();
    if (factory == nullptr) return E_OUTOFMEMORY;
    const HRESULT hr = factory->QueryInterface(riid, ppv);
    factory->Release();
    return hr;
}

__control_entrypoint(DllExport) STDAPI DllCanUnloadNow()
{
    return ModuleCanUnload() ? S_OK : S_FALSE;
}

STDAPI DllRegisterServer()
{
    return Register();
}

STDAPI DllUnregisterServer()
{
    return Unregister();
}
