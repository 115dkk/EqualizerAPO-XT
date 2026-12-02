android: error("Run this resource test with the host Qt installation.")
QT = core
CONFIG += console c++20
CONFIG -= app_bundle
TEMPLATE = app
TARGET = AndroidResourceTests
SOURCES += AndroidResourceTests.cpp
RESOURCES += ../Editor.qrc
# Match the Android qmake resource encoder so the ELF arrays can be compared.
QMAKE_RESOURCE_FLAGS += --no-zstd
