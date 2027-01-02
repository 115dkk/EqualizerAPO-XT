# The POSIX Editor consumes the separately built engine; never compile a
# second copy of its command table, parser, FFTW planner or global registry here.
SOURCES -= $$find(SOURCES, ^\.\./)
HEADERS -= $$find(HEADERS, ^\.\./)
SOURCES -= main.cpp EditorGates.cpp EditorGateArguments.cpp \
    $$find(SOURCES, ^gallery/) $$find(SOURCES, ^diagnostics/) \
    ../services/diagnostics/CrashHandler.cpp dialogs/FileDialogShellMenu.cpp \
    vst/PanelFeedEngine.cpp vst/PanelPreviewFeeder.cpp \
    vst/PluginUiThreadBridge.cpp vst/PluginLoadQueue.cpp \
    vst/VstPanelCrashMarker.cpp vst/VstChunkScan.cpp \
    widgets/cards/VSTPluginSession.cpp widgets/cards/VSTPluginStatus.cpp \
    widgets/cards/VSTLibraryReplacement.cpp guis/VSTPluginFilterGUIDialog.cpp \
    import/CallerProfileCheck.cpp import/LegacyMigration.cpp
HEADERS -= EditorGateArguments.h vst/PluginLoadQueue.h vst/PluginUiThreadBridge.h vst/PanelPreviewFeeder.h \
    widgets/cards/VSTPluginSession.h widgets/cards/VSTPluginStatus.h widgets/cards/VSTLibraryReplacement.h \
    guis/VSTPluginFilterGUIDialog.h

SOURCES += mainUnix.cpp devices/EditorDeviceProviderUnix.cpp \
    ../services/app/QtAppBootstrap.cpp ../services/app/EditorStartup.cpp \
    MainWindowParts/MainWindow.Unix.cpp widgets/cards/VstCardBackendUnavailable.cpp \
    ../platform/qt/TintedIcon.cpp
HEADERS += devices/EditorDeviceProvider.h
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
SOURCES -= ConfigFileCodecWindows.cpp vst/VstChunkState.cpp guis/LoudnessCorrectionFilterGUIDialog.cpp
HEADERS -= guis/LoudnessCorrectionFilterGUIDialog.h
SOURCES += ConfigFileCodecUnix.cpp import/ImportFileSystemUnix.cpp
