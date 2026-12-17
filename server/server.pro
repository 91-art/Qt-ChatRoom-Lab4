QT += core gui widgets network
CONFIG += c++17
TEMPLATE = app
TARGET = chatserver
DESTDIR = $$PWD/../bin
INCLUDEPATH += $$PWD/../common
SOURCES += main.cpp serverwindow.cpp
HEADERS += serverwindow.h $$PWD/../common/protocol.h
