#-------------------------------------------------
#
# EQ APO XT Benchmark: measures how a configuration plays on a device, in a
# window of its own. The engine comes from Common.lib.
#
#-------------------------------------------------

QT += core gui widgets

TARGET = BenchmarkApp
TEMPLATE = app

DEFINES += WIN32
DEFINES += _UNICODE
DEFINES += NOMINMAX
DEFINES += MUP_USE_WIDE_STRING
# The engine's headers leave unused parameters of default virtuals named.
QMAKE_CXXFLAGS_WARN_ON -= -w34100
QMAKE_CXXFLAGS_RELEASE += /O2

SOURCES += \
	../platform/qt/HoverProgress.cpp \
	../Editor/skins/SkinThemeData.cpp \
	../Editor/skins/rack/RackSkinDetail.cpp \
	../Editor/skins/matrix/MatrixTitleBarChrome.cpp \
	../Editor/skins/rack/RackTitleBarChrome.cpp \
	../Editor/skins/studio/StudioTitleBarChrome.cpp \
	../platform/qt/TintedIcon.cpp \
	../Editor/widgets/DialogChrome.cpp \
	../Editor/phone/PhoneLayout.cpp \
	../Editor/widgets/TitleBar.cpp \
	../Editor/widgets/TitleBarSkin.cpp \
	../DeviceSelector/DeviceCaption.cpp \
	../DeviceSelector/DisclosureHeader.cpp \
	../DeviceSelector/SkinButton.cpp \
	../DeviceSelector/skins/DeviceSkinPainter.cpp \
	../DeviceSelector/skins/StudioDeviceSkin.cpp \
	../DeviceSelector/skins/MinimalDeviceSkin.cpp \
	../DeviceSelector/skins/FlatDeviceSkin.cpp \
	../DeviceSelector/skins/RackDeviceSkin.cpp \
	../DeviceSelector/skins/MatrixDeviceSkin.cpp \
	../services/diagnostics/CrashHandler.cpp \
	../services/app/QtAppBootstrap.cpp \
	../Editor/helpers/PluginUiThreadBridge.cpp \
	../services/audio/AudioFormatProbe.cpp \
	main.cpp \
	BenchFixtures.cpp \
	BenchMcp.cpp \
	BenchRunner.cpp \
	BenchScenes.cpp \
	BenchTarget.cpp \
	BenchWindow.cpp \
	skins/BenchSkinPainter.cpp \
	skins/StudioBenchSkin.cpp \
	skins/MinimalBenchSkin.cpp \
	skins/FlatBenchSkin.cpp \
	skins/RackBenchSkin.cpp \
	skins/MatrixBenchSkin.cpp

HEADERS += \
	../platform/qt/HoverProgress.h \
	../Editor/skins/SkinThemeData.h \
	../Editor/skins/rack/RackSkinDetail.h \
	../Editor/skins/rack/RackPalette.h \
	../Editor/skins/matrix/MatrixTitleBarChrome.h \
	../Editor/skins/rack/RackTitleBarChrome.h \
	../Editor/skins/studio/StudioTitleBarChrome.h \
	../platform/qt/TintedIcon.h \
	../Editor/helpers/WindowFrameHitTest.h \
	../Editor/widgets/DialogChrome.h \
	../Editor/phone/PhoneLayout.h \
	../Editor/widgets/TitleBar.h \
	../Editor/widgets/ButtonName.h \
	../Editor/widgets/TitleBarSkin.h \
	../DeviceSelector/DeviceCaption.h \
	../DeviceSelector/DisclosureHeader.h \
	../DeviceSelector/SkinButton.h \
	../DeviceSelector/skins/DeviceSkinPainter.h \
	../services/diagnostics/CrashHandler.h \
	../services/app/QtAppBootstrap.h \
	../Editor/helpers/PluginUiThreadBridge.h \
	../services/audio/AudioFormatProbe.h \
	BenchFixtures.h \
	BenchMcp.h \
	BenchModel.h \
	BenchRunner.h \
	BenchScenes.h \
	BenchTarget.h \
	BenchWindow.h \
	skins/BenchSkinPainter.h

