<#
.SYNOPSIS
    Compares the native reader (ClrMetadataReaderTests.exe --dump) against
    [System.Reflection.AssemblyName]::GetAssemblyName for every *.dll under the given folders.
    Works for local folders, UNC paths and mapped drives. Exit code = number of mismatches.
.EXAMPLE
    .\compare.ps1 -Path C:\Windows\Microsoft.NET\Framework64, "C:\Program Files\dotnet" -Recurse
.EXAMPLE
    .\compare.ps1 -Path \\server\share\bin
#>
param(
    [Parameter(Mandatory)][string[]]$Path,
    [switch]$Recurse,
    [string]$Exe = (Join-Path $PSScriptRoot '..\bin\x64\Release\ClrMetadataReaderTests.exe')
)

$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8

$total = 0; $managed = 0; $mismatches = 0
foreach ($dir in $Path) {
    $exeArgs = @('--dump', $dir)
    if ($Recurse) { $exeArgs += '-r' }
    $sw = [Diagnostics.Stopwatch]::StartNew()
    $lines = & $Exe @exeArgs
    if ($LASTEXITCODE -ne 0) { throw "reader crashed or failed on $dir (exit $LASTEXITCODE)" }
    $nativeMs = $sw.ElapsedMilliseconds

    foreach ($line in $lines) {
        $file, $native = $line -split "`t", 2
        $expected = '-'
        try { $expected = [System.Reflection.AssemblyName]::GetAssemblyName($file).Version.ToString() } catch { }
        $total++
        if ($expected -ne '-') { $managed++ }
        if ($native -ne $expected) {
            $mismatches++
            Write-Host "MISMATCH $file  reader=$native  reflection=$expected"
        }
    }
    Write-Host ("{0}: {1} dll(s) read in {2} ms" -f $dir, $lines.Count, $nativeMs)
}
Write-Host "total=$total managed=$managed mismatches=$mismatches"
exit $mismatches
