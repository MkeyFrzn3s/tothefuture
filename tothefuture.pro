QT += core gui qml quick quickcontrols2 dbus multimedia

CONFIG += c++17 release link_pkgconfig
PKGCONFIG += sdl3
TARGET = tothefuture
TEMPLATE = app

HEADERS += \
    src/audio.h \
    src/backend.h \
    src/dmddisplayitem.h \
    src/gamepad.h \
    src/highscores.h \
    src/physics.h \
    src/playfielditem.h \
    src/theme.h \
    src/translator.h

SOURCES += \
    src/audio.cpp \
    src/backend.cpp \
    src/dmddisplayitem.cpp \
    src/gamepad.cpp \
    src/highscores.cpp \
    src/main.cpp \
    src/physics.cpp \
    src/playfielditem.cpp \
    src/theme.cpp \
    src/translator.cpp

RESOURCES += src/resources.qrc
