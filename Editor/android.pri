isEmpty(EAPO_ANDROID_DEPS): EAPO_ANDROID_DEPS = $$PWD/../deps/android/arm64-v8a
isEmpty(EAPO_ANDROID_ENGINE): EAPO_ANDROID_ENGINE = $$PWD/../build-android-engine/libeapoxt_engine.so
isEmpty(EAPO_ANDROID_SESSION): EAPO_ANDROID_SESSION = $$PWD/../build-android-session/libeapoxt_session.so
EAPO_POSIX_DEPS = $$EAPO_ANDROID_DEPS
EAPO_POSIX_ENGINE = $$EAPO_ANDROID_ENGINE
include(posix.pri)

SOURCES += phone/AndroidProcessingControl.cpp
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
    SOURCES += widgets/cards/VstCardBackendIsolated.cpp
    SOURCES -= widgets/cards/VstPluginLibraryNone.cpp
    SOURCES += widgets/cards/VstPluginLibraryIsolated.cpp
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
QMAKE_LFLAGS += -Wl,-z,max-page-size=16384 -Wl,--no-undefined
ANDROID_MIN_SDK_VERSION = 33
ANDROID_TARGET_SDK_VERSION = 36
ANDROID_PACKAGE_SOURCE_DIR = $$PWD/android
# qmake computes compiler target flags before reading this project. Keep the
# native API floor in sync with the APK rather than inheriting Qt's API 28.
QMAKE_CFLAGS ~= s/aarch64-linux-android[0-9]+/aarch64-linux-android33/g
QMAKE_CXXFLAGS ~= s/aarch64-linux-android[0-9]+/aarch64-linux-android33/g
QMAKE_LINK ~= s/aarch64-linux-android[0-9]+/aarch64-linux-android33/g
