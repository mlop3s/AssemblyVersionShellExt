#include "Registration.h"

#include "Guids.h"
#include "Module.h"

#include <propsys.h>
#include <shlobj.h>

#include <string>
#include <vector>

namespace AssemblyVersionShellExt
{
    namespace
    {
        constexpr wchar_t HandlerKey[] = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\PropertySystem\\PropertyHandlers\\.dll";
        constexpr wchar_t AssocKey[] = L"SOFTWARE\\Classes\\SystemFileAssociations\\.dll";
        constexpr wchar_t FullDetailsValue[] = L"FullDetails";
        constexpr wchar_t FullDetailsBackupValue[] = L"FullDetailsBackup";
        constexpr wchar_t InsertAfterProperty[] = L"System.Software.ProductVersion";
        constexpr wchar_t PropDescFileName[] = L"AssemblyVersion.propdesc";
        constexpr wchar_t PropListPrefix[] = L"prop:";

        std::wstring ClsidKey() { return std::wstring(L"SOFTWARE\\Classes\\CLSID\\") + CLSID_AssemblyVersionPropertyHandlerString; }

        bool ReadString(const wchar_t* subKey, const wchar_t* valueName, std::wstring& value)
        {
            DWORD size = 0;
            if (::RegGetValueW(HKEY_LOCAL_MACHINE, subKey, valueName, RRF_RT_REG_SZ, nullptr, nullptr, &size) != ERROR_SUCCESS)
            {
                return false;
            }
            std::vector<wchar_t> buffer(size / sizeof(wchar_t) + 1);
            if (::RegGetValueW(HKEY_LOCAL_MACHINE, subKey, valueName, RRF_RT_REG_SZ, nullptr, buffer.data(), &size) != ERROR_SUCCESS)
            {
                return false;
            }
            value = buffer.data();
            return true;
        }

