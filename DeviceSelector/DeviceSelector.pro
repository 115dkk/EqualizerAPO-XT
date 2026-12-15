#-------------------------------------------------
#
# DeviceSelector qmake project. This is the only build description for
# DeviceSelector, locally and in CI.
#
#-------------------------------------------------

QT += core gui widgets

TARGET = DeviceSelector
TEMPLATE = app

DEFINES += WIN32
DEFINES += _UNICODE
DEFINES += MUP_USE_WIDE_STRING
DEFINES += NOMINMAX
QMAKE_CXXFLAGS_RELEASE += /O2

PRECOMPILED_HEADER = stdafx.h

SOURCES += \
	../Editor/helpers/CrashHandler.cpp \
	../services/app/QtAppBootstrap.cpp \
	../platform/qt/HoverProgress.cpp \
	../platform/qt/TintedIcon.cpp \
	../Editor/skins/SkinThemeData.cpp \
	../Editor/skins/rack/RackSkinDetail.cpp \
	../Editor/skins/matrix/MatrixTitleBarChrome.cpp \
	../Editor/skins/rack/RackTitleBarChrome.cpp \
	../Editor/skins/studio/StudioTitleBarChrome.cpp \
	../Editor/widgets/DialogChrome.cpp \
	../Editor/phone/PhoneLayout.cpp \
	../Editor/widgets/TitleBar.cpp \
	../Editor/widgets/TitleBarSkin.cpp \
	main.cpp \
	DeviceCaption.cpp \
	DeviceListDelegate.cpp \
	DeviceSelector.cpp \
	DeviceTestDialog.cpp \
	DeviceTestThread.cpp \
	DeviceTestView.cpp \
	DisclosureHeader.cpp \
	PreviewDevices.cpp \
	ScreenshotHarness.cpp \
	ReceiveThread.cpp \
	../devices/ResidentHostLauncher.cpp \
	../asio/HostLaunch.cpp \
	SkinButton.cpp \
	skins/DeviceSkinPainter.cpp \
	skins/StudioDeviceSkin.cpp \
	skins/MinimalDeviceSkin.cpp \
	skins/FlatDeviceSkin.cpp \
	skins/RackDeviceSkin.cpp \
	skins/MatrixDeviceSkin.cpp \
	../services/windows/AudioEngineRestart.cpp \
	../services/windows/WindowsService.cpp \
	../services/install/ApoRegistration.cpp \
	../services/shell/StartMenuShortcuts.cpp \
	../services/security/AudioEngineAccess.cpp \
	../services/diagnostics/InstallDiagnostics.cpp \
	stdafx.cpp

HEADERS += \
	../Editor/helpers/CrashHandler.h \
	../services/app/QtAppBootstrap.h \
	../platform/qt/HoverProgress.h \
	../platform/qt/MotionPreference.h \
	../platform/qt/ScrollBarPolicy.h \
	../platform/qt/TintedIcon.h \
	../Editor/skins/SkinThemeData.h \
	../Editor/skins/rack/RackSkinDetail.h \
	../Editor/skins/rack/RackPalette.h \
	../Editor/skins/matrix/MatrixTitleBarChrome.h \
	../Editor/skins/rack/RackTitleBarChrome.h \
	../Editor/skins/studio/StudioTitleBarChrome.h \
	../Editor/helpers/WindowFrameHitTest.h \
	../Editor/widgets/DialogChrome.h \
	../Editor/phone/PhoneLayout.h \
	../Editor/widgets/TitleBar.h \
	../Editor/widgets/ButtonName.h \
	../Editor/widgets/TitleBarSkin.h \
	DeviceListDelegate.h \
	DeviceCaption.h \
	DeviceSelector.h \
	DeviceTestDialog.h \
	DeviceTestThread.h \
	DeviceTestView.h \
	DisclosureHeader.h \
	PreviewDevices.h \
	ScreenshotHarness.h \
	ReceiveThread.h \
	../devices/ResidentHostLauncher.h \
	../asio/HostLaunch.h \
	SkinButton.h \
	skins/DeviceSkinPainter.h \
	../services/windows/AudioEngineRestart.h \
	../services/windows/WindowsService.h \
	../services/install/ApoRegistration.h \
	../services/shell/StartMenuShortcuts.h \
	../services/security/AudioEngineAccess.h \
	../services/diagnostics/InstallDiagnostics.h \
	resource.h \
	stdafx.h

FORMS += \
	DeviceSelector.ui

RESOURCES += \
	DeviceSelector.qrc \
	DeviceSelectorSkins.qrc

TRANSLATIONS += \
	translations/DeviceSelector_de.ts \
	translations/DeviceSelector_en.ts \
	translations/DeviceSelector_fr.ts \
	translations/DeviceSelector_ko.ts \
	translations/DeviceSelector_zh_CN.ts

# Include parent directory for shared headers
INCLUDEPATH += $$PWD/..

# Link against Common library and Windows libraries
LIBS += dwmapi.lib Kernel32.lib version.lib Shlwapi.lib authz.lib user32.lib advapi32.lib crypt32.lib Dbghelp.lib

# Include Common.lib
LIBS += Common.lib
include($$PWD/../common.pri)
contains(QT_ARCH, arm64) {
	EAPO_COMMON_ARCH = ARM64
} else {
	EAPO_COMMON_ARCH = x64
}
build_pass:CONFIG(debug, debug|release) {
	QMAKE_LIBDIR += "../$$EAPO_COMMON_ARCH/Debug"
} else {
	QMAKE_LIBDIR += "../$$EAPO_COMMON_ARCH/Release"
}

# UAC: Require Administrator
QMAKE_LFLAGS += /MANIFESTUAC:\"level=\'requireAdministrator\' uiAccess=\'false\'\"

# Shadow-stack compatibility. On a CPU with CET, Windows checks each return
# address against a copy the CPU keeps, so a corrupted stack ends the process
# instead of running whatever it points to. DeviceSelector runs elevated and
# loads no third-party plug-ins, so it carries the mark. The Editor and the
# engine host load plug-ins, code this project does not control, and do not
# (the maintainer's answer to audit #566 TD-111, question 7). The linker
# option exists for x86 and x64 only.
!contains(QT_ARCH, arm64): QMAKE_LFLAGS += /CETCOMPAT

RC_FILE = DeviceSelector.rc

HEADERS += \
	../runtime/concurrency/ShutdownSequence.h \
	../services/app/ProcessShutdown.h \
	../devices/AsioEntryWriter.h \
	../devices/EndpointProbe.h \
	../platform/windows/EndpointId.h \
	../runtime/ipc/DeviceTestPipe.h \
	../services/windows/AudioServiceNames.h \
	../devices/DeviceChange.h \
	../devices/DeviceTestRun.h \
	../devices/DeviceTestReceiver.h \
	../devices/DeviceEnumeration.h \
	../platform/windows/TokenPrivilege.h \
	../platform/windows/WellKnownSids.h \
	../platform/windows/ComError.h \
	../platform/windows/ConsoleOutput.h \
	../platform/windows/ElevatedLaunch.h \
	../services/shell/UnelevatedLaunch.h \
	../platform/windows/TimeStamp.h \
	../services/windows/ServiceWait.h \
	../services/install/InstallWaitBudget.h
