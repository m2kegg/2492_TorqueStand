QT += core gui widgets serialport printsupport charts

greaterThan(QT_MAJOR_VERSION, 4): QT += widgets

              CONFIG += c++17
    TARGET = StepperTester
        TEMPLATE = app

            SOURCES += \
       main.cpp \
       mainwindow.cpp \
       serialmanager.cpp \
        testscenario.cpp \
        settingsdialog.cpp

               HEADERS += \
       mainwindow.h \
       serialmanager.h \
        testscenario.h \
        settingsdialog.h

               FORMS += mainwindow.ui