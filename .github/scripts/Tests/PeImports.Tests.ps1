Describe "PE import reader" {
    BeforeAll {
        Import-Module (Join-Path $PSScriptRoot "..\PeImports.psm1") -Force
        $system = Join-Path $env:WINDIR "System32"
    }

    It "reads the import table of a system binary" {
        $imports = Get-PeImportedDll -Path (Join-Path $system "msvcp140.dll")
        ($imports | Where-Object { $_ -ieq "KERNEL32.dll" }) | Should -Not -BeNullOrEmpty
    }

    It "finds the runtime that the C++ library itself imports" {
        # msvcp140.dll is linked with the dynamic compiler runtime, so it is a
        # binary on every runner that does import the Visual C++ runtime.
        $runtime = Get-VcRuntimeImport -Path (Join-Path $system "msvcp140.dll")
        ($runtime | Where-Object { $_ -ieq "VCRUNTIME140.dll" }) | Should -Not -BeNullOrEmpty
    }

    It "tells the Visual C++ runtime from system DLLs" {
        foreach ($name in @("MSVCP140.dll", "msvcp140_atomic_wait.dll", "VCRUNTIME140.dll", "VCRUNTIME140_1.dll",
                "concrt140.dll", "vcomp140.dll", "ucrtbase.dll", "api-ms-win-crt-heap-l1-1-0.dll")) {
            Test-VcRuntimeDll -Name $name | Should -BeTrue -Because $name
        }
        foreach ($name in @("KERNEL32.dll", "ole32.dll", "AVRT.dll", "WINMM.dll", "api-ms-win-core-synch-l1-2-0.dll")) {
            Test-VcRuntimeDll -Name $name | Should -BeFalse -Because $name
        }
    }

    It "refuses a file that is not a PE image" {
        $file = Join-Path $TestDrive "not-a-dll.dll"
        Set-Content -Path $file -Value "plain text"
        { Get-PeImportedDll -Path $file } | Should -Throw
    }
}
