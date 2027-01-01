# The Windows ARM64 build broke when platform/Prefetch.h included <immintrin.h>
# for every Windows target (full-matrix run 46891047955, 2026-12-02). MSVC's
# x86 intrinsic headers are an #error on ARM64, and a pull request builds the
# AVX2 variant only, so nothing reported it until the full matrix ran. This
# suite runs on pull requests and reports the same mistake there.

BeforeAll {
    $script:RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path

    # Writes the 1-based number of every line that includes an x86 intrinsic
    # header with no enclosing preprocessor condition that names an
    # architecture. The check is syntactic: it asks whether the include was
    # placed under an architecture condition at all, not whether that
    # condition is the right one. The compilers of the full matrix decide that.
    function Find-UnguardedX86IntrinsicInclude {
        param([string[]] $Lines)

        $header = '^\s*#\s*include\s*[<"](?:[a-z]mm|imm|x86)intrin\.h[>"]'
        $conditional = '^\s*#\s*(?<directive>ifdef|ifndef|if|elif|else|endif)\b(?<rest>.*)$'
        $architecture = '\b(_M_ARM64|_M_ARM64EC|_M_X64|_M_IX86|_M_AMD64|__aarch64__|__x86_64__|__i386__|HWY_ARCH_X86)\b'

        # One entry per open #if: whether that #if, or an #elif of it, names an
        # architecture. Its #else branch is under the same condition, negated.
        $stack = [System.Collections.Generic.List[bool]]::new()
        $found = [System.Collections.Generic.List[int]]::new()
        for ($index = 0; $index -lt $Lines.Count; $index++) {
            $line = $Lines[$index]
            $match = [regex]::Match($line, $conditional)
            if ($match.Success) {
                $directive = $match.Groups['directive'].Value
                $names = [regex]::IsMatch($match.Groups['rest'].Value, $architecture)
                if ($directive -in 'if', 'ifdef', 'ifndef') {
                    $stack.Add($names)
                } elseif ($directive -eq 'elif' -and $stack.Count -gt 0) {
                    $stack[$stack.Count - 1] = ($stack[$stack.Count - 1] -or $names)
                } elseif ($directive -eq 'endif' -and $stack.Count -gt 0) {
                    $stack.RemoveAt($stack.Count - 1)
                }
                continue
            }
            if ([regex]::IsMatch($line, $header) -and -not $stack.Contains($true)) {
                $found.Add($index + 1)
            }
        }
        $found
    }
}

Describe 'x86 intrinsic headers' {
    It 'reports an include that only a platform condition encloses' {
        $lines = @(
            '#ifdef _WIN32',
            '#include <immintrin.h>',
            '#endif'
        )
        $found = @(Find-UnguardedX86IntrinsicInclude -Lines $lines)
        $found.Count | Should -Be 1
        $found[0] | Should -Be 2
    }

    It 'accepts an include under a nested condition that names the architecture' {
        $lines = @(
            '#ifdef _MSC_VER',
            '#if !defined(_M_ARM64)',
            '#include <immintrin.h>',
            '#else',
            '#include <intrin.h>',
            '#endif',
            '#endif'
        )
        @(Find-UnguardedX86IntrinsicInclude -Lines $lines).Count | Should -Be 0
    }

    It 'accepts the #else branch of an architecture condition and nothing after its #endif' {
        $lines = @(
            '#if defined(_M_ARM64)',
            '#include <intrin.h>',
            '#else',
            '#include <xmmintrin.h>',
            '#endif',
            '#include <emmintrin.h>'
        )
        $found = @(Find-UnguardedX86IntrinsicInclude -Lines $lines)
        $found.Count | Should -Be 1
        $found[0] | Should -Be 6
    }

    It 'has none without an architecture condition in the tracked sources' {
        $files = @(& git -C $script:RepoRoot -c core.quotepath=off ls-files -- '*.h' '*.hpp' '*.c' '*.cpp')
        $LASTEXITCODE | Should -Be 0
        # A listing that came back empty would let the suite pass without looking.
        $files.Count | Should -BeGreaterThan 100

        # Vendored third-party sources are compiled as-is (see the EEL2 note in
        # Common.vcxproj). dr_flac.h guards its SSE includes with its own
        # DRFLAC_SUPPORT_SSE*/DRFLAC_NO_SSE* defines rather than an architecture
        # macro, and the ARM64 build passes DRFLAC_NO_SSE2/SSE41 through
        # Common.vcxproj, so the lint's syntactic check cannot judge them.
        $vendored = 'filters/liveprog/eel2/'

        $offenses = [System.Collections.Generic.List[string]]::new()
        foreach ($relative in $files) {
            if ($relative.StartsWith($vendored)) { continue }
            $path = Join-Path $script:RepoRoot $relative
            if (-not [System.IO.File]::ReadAllText($path).Contains('intrin.h')) {
                continue
            }
            $lines = [System.IO.File]::ReadAllLines($path)
            foreach ($number in @(Find-UnguardedX86IntrinsicInclude -Lines $lines)) {
                $offenses.Add("${relative}:$number`: $($lines[$number - 1].Trim())")
            }
        }

        if ($offenses.Count -ne 0) {
            throw "x86 intrinsic headers included with no architecture condition (an #error on Windows ARM64):`n$($offenses -join "`n")"
        }
    }
}
