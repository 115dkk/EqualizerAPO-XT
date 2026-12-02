QT = core
CONFIG += console c++20
CONFIG -= app_bundle
TEMPLATE = app
TARGET = PortableStateTests
INCLUDEPATH += $$PWD/../..
SOURCES += PortableStateTests.cpp ../widgets/cards/VstCardBackendUnavailable.cpp \
    ../MainWindowParts/OpenDocument.cpp
HEADERS += ../widgets/cards/VstCardBackend.h ../helpers/EditorSettingsStore.h
win32: error("This test exercises the non-Windows settings store and unavailable VST backend.")
