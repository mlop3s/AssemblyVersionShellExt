// Test and dump tool for ClrMetadataReader.
//   ClrMetadataReaderTests.exe                     run the built-in tests (exit code = failures)
//   ClrMetadataReaderTests.exe --dump <dir> [-r]   print "<path>\t<version|-> for every *.dll"

#include "../src/ClrMetadataReader.h"

#include <windows.h>
#include <propsys.h>
#include <propvarutil.h>
#include <shobjidl.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using AssemblyVersionShellExt::TryReadAssemblyVersion;

namespace
{
    int g_failures = 0;

    void Check(bool condition, const wchar_t* name, const std::wstring& detail = L"")
    {
        std::wprintf(L"%s  %s %s\n", condition ? L"PASS" : L"FAIL", name, detail.c_str());
        if (!condition) ++g_failures;
    }

    std::wstring WindowsDir()
    {
        wchar_t buffer[MAX_PATH];
        ::GetWindowsDirectoryW(buffer, MAX_PATH);
        return buffer;
    }

    std::wstring Version(const fs::path& path)
    {
        std::wstring v;
        return TryReadAssemblyVersion(path.c_str(), v) ? v : L"-";
    }

    int RunTests()
    {
        const fs::path windows = WindowsDir();
        const fs::path mscorlib = windows / L"Microsoft.NET" / L"Framework64" / L"v4.0.30319" / L"mscorlib.dll";
        const fs::path mscorlib32 = windows / L"Microsoft.NET" / L"Framework" / L"v4.0.30319" / L"mscorlib.dll";
        const fs::path systemDll = windows / L"Microsoft.NET" / L"Framework64" / L"v4.0.30319" / L"System.dll";
        const fs::path kernel32 = windows / L"System32" / L"kernel32.dll";

        Check(Version(mscorlib) == L"4.0.0.0", L"mscorlib (PE32+ host dir) = 4.0.0.0", Version(mscorlib));
        Check(Version(mscorlib32) == L"4.0.0.0", L"mscorlib (PE32) = 4.0.0.0", Version(mscorlib32));
        Check(Version(systemDll) == L"4.0.0.0", L"System.dll = 4.0.0.0", Version(systemDll));
        Check(Version(kernel32) == L"-", L"native kernel32.dll has no assembly version", Version(kernel32));
        Check(Version(L"C:\\does\\not\\exist.dll") == L"-", L"missing file");
        Check(Version(L"") == L"-", L"empty path");
        std::wstring unused;
        Check(!TryReadAssemblyVersion(nullptr, unused), L"null path");

        // Truncated copies of a managed DLL must fail cleanly at every cut, never crash.
        std::ifstream in(systemDll, std::ios::binary);
        std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const fs::path temp = fs::temp_directory_path() / L"AssemblyVersionShellExt_truncated.dll";
        bool allCleanFailures = !bytes.empty();
        size_t step = 1;
        for (size_t cut = 0; cut < bytes.size() && cut < 64 * 1024; cut += step)
        {
            {
                std::ofstream out(temp, std::ios::binary | std::ios::trunc);
                out.write(bytes.data(), static_cast<std::streamsize>(cut));
            }
            std::wstring v;
            if (TryReadAssemblyVersion(temp.c_str(), v) && v != L"4.0.0.0")
            {
                allCleanFailures = false;
            }
            step = cut < 1024 ? 1 : 61;
        }
        fs::remove(temp);
        Check(allCleanFailures, L"truncated copies never yield a wrong version");

        // A text file renamed to .dll.
        const fs::path text = fs::temp_directory_path() / L"AssemblyVersionShellExt_text.dll";
        {
            std::ofstream out(text, std::ios::binary | std::ios::trunc);
            out << "MZ this is not a PE file";
        }
        Check(Version(text) == L"-", L"text file named .dll");
        fs::remove(text);

        std::wprintf(L"\n%d failure(s)\n", g_failures);
        return g_failures;
    }

