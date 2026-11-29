cmake_minimum_required(VERSION 3.20)
project(gtk_gauges VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
find_package(PkgConfig REQUIRED)
pkg_check_modules(GTK_GAUGES_GTKMM REQUIRED IMPORTED_TARGET gtkmm-4.0)

add_library(gtk_gauges STATIC
  src/gauge_widget.cpp
  src/refresh_scheduler.cpp
  src/circular_gauge.cpp
  src/wind_instrument.cpp
  src/marine_drawing.cpp
  src/marine_dials.cpp
  src/marine_systems.cpp
  src/engine_gauge.cpp
  src/ins_gauges.cpp
  src/motion_chart.cpp
  src/time_series_chart.cpp
  src/chart_interaction.cpp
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

write_basic_package_version_file(
  "${CMAKE_CURRENT_BINARY_DIR}/gtk_gaugesConfigVersion.cmake"
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMinorVersion
)

install(TARGETS gtk_gauges EXPORT gtk_gaugesTargets)
install(FILES
  src/gtk_gauges.hpp
  src/gauge_widget.hpp
  src/refresh_scheduler.hpp
  src/measurement.hpp
  src/theme.hpp
  src/circular_gauge.hpp
  src/wind_instrument.hpp
  src/marine_gauges.hpp
  src/marine_drawing.hpp
  src/ins_gauges.hpp
  src/time_series_chart.hpp
  src/trace_index.hpp
  src/environment_gauges.hpp
  DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/gtk-gauges"
)
install(EXPORT gtk_gaugesTargets NAMESPACE gtk_gauges:: DESTINATION "${gtk_gauges_cmake_dir}")
install(FILES
  "${CMAKE_CURRENT_BINARY_DIR}/gtk_gaugesConfig.cmake"
  "${CMAKE_CURRENT_BINARY_DIR}/gtk_gaugesConfigVersion.cmake"
  DESTINATION "${gtk_gauges_cmake_dir}"
)

option(GTK_GAUGES_SANITIZE "Instrument the library and its callers with ASan and UBSan" OFF)
if(GTK_GAUGES_SANITIZE)
  if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    message(FATAL_ERROR "GTK_GAUGES_SANITIZE requires GCC or Clang")
  endif()
  target_compile_options(gtk_gauges PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
  target_link_options(gtk_gauges PUBLIC -fsanitize=address,undefined)
endif()

include(CTest)
if(BUILD_TESTING)
  add_executable(gtk_gauges_numerics tests/numerics.cpp)
  add_executable(gtk_gauges_render_tests tests/render.cpp)
  add_executable(gtk_gauges_scheduling tests/scheduling.cpp)
  foreach(test_target IN ITEMS gtk_gauges_numerics gtk_gauges_render_tests gtk_gauges_scheduling)
    target_link_libraries(${test_target} PRIVATE gtk_gauges::gtk_gauges)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
      target_compile_options(${test_target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
  endforeach()
  add_test(NAME numerics COMMAND gtk_gauges_numerics)
  add_test(NAME render COMMAND gtk_gauges_render_tests)
  add_test(NAME render_hidpi COMMAND gtk_gauges_render_tests)
  add_test(NAME scheduling COMMAND gtk_gauges_scheduling)
  add_test(NAME scheduling_hidpi COMMAND gtk_gauges_scheduling)
  set_tests_properties(render render_hidpi scheduling scheduling_hidpi PROPERTIES ENVIRONMENT "G_DEBUG=fatal-criticals;GSK_RENDERER=cairo")
  set_property(TEST render_hidpi scheduling_hidpi APPEND PROPERTY ENVIRONMENT
    "GDK_SCALE=2" "GTK_GAUGES_EXPECT_HIDPI=1")
  if(GTK_GAUGES_BUILD_DEMOS)
    foreach(demo IN ITEMS wind_demo marine_demo ins_demo environment_demo)
      add_test(NAME smoke_${demo} COMMAND ${demo})
      set_tests_properties(smoke_${demo} PROPERTIES ENVIRONMENT
        "GTK_GAUGES_SMOKE=1;GTK_GAUGES_SHOW_WATER=1;G_DEBUG=fatal-criticals;GSK_RENDERER=cairo")
    endforeach()
  endif()
endif()

option(GTK_GAUGES_BUILD_BENCHMARK "Build the offscreen rendering benchmark" OFF)
if(GTK_GAUGES_BUILD_BENCHMARK)
  add_executable(gtk_gauges_benchmark benchmarks/render.cpp)
  target_link_libraries(gtk_gauges_benchmark PRIVATE gtk_gauges::gtk_gauges)
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(gtk_gauges_benchmark PRIVATE -Wall -Wextra -Wpedantic)
  endif()
endif()
