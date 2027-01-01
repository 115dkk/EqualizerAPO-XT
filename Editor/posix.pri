# The POSIX Editor consumes the separately built engine; never compile a
# second copy of its factories, parser, FFTW planner or global registry here.
SOURCES -= $$find(SOURCES, ^\.\./)
HEADERS -= $$find(HEADERS, ^\.\./)
SOURCES -= main.cpp EditorGates.cpp EditorGateArguments.cpp \
    $$find(SOURCES, ^gallery/) $$find(SOURCES, ^diagnostics/) \
    ../services/diagnostics/CrashHandler.cpp helpers/FileDialogShellMenu.cpp \
    helpers/PanelFeedEngine.cpp helpers/PanelPreviewFeeder.cpp \
    helpers/PluginUiThreadBridge.cpp helpers/PluginLoadQueue.cpp \
    helpers/VstPanelCrashMarker.cpp helpers/VstChunkScan.cpp \
    widgets/cards/VSTPluginSession.cpp guis/VSTPluginFilterGUIDialog.cpp \
    import/CallerProfileCheck.cpp import/LegacyMigration.cpp
HEADERS -= EditorGateArguments.h helpers/PluginLoadQueue.h helpers/PluginUiThreadBridge.h helpers/PanelPreviewFeeder.h \
    widgets/cards/VSTPluginSession.h guis/VSTPluginFilterGUIDialog.h

SOURCES += mainUnix.cpp helpers/EditorDeviceProviderUnix.cpp \
    ../services/app/QtAppBootstrap.cpp ../services/app/EditorStartup.cpp \
    MainWindowParts/MainWindow.Unix.cpp widgets/cards/VstCardBackendUnavailable.cpp \
    ../platform/qt/TintedIcon.cpp
HEADERS += helpers/EditorDeviceProvider.h helpers/EditorSettingsStore.h
# The two VST seams of the POSIX Editor. Each has a 'none' implementation
# here; a build that can do better takes the file out and puts its own in.
SOURCES += phone/VstParameterSheet.cpp phone/VstPluginSheet.cpp phone/VstEditorView.cpp phone/VstEditorCanvas.cpp \
    phone/VstEditorGesture.cpp phone/VstEditorViewport.cpp widgets/cards/VstPluginLibraryNone.cpp \
    widgets/cards/VstForeignRuntimeNone.cpp
HEADERS += widgets/cards/VstParameterPanel.h widgets/cards/VstPluginLibrary.h phone/VstParameterSheet.h phone/VstPluginSheet.h \
    widgets/cards/VstForeignRuntime.h widgets/cards/VstEditorPanel.h \
    phone/VstEditorView.h phone/VstEditorCanvas.h phone/VstEditorGesture.h phone/VstEditorViewport.h

INCLUDEPATH = $$PWD $$PWD/.. $$PWD/../SubwooferRoutingCore/include \
    $$EAPO_POSIX_DEPS/include $$EAPO_POSIX_DEPS/include/muparserx/parser
LIBS += $$EAPO_POSIX_ENGINE
CONFIG += precompile_header
PRECOMPILED_HEADER = $$PWD/stableUnix.h
INCLUDEPATH += $$PWD/guis
SOURCES -= ConfigFileCodec.cpp helpers/VstChunkState.cpp guis/LoudnessCorrectionFilterGUIDialog.cpp
HEADERS -= guis/LoudnessCorrectionFilterGUIDialog.h
SOURCES += ConfigFileCodecUnix.cpp import/ImportFileSystemUnix.cpp
