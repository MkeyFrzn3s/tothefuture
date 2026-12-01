QT += core gui quick quickcontrols2 testlib dbus multimedia
CONFIG += c++17 testcase link_pkgconfig
PKGCONFIG += sdl3
TARGET = tothefuture_tests
TEMPLATE = app

INCLUDEPATH += ../src

HEADERS += \
    ../src/audio.h \
    ../src/backend.h \
    ../src/gamepad.h \
    ../src/highscores.h \
    ../src/physics.h \
    ../src/theme.h \
    ../src/translator.h

SOURCES += \
    tothefuture_tests.cpp \
    ../src/audio.cpp \
    ../src/backend.cpp \
    ../src/gamepad.cpp \
    ../src/highscores.cpp \
    ../src/physics.cpp \
    ../src/theme.cpp \
    ../src/translator.cpp
