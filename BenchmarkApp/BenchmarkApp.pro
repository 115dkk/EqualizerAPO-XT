#-------------------------------------------------
#
# EQ APO XT Benchmark, mock-up stage: the window and its five skins over
# canned scenes. No engine is linked yet.
#
#-------------------------------------------------

QT += core gui widgets

TARGET = BenchmarkApp
TEMPLATE = app

DEFINES += WIN32
DEFINES += _UNICODE
DEFINES += NOMINMAX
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
	main.cpp \
	BenchFixtures.cpp \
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
	BenchFixtures.h \
	BenchModel.h \
	BenchWindow.h \
	skins/BenchSkinPainter.h

RESOURCES += \
	BenchmarkApp.qrc \
	../DeviceSelector/DeviceSelectorSkins.qrc

TRANSLATIONS += \
	translations/BenchmarkApp_de.ts \
	translations/BenchmarkApp_ko.ts

INCLUDEPATH += $$PWD/..

LIBS += Kernel32.lib version.lib Shlwapi.lib user32.lib advapi32.lib ole32.lib

LIBS += Common.lib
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
