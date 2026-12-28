<#
.SYNOPSIS
    Builds eqapo-xt.exe, the program inside the Claude plug-in, into the
    plug-in folder.

.DESCRIPTION
    claude.ai copies the plug-in folder out of the repository and runs no build,
    so this one program is committed. Run this script after a change to
    ConfigCheck\PluginLauncher and commit what it writes:

      ConfigCheck\claude-plugin\programs\eqapo-xt.exe
      ConfigCheck\PluginLauncher\built-from.txt

    The second file has the hash of the sources the program was built from. A
    Pester test compares it with the sources, so a change cannot be left
    unbuilt. The program links the C++ runtime statically: it has to start on a
    computer that has neither the equalizer nor the redistributable.
#>
[CmdletBinding()]
param(
    [string] $WorkspaceRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).ProviderPath,
    # Only prints the hash of the sources as they are.
    [switch] $HashOnly
)
$ErrorActionPreference = "Stop"

$sources = @("ConfigCheck\PluginLauncher\PluginLauncher.cpp", "ConfigCheck\PluginLauncher\PluginLauncher.rc",
    "platform\windows\Win32Resource.h")

function Get-SourceHash {
    # Over the text with LF line ends, so that a checkout's line ends do not count.
    $text = foreach ($source in $sources) {
        (Get-Content -LiteralPath (Join-Path $WorkspaceRoot $source) -Raw) -replace "`r`n", "`n"
    }
    $bytes = [System.Text.Encoding]::UTF8.GetBytes(($text -join "`n"))
    [Convert]::ToHexString([System.Security.Cryptography.SHA256]::HashData($bytes)).ToLowerInvariant()
}

if ($HashOnly) { return Get-SourceHash }

. (Join-Path $PSScriptRoot "Import-VsDevEnvironment.ps1")
Import-VsDevEnvironment "x64"
$program = Join-Path $WorkspaceRoot "ConfigCheck\claude-plugin\programs\eqapo-xt.exe"
$objects = Join-Path ([System.IO.Path]::GetTempPath()) "eqapo-xt-launcher-$PID"
New-Item -ItemType Directory -Force -Path $objects, (Split-Path $program -Parent) | Out-Null
Push-Location $WorkspaceRoot
try {
    rc.exe /nologo "/fo$objects\PluginLauncher.res" $sources[1]
    if ($LASTEXITCODE -ne 0) { throw "rc.exe failed with exit code $LASTEXITCODE" }
    cl.exe /nologo /std:c++20 /utf-8 /permissive- /W4 /WX /O1 /MT /EHsc /guard:cf /Brepro /DUNICODE /D_UNICODE /I. `
        "/Fo$objects\" $sources[0] "$objects\PluginLauncher.res" /link /Brepro /SUBSYSTEM:CONSOLE /GUARD:CF /CETCOMPAT `
        "/OUT:$program" advapi32.lib shlwapi.lib
    if ($LASTEXITCODE -ne 0) { throw "cl.exe failed with exit code $LASTEXITCODE" }
}
finally {
    Pop-Location
    Remove-Item -LiteralPath $objects -Recurse -Force -ErrorAction SilentlyContinue
}
Set-Content -LiteralPath (Join-Path $WorkspaceRoot "ConfigCheck\PluginLauncher\built-from.txt") -Value (Get-SourceHash) -Encoding ascii
Write-Host "Built $program ($((Get-Item $program).Length) bytes)"
