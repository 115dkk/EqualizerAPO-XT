isEmpty(EAPO_ANDROID_DEPS): EAPO_ANDROID_DEPS = $$PWD/../deps/android/arm64-v8a
isEmpty(EAPO_ANDROID_ENGINE): EAPO_ANDROID_ENGINE = $$PWD/../build-android-engine/libeapoxt_engine.so
isEmpty(EAPO_ANDROID_SESSION): EAPO_ANDROID_SESSION = $$PWD/../build-android-session/libeapoxt_session.so
EAPO_POSIX_DEPS = $$EAPO_ANDROID_DEPS
EAPO_POSIX_ENGINE = $$EAPO_ANDROID_ENGINE
include(posix.pri)

SOURCES += phone/AndroidProcessingControl.cpp
# The app updates itself from the published betas (UpdateBridge.kt).
SOURCES -= phone/AppUpdatesNone.cpp
SOURCES += phone/AndroidAppUpdates.cpp
# The window can turn here (ScreenBridge.kt).
SOURCES -= phone/PhoneScreenNone.cpp
SOURCES += phone/AndroidPhoneScreen.cpp
HEADERS += phone/AndroidProcessingControl.h

# ProcessingApplication loads the session before Qt constructs any FilterEngine.
# Build engine and session from the same checkout (their C++ ABI is shared).
ANDROID_EXTRA_LIBS += $$EAPO_ANDROID_ENGINE $$EAPO_ANDROID_SESSION

