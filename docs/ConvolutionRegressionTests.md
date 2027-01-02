# Convolution Regression Tests

This project now has a small framework-free regression test executable at
`Tests/HybridConvTests`.

## Covered Cases

- `HConvSingle` keeps sparse impulse response taps alive past 48000 samples.
- The same sparse response still works after the mix buffer position has wrapped.
- `ConvolutionFilter` recovers when the first process call uses a shorter frame
  count than the configured maximum. This reproduced the 1000 ms tail loss:
  before the fix, a first 128-frame call made the later 480-frame stream miss
  the impulse response tap at sample 48000.

## Local Run

After [setting up the dependencies](LocalDependencySetup.md), run these
commands from the repository root in a Visual Studio 2026 Developer PowerShell:

```powershell
msbuild Common.vcxproj /p:Configuration=Release /p:Platform=x64 /p:PlatformToolset=v145 /m
msbuild SubwooferRoutingCore\SubwooferRoutingCore.vcxproj /p:Configuration=Release /p:Platform=x64 /p:PlatformToolset=v145 /m
msbuild Tests\HybridConvTests\HybridConvTests.vcxproj /p:Configuration=Release /p:Platform=x64 /p:PlatformToolset=v145 /m
& .\Tests\HybridConvTests\x64\Release\HybridConvTests.exe
```

Expected output:

```text
HybridConvTests passed (<N> checks)
```

`<N>` is the number of assertions that passed (`Tests/TestHarness.h`). It
grows whenever a suite adds checks, so do not match it exactly.

The test project copies `libfftw3.dll` and `sndfile.dll` from the configured
dependency folders into its output directory.

## CI

GitHub Actions builds `Tests\HybridConvTests\HybridConvTests.vcxproj` for each
SIMD matrix entry. It runs the executable after the non-Qt projects finish,
but only for variants whose `RunnerCanExecute` flag is true in
`.github/simd-variants.psd1`. GitHub-hosted x64 runners do not guarantee
AVX-512 or AVX10.1 at runtime, so the `avx512` and `avx10_1` binaries are
built but not executed in CI.
