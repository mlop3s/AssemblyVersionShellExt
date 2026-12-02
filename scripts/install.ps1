<#
.SYNOPSIS
    Developer install without the MSI: copies the Release build to Program Files, registers it
    and restarts Explorer. Must run elevated. End users should use the MSI instead.
#>
#Requires -RunAsAdministrator
param(
    [string]$Source = (Join-Path $PSScriptRoot '..\bin\x64\Release'),
    [string]$Target = (Join-Path $env:ProgramFiles 'AssemblyVersionShellExt')
)
$ErrorActionPreference = 'Stop'

$dll = Join-Path $Target 'AssemblyVersionShellExt.dll'
if (Test-Path $dll) {
    & "$PSScriptRoot\uninstall.ps1" -Target $Target
}

New-Item -ItemType Directory -Force $Target | Out-Null
Copy-Item (Join-Path $Source 'AssemblyVersionShellExt.dll'), (Join-Path $Source 'AssemblyVersion.propdesc') $Target -Force

$p = Start-Process regsvr32.exe -ArgumentList '/s', "`"$dll`"" -Wait -PassThru
if ($p.ExitCode -ne 0) { throw "regsvr32 failed with exit code $($p.ExitCode)" }

Stop-Process -Name explorer -Force
Write-Host "Installed to $Target. Explorer restarted."