    int Dump(const fs::path& dir, bool recurse)
    {
        std::error_code ec;
        auto print = [](const fs::path& p) {
            std::wprintf(L"%s\t%s\n", p.c_str(), Version(p).c_str());
        };
        auto isDll = [](const fs::directory_entry& e) {
            std::error_code ec2;
            return e.is_regular_file(ec2) && _wcsicmp(e.path().extension().c_str(), L".dll") == 0;
        };
        const auto options = fs::directory_options::skip_permission_denied;
        if (recurse)
        {
            for (fs::recursive_directory_iterator it(dir, options, ec), end; it != end; it.increment(ec))
            {
                if (isDll(*it)) print(it->path());
            }
        }
        else
        {
            for (fs::directory_iterator it(dir, options, ec), end; it != end; it.increment(ec))
            {
                if (isDll(*it)) print(it->path());
            }
        }
        return 0;
    }
}

// Loads the handler DLL directly (no registration needed), initializes it on `file` and prints
// every property it returns - proves that the wrapped shell32 properties still come through.
static int ProbeHandler(const wchar_t* handlerDll, const wchar_t* file)
{
    using GetClassObjectFn = HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, void**);
    // {AC2AC8B6-BCA6-4744-88A3-C5CE01F6E9F9}
    constexpr CLSID clsid = { 0xac2ac8b6, 0xbca6, 0x4744, { 0x88, 0xa3, 0xc5, 0xce, 0x01, 0xf6, 0xe9, 0xf9 } };

    ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    HMODULE module = ::LoadLibraryW(handlerDll);
    if (module == nullptr) { std::wprintf(L"LoadLibrary failed %lu\n", ::GetLastError()); return 1; }
    auto getClassObject = reinterpret_cast<GetClassObjectFn>(::GetProcAddress(module, "DllGetClassObject"));
    IClassFactory* factory = nullptr;
    IInitializeWithFile* init = nullptr;
    IPropertyStore* store = nullptr;
    HRESULT hr = getClassObject(clsid, IID_PPV_ARGS(&factory));
    if (SUCCEEDED(hr)) hr = factory->CreateInstance(nullptr, IID_PPV_ARGS(&init));
    if (SUCCEEDED(hr)) hr = init->Initialize(file, STGM_READ);
    if (SUCCEEDED(hr)) hr = init->QueryInterface(IID_PPV_ARGS(&store));
    DWORD count = 0;
    if (SUCCEEDED(hr)) hr = store->GetCount(&count);
    std::wprintf(L"hr=0x%08lX count=%lu\n", static_cast<unsigned long>(hr), count);
    for (DWORD i = 0; SUCCEEDED(hr) && i < count; ++i)
    {
        PROPERTYKEY key{};
        PROPVARIANT value;
        ::PropVariantInit(&value);
        store->GetAt(i, &key);
        store->GetValue(key, &value);
        PWSTR name = nullptr;
        wchar_t text[512] = L"";
        ::PropVariantToString(value, text, ARRAYSIZE(text));
        wchar_t guid[64];
        ::StringFromGUID2(key.fmtid, guid, ARRAYSIZE(guid));
        const bool named = SUCCEEDED(::PSGetNameFromPropertyKey(key, &name));
        std::wprintf(L"  %-45s = %s\n", named ? name : (std::wstring(guid) + L"/" + std::to_wstring(key.pid)).c_str(), text);
        ::CoTaskMemFree(name);
        ::PropVariantClear(&value);
    }
    if (store) store->Release();
    if (init) init->Release();
    if (factory) factory->Release();
    return FAILED(hr) ? 1 : 0;
}

int wmain(int argc, wchar_t** argv)
{
    if (argc >= 4 && std::wstring(argv[1]) == L"--handler")
    {
        return ProbeHandler(argv[2], argv[3]);
    }

    // Unicode-safe console output for paths.
    ::SetConsoleOutputCP(CP_UTF8);
    std::setvbuf(stdout, nullptr, _IOFBF, 1 << 16);
    _wsetlocale(LC_ALL, L".UTF8");

    if (argc >= 3 && std::wstring(argv[1]) == L"--dump")
    {
        return Dump(argv[2], argc >= 4 && std::wstring(argv[3]) == L"-r");
    }
    return RunTests();
}