        HRESULT WriteString(const wchar_t* subKey, const wchar_t* valueName, const std::wstring& value)
        {
            const DWORD bytes = static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t));
            return HRESULT_FROM_WIN32(::RegSetKeyValueW(HKEY_LOCAL_MACHINE, subKey, valueName, REG_SZ, value.c_str(), bytes));
        }

        HRESULT WriteDword(const wchar_t* subKey, const wchar_t* valueName, DWORD value)
        {
            return HRESULT_FROM_WIN32(::RegSetKeyValueW(HKEY_LOCAL_MACHINE, subKey, valueName, REG_DWORD, &value, sizeof(value)));
        }

        std::wstring ModuleDirectory()
        {
            std::vector<wchar_t> path(MAX_PATH);
            while (true)
            {
                const DWORD length = ::GetModuleFileNameW(g_module, path.data(), static_cast<DWORD>(path.size()));
                if (length == 0) return {};
                if (length < path.size()) break;
                path.resize(path.size() * 2);
            }
            std::wstring result = path.data();
            return result.substr(0, result.find_last_of(L'\\'));
        }

        // "prop:A;B;C" <-> {"A","B","C"}
        std::vector<std::wstring> SplitPropList(const std::wstring& list)
        {
            std::vector<std::wstring> tokens;
            size_t start = list.compare(0, 5, PropListPrefix) == 0 ? 5 : 0;
            while (start <= list.size())
            {
                const size_t end = list.find(L';', start);
                const std::wstring token = list.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
                if (!token.empty()) tokens.push_back(token);
                if (end == std::wstring::npos) break;
                start = end + 1;
            }
            return tokens;
        }

        std::wstring JoinPropList(const std::vector<std::wstring>& tokens)
        {
            std::wstring list = PropListPrefix;
            for (size_t i = 0; i < tokens.size(); ++i)
            {
                if (i > 0) list += L';';
                list += tokens[i];
            }
            return list;
        }

        bool IsOurToken(const std::wstring& token)
        {
            const wchar_t* name = token.c_str();
            if (*name == L'*') ++name;
            return ::_wcsicmp(name, PKEY_AssemblyVersionName) == 0;
        }

        HRESULT AddToFullDetails()
        {
            std::wstring current;
            if (!ReadString(AssocKey, FullDetailsValue, current)) return S_FALSE; // no list to extend
            std::vector<std::wstring> tokens = SplitPropList(current);
            for (const std::wstring& token : tokens)
            {
                if (IsOurToken(token)) return S_OK; // already registered
            }

            HRESULT hr = WriteString(ProductKey, FullDetailsBackupValue, current);
            if (FAILED(hr)) return hr;

            auto position = tokens.end();
            for (auto it = tokens.begin(); it != tokens.end(); ++it)
            {
                if (::_wcsicmp(it->c_str(), InsertAfterProperty) == 0)
                {
                    position = it + 1;
                    break;
                }
            }
            tokens.insert(position, PKEY_AssemblyVersionName);
            return WriteString(AssocKey, FullDetailsValue, JoinPropList(tokens));
        }

        HRESULT RemoveFromFullDetails()
        {
            std::wstring current;
            if (!ReadString(AssocKey, FullDetailsValue, current)) return S_FALSE;
            std::vector<std::wstring> tokens = SplitPropList(current);
            std::vector<std::wstring> kept;
            for (const std::wstring& token : tokens)
            {
                if (!IsOurToken(token)) kept.push_back(token);
            }
            if (kept.size() == tokens.size()) return S_OK;
            return WriteString(AssocKey, FullDetailsValue, JoinPropList(kept));
        }

        HRESULT ChainHandler()
        {
            std::wstring current;
            const bool hasCurrent = ReadString(HandlerKey, nullptr, current);
            if (hasCurrent && ::_wcsicmp(current.c_str(), CLSID_AssemblyVersionPropertyHandlerString) == 0)
            {
                return S_OK; // already chained, keep the saved inner handler
            }
            HRESULT hr = WriteString(ProductKey, ChainedHandlerValue, hasCurrent ? current : CLSID_DefaultDllPropertyHandlerString);
            if (FAILED(hr)) return hr;
            return WriteString(HandlerKey, nullptr, CLSID_AssemblyVersionPropertyHandlerString);
        }

        HRESULT UnchainHandler()
        {
            std::wstring current;
            if (!ReadString(HandlerKey, nullptr, current) ||
                ::_wcsicmp(current.c_str(), CLSID_AssemblyVersionPropertyHandlerString) != 0)
            {
                return S_OK; // someone else owns the slot now; leave it alone
            }
            std::wstring previous;
            if (!ReadString(ProductKey, ChainedHandlerValue, previous)) previous = CLSID_DefaultDllPropertyHandlerString;
            return WriteString(HandlerKey, nullptr, previous);
        }

        class ComScope
        {
        public:
            ComScope() noexcept : m_hr(::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) {}
            ~ComScope()
            {
                if (SUCCEEDED(m_hr)) ::CoUninitialize();
            }

        private:
            HRESULT m_hr;
        };
    }

    HRESULT Register() noexcept
    {
        try
        {
            ComScope com;
            const std::wstring directory = ModuleDirectory();
            if (directory.empty()) return HRESULT_FROM_WIN32(::GetLastError());

            const std::wstring clsidKey = ClsidKey();
            const std::wstring inprocKey = clsidKey + L"\\InprocServer32";
            HRESULT hr = WriteString(clsidKey.c_str(), nullptr, L"AssemblyVersionShellExt Property Handler");
            if (SUCCEEDED(hr)) hr = WriteDword(clsidKey.c_str(), L"DisableProcessIsolation", 1);
            if (SUCCEEDED(hr)) hr = WriteString(inprocKey.c_str(), nullptr, directory + L"\\AssemblyVersionShellExt.dll");
            if (SUCCEEDED(hr)) hr = WriteString(inprocKey.c_str(), L"ThreadingModel", L"Both");
            if (SUCCEEDED(hr)) hr = ::PSRegisterPropertySchema((directory + L"\\" + PropDescFileName).c_str());
            if (SUCCEEDED(hr)) hr = ChainHandler();
            if (SUCCEEDED(hr)) hr = AddToFullDetails();
            if (SUCCEEDED(hr))
            {
                ::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
                hr = S_OK;
            }
            return hr;
        }
        catch (...)
        {
            return E_UNEXPECTED;
        }
    }

    HRESULT Unregister() noexcept
    {
        try
        {
            ComScope com;
            HRESULT result = S_OK;
            auto keep = [&result](HRESULT hr) {
                if (FAILED(hr) && SUCCEEDED(result)) result = hr;
            };

            keep(UnchainHandler());
            keep(RemoveFromFullDetails());

            const std::wstring directory = ModuleDirectory();
            if (!directory.empty())
            {
                const HRESULT hr = ::PSUnregisterPropertySchema((directory + L"\\" + PropDescFileName).c_str());
                if (hr != HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)) keep(hr);
            }

            const LSTATUS clsidStatus = ::RegDeleteTreeW(HKEY_LOCAL_MACHINE, ClsidKey().c_str());
            if (clsidStatus != ERROR_FILE_NOT_FOUND) keep(HRESULT_FROM_WIN32(clsidStatus));
            if (SUCCEEDED(result))
            {
                const LSTATUS productStatus = ::RegDeleteTreeW(HKEY_LOCAL_MACHINE, ProductKey);
                if (productStatus != ERROR_FILE_NOT_FOUND) keep(HRESULT_FROM_WIN32(productStatus));
            }

            ::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
            return result;
        }
        catch (...)
        {
            return E_UNEXPECTED;
        }
    }
}
