cmake_minimum_required(VERSION 3.21)
project(UltrasoundWorkbench LANGUAGES CXX)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets Concurrent)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets Concurrent)
qt_add_executable(US_Workbench
  src/main.cpp
  src/dsp/BeamformerEngine.cpp
  src/dsp/EnvelopeDetector.cpp
  src/dsp/ScanConverter.cpp
  src/io/DatasetLoader.cpp
  src/ui/MainWindow.cpp
  src/ui/UltrasoundDisplayWidget.cpp
  src/ui/PlotWidget.cpp
  src/dsp/Types.h src/dsp/BeamformerEngine.h src/dsp/EnvelopeDetector.h src/dsp/ScanConverter.h
  src/io/DatasetLoader.h src/ui/MainWindow.h src/ui/UltrasoundDisplayWidget.h src/ui/PlotWidget.h)
set_target_properties(US_Workbench PROPERTIES WIN32_EXECUTABLE ON)
target_include_directories(US_Workbench PRIVATE src)
target_link_libraries(US_Workbench PRIVATE Qt${QT_VERSION_MAJOR}::Widgets Qt${QT_VERSION_MAJOR}::Concurrent)