RESOURCES += \
	BenchmarkApp.qrc \
	../DeviceSelector/DeviceSelectorSkins.qrc

TRANSLATIONS += \
	translations/BenchmarkApp_de.ts \
	translations/BenchmarkApp_en.ts \
	translations/BenchmarkApp_fr.ts \
	translations/BenchmarkApp_ko.ts \
	translations/BenchmarkApp_zh_CN.ts

# The window asks for no elevation: it reads the configuration and measures in
# its own process. It loads plug-ins, so it carries no shadow-stack mark (see
# DeviceSelector.pro).
RC_FILE = BenchmarkApp.rc

# Dependency paths with environment variable support and fallbacks, as in
# Editor.pro: the engine in Common.lib needs FFTW, libsndfile and muparserx.
LIBSNDFILE_INCLUDE = $$(LIBSNDFILE_INCLUDE)
isEmpty(LIBSNDFILE_INCLUDE) {
	LIBSNDFILE_INCLUDE = $$PWD/../deps/libsndfile/include
}
LIBSNDFILE_LIB = $$(LIBSNDFILE_LIB)
isEmpty(LIBSNDFILE_LIB) {
	LIBSNDFILE_LIB = $$PWD/../deps/libsndfile/build/Release
}
FFTW_INCLUDE = $$(FFTW_INCLUDE)
isEmpty(FFTW_INCLUDE) {
	FFTW_INCLUDE = $$PWD/../deps/fftw/include
}
FFTW_LIB = $$(FFTW_LIB)
isEmpty(FFTW_LIB) {
	FFTW_LIB = $$PWD/../deps/fftw/Release
}
MUPARSERX_INCLUDE = $$(MUPARSERX_INCLUDE)
isEmpty(MUPARSERX_INCLUDE) {
	MUPARSERX_INCLUDE = $$PWD/../deps/muparserx/parser
}
MUPARSERX_LIB = $$(MUPARSERX_LIB)
isEmpty(MUPARSERX_LIB) {
	MUPARSERX_LIB = $$PWD/../deps/muparserx/build/Release
}
VST3_SDK = $$(VST3_SDK)
isEmpty(VST3_SDK) {
	VST3_SDK = $$PWD/../deps/vst3sdk
}
HIGHWAY_INCLUDE = $$(HIGHWAY_INCLUDE)
isEmpty(HIGHWAY_INCLUDE) {
	HIGHWAY_INCLUDE = $$PWD/../deps/highway
}

INCLUDEPATH += $$PWD/.. $$LIBSNDFILE_INCLUDE $$FFTW_INCLUDE $$MUPARSERX_INCLUDE $$VST3_SDK $$HIGHWAY_INCLUDE

LIBS += dwmapi.lib Kernel32.lib version.lib Shlwapi.lib user32.lib advapi32.lib ole32.lib avrt.lib shell32.lib uuid.lib authz.lib crypt32.lib dbghelp.lib winmm.lib
LIBS += sndfile.lib libfftw3.lib muparserx.lib
QMAKE_LIBDIR += $$LIBSNDFILE_LIB $$FFTW_LIB $$MUPARSERX_LIB

# Whole-archive, as EngineConsumer.props does for the MSBuild hosts: the
# filter factories register themselves from file-scope objects, and a link
# that takes only referenced objects leaves the registry empty, so every
# configuration line becomes an unknown command.
LIBS += Common.lib SubwooferRoutingCore.lib
QMAKE_LFLAGS += /WHOLEARCHIVE:Common.lib
include($$PWD/../common.pri)
contains(QT_ARCH, arm64) {
	EAPO_COMMON_ARCH = ARM64
} else {
	EAPO_COMMON_ARCH = x64
}
isEmpty(EAPO_COMMON_LIBDIR) {
	QMAKE_LIBDIR += "../$$EAPO_COMMON_ARCH/Release"
} else {
	QMAKE_LIBDIR += $$EAPO_COMMON_LIBDIR
}
QMAKE_LIBDIR += "../SubwooferRoutingCore/$$EAPO_COMMON_ARCH/Release"
