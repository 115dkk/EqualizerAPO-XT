QT = core
CONFIG += console c++20
CONFIG -= app_bundle
# As in common.pri, which this project does not include.
DEFINES += QT_NO_CONTEXTLESS_CONNECT
TEMPLATE = app
TARGET = PortableStateTests
INCLUDEPATH += $$PWD/../..
SOURCES += PortableStateTests.cpp ../widgets/cards/VstCardBackendUnavailable.cpp \
    ../MainWindowParts/OpenDocument.cpp
HEADERS += ../widgets/cards/VstCardBackend.h ../../services/settings/EditorSettings.h
win32: error("This test exercises the non-Windows settings store and unavailable VST backend.")
