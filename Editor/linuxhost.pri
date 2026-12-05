isEmpty(EAPO_HOST_DEPS): EAPO_HOST_DEPS = $$PWD/../deps/host/$$QMAKE_HOST.arch
isEmpty(EAPO_HOST_ENGINE): EAPO_HOST_ENGINE = $$PWD/../build-host-engine/libeapoxt_engine.so
EAPO_POSIX_DEPS = $$EAPO_HOST_DEPS
EAPO_POSIX_ENGINE = $$EAPO_HOST_ENGINE
include(posix.pri)

QMAKE_RPATHDIR += $$dirname(EAPO_HOST_ENGINE)
DEFINES += EAPO_HOST_PREVIEW
SOURCES += preview/PhoneShots.cpp preview/PhoneShotsVst.cpp preview/PhoneShotsUpdates.cpp
HEADERS += preview/PhoneShots.h preview/PhoneShotsVst.h preview/PhoneShotsUpdates.h
