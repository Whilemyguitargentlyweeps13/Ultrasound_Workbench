QT += widgets concurrent
CONFIG += c++17
TEMPLATE = app
TARGET = US_Workbench
INCLUDEPATH += src
SOURCES += src/main.cpp \
    src/dsp/BeamformerEngine.cpp src/dsp/EnvelopeDetector.cpp src/dsp/ScanConverter.cpp \
    src/io/DatasetLoader.cpp src/ui/MainWindow.cpp \
    src/ui/UltrasoundDisplayWidget.cpp src/ui/PlotWidget.cpp
HEADERS += src/dsp/Types.h src/dsp/BeamformerEngine.h src/dsp/EnvelopeDetector.h \
    src/dsp/ScanConverter.h src/io/DatasetLoader.h src/ui/MainWindow.h \
    src/ui/UltrasoundDisplayWidget.h src/ui/PlotWidget.h
