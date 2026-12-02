# The Android Editor consumes the separately built engine; never compile a
# second copy of its factories, parser, FFTW planner or global registry here.
SOURCES -= $$find(SOURCES, ^\.\./)
HEADERS -= $$find(HEADERS, ^\.\./)
SOURCES -= main.cpp EditorGates.cpp EditorGateArguments.cpp \
    $$find(SOURCES, ^gallery/) $$find(SOURCES, ^diagnostics/) \
    helpers/CrashHandler.cpp helpers/FileDialogShellMenu.cpp \
    helpers/PanelFeedEngine.cpp helpers/PanelPreviewFeeder.cpp \
    helpers/PluginUiThreadBridge.cpp helpers/PluginLoadQueue.cpp \
    helpers/VstPanelCrashMarker.cpp helpers/VstChunkScan.cpp \
    widgets/cards/VSTPluginSession.cpp guis/VSTPluginFilterGUIDialog.cpp \
    import/CallerProfileCheck.cpp import/LegacyMigration.cpp
HEADERS -= EditorGateArguments.h helpers/PluginLoadQueue.h helpers/PluginUiThreadBridge.h helpers/PanelPreviewFeeder.h \
    widgets/cards/VSTPluginSession.h guis/VSTPluginFilterGUIDialog.h

SOURCES += mainUnix.cpp helpers/EditorDeviceProviderUnix.cpp \
    MainWindowParts/MainWindow.Unix.cpp widgets/cards/VstCardBackendUnavailable.cpp \
    ../platform/qt/TintedIcon.cpp
HEADERS += helpers/EditorDeviceProvider.h helpers/EditorSettingsStore.h

isEmpty(EAPO_ANDROID_DEPS): EAPO_ANDROID_DEPS = $$PWD/../deps/android/arm64-v8a
isEmpty(EAPO_ANDROID_ENGINE): EAPO_ANDROID_ENGINE = $$PWD/../build-android-engine/libeapoxt_engine.so
isEmpty(EAPO_ANDROID_SESSION): EAPO_ANDROID_SESSION = $$PWD/../build-android-session/libeapoxt_session.so
INCLUDEPATH = $$PWD $$PWD/.. $$PWD/../SubwooferRoutingCore/include \
    $$EAPO_ANDROID_DEPS/include $$EAPO_ANDROID_DEPS/include/muparserx/parser
LIBS += $$EAPO_ANDROID_ENGINE
# ProcessingApplication loads the session before Qt constructs any FilterEngine.
# Build engine and session from the same checkout (their C++ ABI is shared).
ANDROID_EXTRA_LIBS += $$EAPO_ANDROID_ENGINE $$EAPO_ANDROID_SESSION
QMAKE_LFLAGS += -Wl,-z,max-page-size=16384 -Wl,--no-undefined
CONFIG += precompile_header
PRECOMPILED_HEADER = $$PWD/stableUnix.h
INCLUDEPATH += $$PWD/guis
SOURCES -= ConfigFileCodec.cpp helpers/VstChunkState.cpp guis/LoudnessCorrectionFilterGUIDialog.cpp
HEADERS -= guis/LoudnessCorrectionFilterGUIDialog.h
SOURCES += ConfigFileCodecUnix.cpp import/ImportFileSystemUnix.cpp
ANDROID_MIN_SDK_VERSION = 33
ANDROID_TARGET_SDK_VERSION = 36
ANDROID_PACKAGE_SOURCE_DIR = $$PWD/android
# qmake computes compiler target flags before reading this project. Keep the
# native API floor in sync with the APK rather than inheriting Qt's API 28.
QMAKE_CFLAGS ~= s/aarch64-linux-android[0-9]+/aarch64-linux-android33/g
QMAKE_CXXFLAGS ~= s/aarch64-linux-android[0-9]+/aarch64-linux-android33/g
QMAKE_LINK ~= s/aarch64-linux-android[0-9]+/aarch64-linux-android33/g
