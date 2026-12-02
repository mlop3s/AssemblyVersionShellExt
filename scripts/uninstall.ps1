<#
.SYNOPSIS
    Developer uninstall: unregisters the handler (restores the previous .dll property handler and
    the FullDetails list), restarts Explorer so the DLL is unloaded, then deletes the files.
#>
#Requires -RunAsAdministrator
param(
    [string]$Target = (Join-Path $env:ProgramFiles 'AssemblyVersionShellExt')
)
$ErrorActionPreference = 'Stop'

$dll = Join-Path $Target 'AssemblyVersionShellExt.dll'
if (-not (Test-Path $dll)) { Write-Host "Nothing installed in $Target."; return }

$p = Start-Process regsvr32.exe -ArgumentList '/u', '/s', "`"$dll`"" -Wait -PassThru
if ($p.ExitCode -ne 0) { throw "regsvr32 /u failed with exit code $($p.ExitCode)" }

Stop-Process -Name explorer -Force
Start-Sleep -Seconds 2 # let Explorer release the DLL
Remove-Item $Target -Recurse -Force
Write-Host "Uninstalled from $Target. Explorer restarted."
