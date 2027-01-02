isEmpty(EAPO_HOST_DEPS): EAPO_HOST_DEPS = $$PWD/../deps/host/$$QMAKE_HOST.arch
isEmpty(EAPO_HOST_ENGINE): EAPO_HOST_ENGINE = $$PWD/../build-host-engine/libeapoxt_engine.so
EAPO_POSIX_DEPS = $$EAPO_HOST_DEPS
EAPO_POSIX_ENGINE = $$EAPO_HOST_ENGINE
include(posix.pri)

QMAKE_RPATHDIR += $$dirname(EAPO_HOST_ENGINE)
DEFINES += EAPO_HOST_PREVIEW
SOURCES += preview/PhoneShots.cpp preview/PhoneShotLines.cpp preview/PhoneShotsVst.cpp preview/PhoneShotsUpdates.cpp preview/PhoneTouchCheck.cpp \
    preview/PreviewEditorSource.cpp
HEADERS += preview/PhoneShots.h preview/PhoneShotLines.h preview/PhoneShotsVst.h preview/PhoneShotsUpdates.h preview/PhoneTouchCheck.h \
    preview/PreviewEditorSource.h
# The touch check drives synthetic touches through Qt Test (preview/PhoneTouchCheck).
QT += testlib
