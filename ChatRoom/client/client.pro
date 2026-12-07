QT       += core gui widgets network

TARGET    = chatroom_client
TEMPLATE  = app
CONFIG   += c++11
DEFINES  += QT_DEPRECATED_WARNINGS

include(../common/common.pri)

SOURCES += \
    main.cpp \
    chatclient.cpp \
    clientwindow.cpp

HEADERS += \
    chatclient.h \
    clientwindow.h
