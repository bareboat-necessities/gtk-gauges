cmake_minimum_required(VERSION 3.20)
project(gtk_gauges LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
find_package(PkgConfig REQUIRED)
pkg_check_modules(GTK_GAUGES_GTKMM REQUIRED IMPORTED_TARGET gtkmm-4.0)

add_library(gtk_gauges STATIC
  src/gauge_widget.cpp
  src/circular_gauge.cpp
  src/wind_instrument.cpp
  src/marine_drawing.cpp
  src/marine_dials.cpp
  src/marine_systems.cpp
  src/engine_gauge.cpp
  src/ins_gauges.cpp
  src/motion_chart.cpp
  src/time_series_chart.cpp
  src/environment_gauges.cpp
)
add_library(gtk_gauges::gtk_gauges ALIAS gtk_gauges)
set_target_properties(gtk_gauges PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_features(gtk_gauges PUBLIC cxx_std_20)
target_include_directories(gtk_gauges PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/gtk-gauges>
)
target_link_libraries(gtk_gauges PUBLIC PkgConfig::GTK_GAUGES_GTKMM)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(gtk_gauges PRIVATE -Wall -Wextra -Wpedantic)
endif()

option(GTK_GAUGES_BUILD_DEMOS "Build the instrument showcase apps" ON)
if(GTK_GAUGES_BUILD_DEMOS)
  add_executable(wind_demo src/main.cpp)
  add_executable(marine_demo src/marine_demo.cpp)

  add_executable(ins_demo src/ins_demo.cpp)
  add_executable(environment_demo src/environment_demo.cpp)

  foreach(demo IN ITEMS wind_demo marine_demo ins_demo environment_demo)
    target_link_libraries(${demo} PRIVATE gtk_gauges::gtk_gauges)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
      target_compile_options(${demo} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
  endforeach()
endif()

set(gtk_gauges_cmake_dir "${CMAKE_INSTALL_LIBDIR}/cmake/gtk_gauges")
configure_package_config_file(
  cmake/gtk_gaugesConfig.cmake.in
  "${CMAKE_CURRENT_BINARY_DIR}/gtk_gaugesConfig.cmake"
  INSTALL_DESTINATION "${gtk_gauges_cmake_dir}"
)

install(TARGETS gtk_gauges EXPORT gtk_gaugesTargets)
install(FILES
  src/gtk_gauges.hpp
  src/gauge_widget.hpp
  src/measurement.hpp
  src/theme.hpp
  src/circular_gauge.hpp
  src/wind_instrument.hpp
  src/marine_gauges.hpp
  src/ins_gauges.hpp
  src/time_series_chart.hpp
  src/environment_gauges.hpp
  DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/gtk-gauges"
)
install(EXPORT gtk_gaugesTargets NAMESPACE gtk_gauges:: DESTINATION "${gtk_gauges_cmake_dir}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/gtk_gaugesConfig.cmake"
  DESTINATION "${gtk_gauges_cmake_dir}"
)
