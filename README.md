# AssemblyVersionShellExt

A Windows Explorer extension that shows the **.NET AssemblyVersion** of managed DLLs, next to the
File version and Product version Explorer already shows.

The AssemblyVersion is the version in the assembly manifest, the one that matters for assembly
binding and binding redirects. It often differs from the File version
(for example `mscorlib.dll`: File version `4.8.10001.0`, AssemblyVersion `4.0.0.0`), and Windows
has no built-in way to show it.

It shows up in two places:

- **Details view column** "Assembly version": right-click a column header > More... > tick
  "Assembly version".
- **Properties > Details** tab, right below Product version.

Native DLLs simply show no value. Local folders, UNC paths (`\\server\share\...`) and mapped
network drives are supported.

## Install

Download `AssemblyVersionShellExt-<version>-x64.msi` from the
[Releases](../../releases) page and run it (needs administrator rights, since this is a per-machine
install). Open a new Explorer window afterwards; if the column does not show up, sign out and back in.

Uninstall through *Settings > Apps*. Windows may ask to close Explorer, because Explorer keeps the
DLL loaded.

Silent install for software distribution: `msiexec /i AssemblyVersionShellExt-<version>-x64.msi /qn`.

## How it works

- Windows allows only **one property handler per file extension**, and `.dll` already has one:
  the shell32 version-resource handler `{66742402-F9B9-11D1-A202-0000F81FEDEE}` that supplies
  File version, Product version, Copyright and so on. This extension **wraps** that handler:
  it creates the original handler, passes every request through to it, and adds a single
  property, `AssemblyVersionShellExt.AssemblyVersion`. Registration saves the previous handler's
  CLSID and uninstall puts it back.
- The version is read **natively** from the ECMA-335 metadata (PE header > CLR header > metadata
  root > `#~` tables stream > `Assembly` table row). No CLR is loaded into Explorer, and no
  assembly is loaded or executed.
- Only a handful of small positioned reads (a few KB in total) are issued per file, whatever the
  DLL size, so network shares stay fast. Files that are in use are opened with full sharing.
- Malformed, truncated or native files return no value; they never crash Explorer.

Registry footprint (all under `HKLM`):

| Key | Change |
|---|---|
| `SOFTWARE\Classes\CLSID\{AC2AC8B6-BCA6-4744-88A3-C5CE01F6E9F9}` | COM registration of the handler |
| `SOFTWARE\Microsoft\Windows\CurrentVersion\PropertySystem\PropertyHandlers\.dll` | points to this handler |
| `SOFTWARE\Classes\SystemFileAssociations\.dll` `FullDetails` | property added after `System.Software.ProductVersion` |
| `SOFTWARE\AssemblyVersionShellExt` | `ChainedHandler` (previous handler), `FullDetailsBackup` |

The property schema `AssemblyVersion.propdesc` is registered with `PSRegisterPropertySchema`.

## Limitations

- x64 Explorer only. The file dialogs of 32-bit applications use the 32-bit registry view and
  do not show the column.
- `.dll` only (not `.exe`).
- A Windows feature update can reset the `.dll` property handler entry. Re-run the installer
  (repair) if the column disappears.

## Build

Requirements: Visual Studio 2022 or later with the C++ desktop workload (toolset v143,
Windows SDK 10.0.26100), .NET SDK 8 or later (for the WiX installer).

```powershell
msbuild AssemblyVersionShellExt.sln /p:Configuration=Release /p:Platform=x64 /p:Version=1.0.0
.\bin\x64\Release\ClrMetadataReaderTests.exe                    # unit tests
.\scripts\compare.ps1 -Path C:\Windows\Microsoft.NET -Recurse    # compare with System.Reflection
dotnet build installer -c Release -p:Version=1.0.0               # MSI -> installer\bin\Release
```

Developer install without the MSI (elevated PowerShell): `.\scripts\install.ps1`, and
`.\scripts\uninstall.ps1` to remove it.

### Test tool

`ClrMetadataReaderTests.exe` has three modes:

| Command | Purpose |
|---|---|
| `ClrMetadataReaderTests.exe` | built-in tests, exit code = number of failures |
| `ClrMetadataReaderTests.exe --dump <dir> [-r]` | prints `path<TAB>version` for every DLL (used by `compare.ps1`) |
| `ClrMetadataReaderTests.exe --handler <AssemblyVersionShellExt.dll> <file>` | loads the handler in-process without registering it and lists every property it returns |

`compare.ps1` checks the native reader against `System.Reflection.AssemblyName.GetAssemblyName`.
It works on UNC paths too.

## CI / release

- `.github/workflows/build.yml` runs on every push to `main` and on pull requests: it builds,
  runs the unit tests, the reflection comparison and an in-process handler smoke test, builds
  the MSI and uploads it as an artifact.
- `.github/workflows/release.yml` runs when a tag `vMAJOR.MINOR.PATCH` is pushed: it runs the
  same build with that version and publishes the MSI as a GitHub release.

```powershell
git tag v1.0.0
git push origin v1.0.0
```

### Verifying a download

Each release carries the MSI, a `.sha256` file and the hash in the release notes, plus a GitHub
build provenance attestation (Sigstore-signed, links the MSI to the commit and workflow run that
built it):

```powershell
(Get-FileHash .\AssemblyVersionShellExt-<version>-x64.msi -Algorithm SHA256).Hash   # compare with the release notes
gh attestation verify .\AssemblyVersionShellExt-<version>-x64.msi --owner mlop3s
```

The MSI is not Authenticode-signed, so SmartScreen will warn on download.

## License

[MIT](LICENSE)
