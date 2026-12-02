#include "PropertyHandler.h"

#include "ClrMetadataReader.h"
#include "Guids.h"
#include "Module.h"

#include <propvarutil.h>
#include <shlwapi.h>

#include <new>

using Microsoft::WRL::ComPtr;

namespace AssemblyVersionShellExt
{
    namespace
    {
        // CLSID of the handler we chain to, as saved by DllRegisterServer. Never our own CLSID.
        CLSID ReadChainedHandlerClsid() noexcept
        {
            wchar_t text[64] = {};
            DWORD size = sizeof(text);
            CLSID clsid{};
            if (::RegGetValueW(HKEY_LOCAL_MACHINE, ProductKey, ChainedHandlerValue, RRF_RT_REG_SZ, nullptr, text, &size) ==
                    ERROR_SUCCESS &&
                SUCCEEDED(::CLSIDFromString(text, &clsid)) && !::IsEqualCLSID(clsid, CLSID_AssemblyVersionPropertyHandler))
            {
                return clsid;
            }
            ::CLSIDFromString(CLSID_DefaultDllPropertyHandlerString, &clsid);
            return clsid;
        }

        const CLSID& ChainedHandlerClsid() noexcept
        {
            static const CLSID clsid = ReadChainedHandlerClsid(); // thread-safe magic static
            return clsid;
        }
    }

    HRESULT PropertyHandler::CreateInstance(REFIID riid, void** ppv) noexcept
    {
        *ppv = nullptr;
        PropertyHandler* handler = new (std::nothrow) PropertyHandler();
        if (handler == nullptr) return E_OUTOFMEMORY;
        const HRESULT hr = handler->QueryInterface(riid, ppv);
        handler->Release();
        return hr;
    }

    PropertyHandler::PropertyHandler() noexcept { ModuleAddRef(); }

    PropertyHandler::~PropertyHandler() { ModuleRelease(); }

    IFACEMETHODIMP PropertyHandler::QueryInterface(REFIID riid, void** ppv)
    {
        static const QITAB qit[] = {
            QITABENT(PropertyHandler, IPropertyStore),
            QITABENT(PropertyHandler, IPropertyStoreCapabilities),
            QITABENT(PropertyHandler, IInitializeWithFile),
            { nullptr, 0 },
        };
        return ::QISearch(this, qit, riid, ppv);
    }

    IFACEMETHODIMP_(ULONG) PropertyHandler::AddRef() { return static_cast<ULONG>(::InterlockedIncrement(&m_refCount)); }

    IFACEMETHODIMP_(ULONG) PropertyHandler::Release()
    {
        const LONG count = ::InterlockedDecrement(&m_refCount);
        if (count == 0) delete this;
        return static_cast<ULONG>(count);
    }

    HRESULT PropertyHandler::InitializeInner(LPCWSTR filePath, DWORD mode) noexcept
    {
        ComPtr<IUnknown> unknown;
        HRESULT hr = ::CoCreateInstance(ChainedHandlerClsid(), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&unknown));
        if (FAILED(hr)) return hr;

        ComPtr<IInitializeWithFile> withFile;
        ComPtr<IInitializeWithStream> withStream;
        if (SUCCEEDED(unknown.As(&withFile)))
        {
            hr = withFile->Initialize(filePath, mode);
        }
        else if (SUCCEEDED(unknown.As(&withStream)))
        {
            ComPtr<IStream> stream;
            hr = ::SHCreateStreamOnFileEx(filePath, mode, FILE_ATTRIBUTE_NORMAL, FALSE, nullptr, &stream);
            if (SUCCEEDED(hr)) hr = withStream->Initialize(stream.Get(), mode);
        }
        else
        {
            hr = E_NOINTERFACE;
        }
        if (FAILED(hr)) return hr;

        hr = unknown.As(&m_inner);
        if (SUCCEEDED(hr)) unknown.As(&m_innerCapabilities); // optional
        return hr;
    }

    IFACEMETHODIMP PropertyHandler::Initialize(LPCWSTR filePath, DWORD mode)
    {
        if (filePath == nullptr) return E_INVALIDARG;
        if (m_initialized) return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);
        m_initialized = true;

        // Both sides are best-effort: a failing inner handler must not hide our value and vice versa.
        const HRESULT innerHr = InitializeInner(filePath, mode);
        m_hasVersion = TryReadAssemblyVersion(filePath, m_version);
        return (SUCCEEDED(innerHr) || m_hasVersion) ? S_OK : innerHr;
    }

    DWORD PropertyHandler::InnerCount() noexcept
    {
        DWORD count = 0;
        if (m_inner == nullptr || FAILED(m_inner->GetCount(&count))) return 0;
        return count;
    }

    IFACEMETHODIMP PropertyHandler::GetCount(DWORD* count)
    {
        if (count == nullptr) return E_POINTER;
        *count = InnerCount() + (m_hasVersion ? 1 : 0);
        return S_OK;
    }

    IFACEMETHODIMP PropertyHandler::GetAt(DWORD index, PROPERTYKEY* key)
    {
        if (key == nullptr) return E_POINTER;
        *key = {};
        const DWORD innerCount = InnerCount();
        if (index < innerCount) return m_inner->GetAt(index, key);
        if (index == innerCount && m_hasVersion)
        {
            *key = PKEY_AssemblyVersion;
            return S_OK;
        }
        return E_INVALIDARG;
    }

    IFACEMETHODIMP PropertyHandler::GetValue(REFPROPERTYKEY key, PROPVARIANT* value)
    {
        if (value == nullptr) return E_POINTER;
        ::PropVariantInit(value);
        if (IsEqualPropertyKey(key, PKEY_AssemblyVersion))
        {
            return m_hasVersion ? ::InitPropVariantFromString(m_version.c_str(), value) : S_OK;
        }
        return m_inner != nullptr ? m_inner->GetValue(key, value) : S_OK;
    }

    IFACEMETHODIMP PropertyHandler::SetValue(REFPROPERTYKEY key, REFPROPVARIANT value)
    {
        if (IsEqualPropertyKey(key, PKEY_AssemblyVersion) || m_inner == nullptr) return STG_E_ACCESSDENIED;
        return m_inner->SetValue(key, value);
    }

    IFACEMETHODIMP PropertyHandler::Commit()
    {
        return m_inner != nullptr ? m_inner->Commit() : S_OK;
    }

    IFACEMETHODIMP PropertyHandler::IsPropertyWritable(REFPROPERTYKEY key)
    {
        if (IsEqualPropertyKey(key, PKEY_AssemblyVersion) || m_innerCapabilities == nullptr) return S_FALSE;
        return m_innerCapabilities->IsPropertyWritable(key);
    }
}
