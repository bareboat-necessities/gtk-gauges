cmake_minimum_required(VERSION 3.20)
project(gtk_gauges_consumer LANGUAGES CXX)

find_package(gtk_gauges CONFIG REQUIRED)
add_executable(gtk_gauges_consumer main.cpp)
target_link_libraries(gtk_gauges_consumer PRIVATE gtk_gauges::gtk_gauges)
