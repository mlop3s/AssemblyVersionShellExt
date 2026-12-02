#pragma once

#include <windows.h>
#include <propsys.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <string>

namespace AssemblyVersionShellExt
{
    // Property handler for .dll that wraps the previously registered handler (by default the
    // shell32 version-resource handler) and adds AssemblyVersionShellExt.AssemblyVersion.
    class PropertyHandler final : public IPropertyStore, public IPropertyStoreCapabilities, public IInitializeWithFile
    {
    public:
        static HRESULT CreateInstance(REFIID riid, void** ppv) noexcept;

        // IUnknown
        IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
        IFACEMETHODIMP_(ULONG) AddRef() override;
        IFACEMETHODIMP_(ULONG) Release() override;

        // IInitializeWithFile
        IFACEMETHODIMP Initialize(LPCWSTR filePath, DWORD mode) override;

        // IPropertyStore
        IFACEMETHODIMP GetCount(DWORD* count) override;
        IFACEMETHODIMP GetAt(DWORD index, PROPERTYKEY* key) override;
        IFACEMETHODIMP GetValue(REFPROPERTYKEY key, PROPVARIANT* value) override;
        IFACEMETHODIMP SetValue(REFPROPERTYKEY key, REFPROPVARIANT value) override;
        IFACEMETHODIMP Commit() override;

        // IPropertyStoreCapabilities
        IFACEMETHODIMP IsPropertyWritable(REFPROPERTYKEY key) override;

    private:
        PropertyHandler() noexcept;
        ~PropertyHandler();

        HRESULT InitializeInner(LPCWSTR filePath, DWORD mode) noexcept;
        DWORD InnerCount() noexcept;

        LONG m_refCount = 1;
        bool m_initialized = false;
        bool m_hasVersion = false;
        std::wstring m_version;
        Microsoft::WRL::ComPtr<IPropertyStore> m_inner;
        Microsoft::WRL::ComPtr<IPropertyStoreCapabilities> m_innerCapabilities;
    };
}
