# Pester 5 tests over every PowerShell script and module in the repository.
#
# audit #669 TD-173: ten scripts were named by no test at all, and most of
# them run only in a workflow someone dispatches by hand (the heavy VST
# measurement, the Diagnose-* and Save-*Snapshot tools). A typo in one, or a
# function renamed in a module they import, surfaced on the day the diagnosis
# was needed. These cases run nothing: they parse each file, check that the
# modules it imports from its own folder exist, and check that every
# Verb-Noun command it calls is defined somewhere.

BeforeDiscovery {
    $root = (Resolve-Path (Join-Path $PSScriptRoot '..' '..' '..')).Path
    $listed = @(& git -C $root ls-files -- '*.ps1' '*.psm1' 2>$null)
    if ($LASTEXITCODE -ne 0 -or $listed.Count -eq 0) {
        $listed = @(Get-ChildItem -LiteralPath (Join-Path $root '.github') -Recurse -File -Include '*.ps1', '*.psm1' |
            ForEach-Object { [System.IO.Path]::GetRelativePath($root, $_.FullName) })
    }
    # Each case carries the whole list: the run phase must not ask git again.
    # When the whole folder runs (as CI does), a second listing in the run
    # phase came back empty and every function a script defines read as
    # undefined; this file alone passed. Other test files stub git.
    $all = @($listed | ForEach-Object { $_ -replace '\\', '/' })
    $script:ScriptCases = @($all | ForEach-Object { @{ Relative = $_; Root = $root; Files = $all } })
}

BeforeAll {
    $script:Root = (Resolve-Path (Join-Path $PSScriptRoot '..' '..' '..')).Path
    function Get-ScriptAst {
        param([string]$Path)
        $tokens = $null
        $errors = $null
        $ast = [System.Management.Automation.Language.Parser]::ParseFile($Path, [ref]$tokens, [ref]$errors)
        return [pscustomobject]@{ Ast = $ast; Errors = @($errors) }
    }
    # Every function any script or module of the repository defines. A script
    # may call a function of a module it imports or of a file it dot-sources;
    # which one is not resolved here, only that the name exists.
    $script:DefinedFunctions = $null
    function Get-DefinedFunctions {
        param([string]$Root, [string[]]$Files)
        if ($null -ne $script:DefinedFunctions) { return $script:DefinedFunctions }
        $names = [System.Collections.Generic.HashSet[string]]::new([System.StringComparer]::OrdinalIgnoreCase)
        foreach ($relative in $Files) {
            $parsed = Get-ScriptAst (Join-Path $Root $relative)
            foreach ($definition in $parsed.Ast.FindAll({ param($node) $node -is [System.Management.Automation.Language.FunctionDefinitionAst] }, $true)) {
                [void]$names.Add(($definition.Name -replace '^(?:script|global):', ''))
            }
        }
        $script:DefinedFunctions = $names
        return $names
    }
}

Describe "every PowerShell script and module" {
    It "<Relative> parses" -ForEach $script:ScriptCases {
        $parsed = Get-ScriptAst (Join-Path $Root $Relative)
        ($parsed.Errors | ForEach-Object { "line $($_.Extent.StartLineNumber): $($_.Message)" }) -join "`n" | Should -BeNullOrEmpty
    }

    It "<Relative> imports only modules that exist beside it" -ForEach $script:ScriptCases {
        $path = Join-Path $Root $Relative
        $text = Get-Content -LiteralPath $path -Raw
        $missing = @(
            [regex]::Matches($text, 'Import-Module\s+\(Join-Path\s+\$PSScriptRoot\s+["'']([^"'']+\.psm1)["'']\)') |
                ForEach-Object { $_.Groups[1].Value } |
                Where-Object { -not (Test-Path -LiteralPath (Join-Path (Split-Path -Parent $path) $_)) }
        )
        $missing -join ', ' | Should -BeNullOrEmpty
    }

    It "<Relative> calls only Verb-Noun commands that are defined" -ForEach $script:ScriptCases {
        $parsed = Get-ScriptAst (Join-Path $Root $Relative)
        $defined = Get-DefinedFunctions -Root $Root -Files $Files
        # An empty set would report every script's own functions as undefined.
        $defined.Count | Should -BeGreaterThan 0
        $unknown = @(
            $parsed.Ast.FindAll({ param($node) $node -is [System.Management.Automation.Language.CommandAst] }, $true) |
                ForEach-Object { $_.GetCommandName() } |
                Where-Object { $_ -and $_ -match '^[A-Z][a-z]+-[A-Za-z0-9]+$' } |
                Sort-Object -Unique |
                Where-Object {
                    -not $defined.Contains($_) -and
                        -not (Get-Command -Name $_ -ErrorAction SilentlyContinue)
                }
        )
        $unknown -join ', ' | Should -BeNullOrEmpty
    }
}
