# Shared qmake fragment for the Qt apps (Editor, DeviceSelector). The SIMD
# flag selection and its misconfiguration gate used to be pasted into each
# .pro, so every change had to be made once per app.
# QMAKE_LIBDIR stays in each .pro: the Editor links the dependency lib
# directories directly while the satellite apps link the MSBuild output tree.
# (audit #146 TD012)
# The C++ standard mode is set once here for both Qt applications.
CONFIG += c++20

# A connection to a lambda has to name a context object (docs/CodeRules.md,
# section 7). Without this Qt accepts the form that runs the lambda after the
# object it captured is gone.
DEFINES += QT_NO_CONTEXTLESS_CONNECT

# The switches the MSBuild products get from their .vcxproj and
# Directory.Build.props: control-flow guard, the SDL checks, and warnings as
# errors. The Qt applications compiled the same engine sources without any of
# them, although DeviceSelector runs elevated and the Editor runs the elevated
# install hooks (TECH_DEBT_AUDIT TD-24, audit #467).
#
# Qt's and the dependencies' headers are compiled as external with their
# warnings off, as Directory.Build.props does for the MSBuild projects, so /WX
# and /sdl judge only the code this repository owns. Without it /sdl stops on
# Qt's own headers: qguiapplication.h and qapplication.h reference
# compressEvent, which Qt marks deprecated (C4996).
win32 {
QMAKE_CXXFLAGS += /guard:cf /sdl /WX
QMAKE_CFLAGS += /guard:cf /sdl /WX
QMAKE_LFLAGS += /guard:cf
EAPO_EXTERNAL_INCLUDES = $$[QT_INSTALL_HEADERS] $$LIBSNDFILE_INCLUDE $$FFTW_INCLUDE $$MUPARSERX_INCLUDE $$VELOPACK_INCLUDE $$VST3_SDK $$HIGHWAY_INCLUDE
for(dir, EAPO_EXTERNAL_INCLUDES) {
	QMAKE_CXXFLAGS += /external:I $$shell_quote($$shell_path($$dir))
}
QMAKE_CXXFLAGS += /external:W0

contains(QT_ARCH, arm64) {
	# ARM64 builds take NEON without an /arch switch.
} else:!isEmpty(EAPO_SIMD_FLAGS) {
	QMAKE_CXXFLAGS += $$EAPO_SIMD_FLAGS
} else:equals(EAPO_SIMD_BASELINE, 1) {
	# SSE2 baseline: the MSVC x64 default, no /arch switch.
} else {
	# A non-ARM64 build that passes no SIMD selection used to fall back to /arch:AVX2
	# while still labelling the binary with whatever EAPO_UPDATE_CHANNEL it was given.
	# That silently mislabels a misconfigured local build as AVX2. Fail loudly instead;
	# the documented local + CI command passes EAPO_SIMD_FLAGS and EAPO_UPDATE_CHANNEL
	# (e.g. EAPO_SIMD_FLAGS=/arch:AVX2 EAPO_UPDATE_CHANNEL=x64-avx2).
	error("EAPO_SIMD_FLAGS must be set for x64 builds (e.g. EAPO_SIMD_FLAGS=/arch:AVX2), or pass EAPO_SIMD_BASELINE=1 for the SSE2 baseline. Also set EAPO_UPDATE_CHANNEL to the matching channel (e.g. x64-avx2). See .github/simd-variants.psd1 for the variant/channel map.")
}
}
