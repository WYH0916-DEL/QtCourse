QT       += core gui widgets network

TARGET    = chatroom_server
TEMPLATE  = app
CONFIG   += c++11
DEFINES  += QT_DEPRECATED_WARNINGS

include(../common/common.pri)

SOURCES += \
    main.cpp \
    chatserver.cpp \
    chatsession.cpp \
    chatworker.cpp \
    logger.cpp \
    serverwindow.cpp

HEADERS += \
    chatserver.h \
    chatsession.h \
    chatworker.h \
    logger.h \
    serverwindow.h