# An engine built with the isolated VST host needs libvst_audio_ffi.so to
# load at all, and that host starts vst-audio-worker as a process of its own.
# A PIE worker is packaged as a library, but must NOT enter Qt's dlopen list.
# Gradle reads this build-only jniLibs directory; no payload enters the sources.
EAPO_VST_JNI = $$OUT_PWD/vst-jni/arm64-v8a
exists($$EAPO_ANDROID_DEPS/lib/libvst_audio_ffi.so) {
    # The cards and sheets reach the host through the two seams posix.pri
    # names; with the host present their real implementations replace the
    # 'none' ones.
    DEFINES += EAPO_VST_ISOLATED
    SOURCES += widgets/cards/VstCardBackendIsolated.cpp widgets/cards/VstEditorExchange.cpp phone/AndroidVstHostEdit.cpp
    SOURCES += ../vst/winehost/EditRecovery.cpp
    HEADERS += widgets/cards/VstEditorExchange.h phone/AndroidVstHostEdit.h ../vst/winehost/EditRecovery.h
    SOURCES -= widgets/cards/VstPluginLibraryNone.cpp
    SOURCES += widgets/cards/VstPluginLibraryIsolated.cpp
    SOURCES -= widgets/cards/VstForeignRuntimeNone.cpp
    SOURCES += phone/AndroidVstForeignRuntime.cpp
    ANDROID_EXTRA_LIBS += $$EAPO_ANDROID_DEPS/lib/libvst_audio_ffi.so
    !mkpath($$EAPO_VST_JNI): error(Cannot create VST packaging directory)
    !system($$QMAKE_COPY $$shell_quote($$EAPO_ANDROID_DEPS/libexec/vst-audio-worker) $$shell_quote($$EAPO_VST_JNI/libvst_audio_worker.so)): error(Cannot stage VST worker)
    !system($$QMAKE_COPY $$shell_quote($$EAPO_ANDROID_DEPS/share/vst-audio/fixtures/libvst_audio_testplugin.so) $$shell_quote($$EAPO_VST_JNI/libvst_audio_testplugin.so)): error(Cannot stage VST fixture)
} else {
    # Do not retain an optional payload from an earlier configure of this build.
    EAPO_VST_PAYLOADS = libvst_audio_worker.so libvst_audio_testplugin.so
    for(name, EAPO_VST_PAYLOADS) {
        exists($$EAPO_VST_JNI/$$name):!system($$QMAKE_DEL_FILE $$shell_quote($$EAPO_VST_JNI/$$name)): error(Cannot clear stale VST payload)
    }
}
# The runtime for Linux and Windows plug-ins, when android/scripts/build-vst-runtime.sh
# has built it: the GNU loader and the two launchers go where the installer
# extracts them and the app may execute them, and the archive the app unpacks
# into its own files goes into the assets with its SHA-256 and its unpacked
# size beside it.
isEmpty(EAPO_ANDROID_VST_RUNTIME): EAPO_ANDROID_VST_RUNTIME = $$PWD/../build-vst-runtime/run
isEmpty(EAPO_ANDROID_VST_LAUNCHERS): EAPO_ANDROID_VST_LAUNCHERS = $$PWD/../build-android-engine/vst-native
EAPO_VST_ASSETS = $$OUT_PWD/vst-assets
EAPO_VST_RUNTIME_PROGRAMS = libvst_rtld.so libvst_wine.so libvst_wineserver.so
EAPO_VST_RUNTIME_ASSETS = vst-runtime.zip vst-runtime.sha256 vst-runtime.size
contains(DEFINES, EAPO_VST_ISOLATED):exists($$EAPO_ANDROID_VST_RUNTIME/runtime.zip) {
    !mkpath($$EAPO_VST_ASSETS): error(Cannot create VST runtime asset directory)
    !system($$QMAKE_COPY $$shell_quote($$EAPO_ANDROID_VST_RUNTIME/native/libvst_rtld.so) $$shell_quote($$EAPO_VST_JNI/libvst_rtld.so)): error(Cannot stage the GNU loader)
    !system($$QMAKE_COPY $$shell_quote($$EAPO_ANDROID_VST_LAUNCHERS/libvst_wine.so) $$shell_quote($$EAPO_VST_JNI/libvst_wine.so)): error(Cannot stage the Wine launcher)
    !system($$QMAKE_COPY $$shell_quote($$EAPO_ANDROID_VST_LAUNCHERS/libvst_wineserver.so) $$shell_quote($$EAPO_VST_JNI/libvst_wineserver.so)): error(Cannot stage the Wine server launcher)
    !system($$QMAKE_COPY $$shell_quote($$EAPO_ANDROID_VST_RUNTIME/runtime.zip) $$shell_quote($$EAPO_VST_ASSETS/vst-runtime.zip)): error(Cannot stage the VST runtime)
    !system($$QMAKE_COPY $$shell_quote($$EAPO_ANDROID_VST_RUNTIME/runtime.sha256) $$shell_quote($$EAPO_VST_ASSETS/vst-runtime.sha256)): error(Cannot stage the VST runtime name)
    !system($$QMAKE_COPY $$shell_quote($$EAPO_ANDROID_VST_RUNTIME/runtime.size) $$shell_quote($$EAPO_VST_ASSETS/vst-runtime.size)): error(Cannot stage the VST runtime size)
} else {
    # Do not retain the runtime from an earlier configure of this build.
    for(name, EAPO_VST_RUNTIME_PROGRAMS) {
        exists($$EAPO_VST_JNI/$$name):!system($$QMAKE_DEL_FILE $$shell_quote($$EAPO_VST_JNI/$$name)): error(Cannot clear stale VST runtime program)
    }
    for(name, EAPO_VST_RUNTIME_ASSETS) {
        exists($$EAPO_VST_ASSETS/$$name):!system($$QMAKE_DEL_FILE $$shell_quote($$EAPO_VST_ASSETS/$$name)): error(Cannot clear stale VST runtime asset)
    }
}
QMAKE_LFLAGS += -Wl,-z,max-page-size=16384 -Wl,--no-undefined
ANDROID_MIN_SDK_VERSION = 33
ANDROID_TARGET_SDK_VERSION = 36
# The release job sets the version from the commit it builds
# (android/scripts/release-version.sh); any other build is version 1, which
# every release replaces.
EAPO_ANDROID_VERSION_CODE = $$(EAPO_ANDROID_VERSION_CODE)
isEmpty(EAPO_ANDROID_VERSION_CODE): EAPO_ANDROID_VERSION_CODE = 1
EAPO_ANDROID_VERSION_NAME = $$(EAPO_ANDROID_VERSION_NAME)
isEmpty(EAPO_ANDROID_VERSION_NAME): EAPO_ANDROID_VERSION_NAME = dev
ANDROID_VERSION_CODE = $$EAPO_ANDROID_VERSION_CODE
ANDROID_VERSION_NAME = $$EAPO_ANDROID_VERSION_NAME
ANDROID_PACKAGE_SOURCE_DIR = $$PWD/android
# qmake computes compiler target flags before reading this project. Keep the
# native API floor in sync with the APK rather than inheriting Qt's API 28.
QMAKE_CFLAGS ~= s/aarch64-linux-android[0-9]+/aarch64-linux-android33/g
QMAKE_CXXFLAGS ~= s/aarch64-linux-android[0-9]+/aarch64-linux-android33/g
QMAKE_LINK ~= s/aarch64-linux-android[0-9]+/aarch64-linux-android33/g
