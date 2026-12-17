QT += core gui widgets network
CONFIG += c++17
TEMPLATE = app
TARGET = chatclient
DESTDIR = $$PWD/../bin
INCLUDEPATH += $$PWD/../common
SOURCES += main.cpp clientwindow.cpp
HEADERS += clientwindow.h $$PWD/../common/protocol.h
