isEmpty(EAPO_ANDROID_DEPS): EAPO_ANDROID_DEPS = $$PWD/../deps/android/arm64-v8a
isEmpty(EAPO_ANDROID_ENGINE): EAPO_ANDROID_ENGINE = $$PWD/../build-android-engine/libeapoxt_engine.so
isEmpty(EAPO_ANDROID_SESSION): EAPO_ANDROID_SESSION = $$PWD/../build-android-session/libeapoxt_session.so
EAPO_POSIX_DEPS = $$EAPO_ANDROID_DEPS
EAPO_POSIX_ENGINE = $$EAPO_ANDROID_ENGINE
include(posix.pri)

# ProcessingApplication loads the session before Qt constructs any FilterEngine.
# Build engine and session from the same checkout (their C++ ABI is shared).
ANDROID_EXTRA_LIBS += $$EAPO_ANDROID_ENGINE $$EAPO_ANDROID_SESSION
QMAKE_LFLAGS += -Wl,-z,max-page-size=16384 -Wl,--no-undefined
ANDROID_MIN_SDK_VERSION = 33
ANDROID_TARGET_SDK_VERSION = 36
ANDROID_PACKAGE_SOURCE_DIR = $$PWD/android
# qmake computes compiler target flags before reading this project. Keep the
# native API floor in sync with the APK rather than inheriting Qt's API 28.
QMAKE_CFLAGS ~= s/aarch64-linux-android[0-9]+/aarch64-linux-android33/g
QMAKE_CXXFLAGS ~= s/aarch64-linux-android[0-9]+/aarch64-linux-android33/g
QMAKE_LINK ~= s/aarch64-linux-android[0-9]+/aarch64-linux-android33/g
