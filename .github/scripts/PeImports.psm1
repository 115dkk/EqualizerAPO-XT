# The DLLs a Windows binary imports, read from its PE headers, and which of
# them are the Visual C++ runtime. Package-Artifacts.ps1 uses it to keep the
# ASIO wrapper free of that runtime (#575): the wrapper runs inside other
# people's programs, and a program that ships an older msvcp140.dll beside
# itself has that copy loaded when the wrapper arrives.

Set-StrictMode -Version Latest

function Get-PeRvaOffset {
    param([byte[]] $Bytes, [int] $SectionTable, [int] $SectionCount, [uint32] $Rva)
    for ($index = 0; $index -lt $SectionCount; $index++) {
        $section = $SectionTable + 40 * $index
        $virtualSize = [BitConverter]::ToUInt32($Bytes, $section + 8)
        $virtualAddress = [BitConverter]::ToUInt32($Bytes, $section + 12)
        $rawSize = [BitConverter]::ToUInt32($Bytes, $section + 16)
        $rawPointer = [BitConverter]::ToUInt32($Bytes, $section + 20)
        $span = [Math]::Max($virtualSize, $rawSize)
        if ($Rva -ge $virtualAddress -and $Rva -lt $virtualAddress + $span) {
            return [int]($Rva - $virtualAddress + $rawPointer)
        }
    }
    throw "RVA 0x$($Rva.ToString('X')) lies in no section"
}

function Get-PeAsciiString {
    param([byte[]] $Bytes, [int] $Offset)
    $end = $Offset
    while ($end -lt $Bytes.Length -and $Bytes[$end] -ne 0) { $end++ }
    return [Text.Encoding]::ASCII.GetString($Bytes, $Offset, $end - $Offset)
}

# Every DLL the binary names in its import table and its delay-load table,
# each once, in table order.
function Get-PeImportedDll {
    param([Parameter(Mandatory)] [string] $Path)
    $bytes = [IO.File]::ReadAllBytes($Path)
    if ($bytes.Length -lt 64 -or $bytes[0] -ne 0x4D -or $bytes[1] -ne 0x5A) { throw "$Path is not a PE file" }
    $peHeader = [BitConverter]::ToInt32($bytes, 0x3C)
    if ([BitConverter]::ToUInt32($bytes, $peHeader) -ne 0x00004550) { throw "$Path has no PE signature" }
    $sectionCount = [BitConverter]::ToUInt16($bytes, $peHeader + 6)
    $optionalSize = [BitConverter]::ToUInt16($bytes, $peHeader + 20)
    $optional = $peHeader + 24
    $magic = [BitConverter]::ToUInt16($bytes, $optional)
    $directories = switch ($magic) {
        0x10B { $optional + 96 }
        0x20B { $optional + 112 }
        default { throw "$Path has an unknown optional header (0x$($magic.ToString('X')))" }
    }
    $sectionTable = $optional + $optionalSize
    $names = [Collections.Generic.List[string]]::new()
    # Data directory 1 is the import table (20-byte descriptors, name RVA at
    # 12); 13 is the delay-load table (32-byte descriptors, name RVA at 4).
    foreach ($table in @(@{ Index = 1; Size = 20; NameAt = 12 }, @{ Index = 13; Size = 32; NameAt = 4 })) {
        $rva = [BitConverter]::ToUInt32($bytes, $directories + 8 * $table.Index)
        if ($rva -eq 0) { continue }
        $descriptor = Get-PeRvaOffset -Bytes $bytes -SectionTable $sectionTable -SectionCount $sectionCount -Rva $rva
        while ($true) {
            $nameRva = [BitConverter]::ToUInt32($bytes, $descriptor + $table.NameAt)
            if ($nameRva -eq 0) { break }
            $nameOffset = Get-PeRvaOffset -Bytes $bytes -SectionTable $sectionTable -SectionCount $sectionCount -Rva $nameRva
            $name = Get-PeAsciiString -Bytes $bytes -Offset $nameOffset
            if (-not ($names | Where-Object { $_ -ieq $name })) { $names.Add($name) }
            $descriptor += $table.Size
        }
    }
    return $names.ToArray()
}

# True for a DLL of the Visual C++ runtime: the C++ library, the compiler
# runtime and its companions, and the Universal CRT. A binary linked with the
# static CRT (/MT) imports none of them.
function Test-VcRuntimeDll {
    param([Parameter(Mandatory)] [string] $Name)
    return $Name -match '^(?i)(msvcp\d+.*|vcruntime\d+.*|vccorlib\d+.*|concrt\d+.*|vcomp\d+.*|msvcr\d+.*|ucrtbased?)\.dll$' -or
        $Name -match '^(?i)api-ms-win-crt-'
}

function Get-VcRuntimeImport {
    param([Parameter(Mandatory)] [string] $Path)
    return @(Get-PeImportedDll -Path $Path | Where-Object { Test-VcRuntimeDll -Name $_ })
}

Export-ModuleMember -Function Get-PeImportedDll, Test-VcRuntimeDll, Get-VcRuntimeImport
