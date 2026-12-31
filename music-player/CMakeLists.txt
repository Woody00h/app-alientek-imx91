cmake_minimum_required(VERSION 3.21)
project(imx91_music LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Widgets)
add_executable(imx91-music main.cpp playback.cpp spectrum.cpp)
set_target_properties(imx91-music PROPERTIES AUTOMOC ON)
target_compile_features(imx91-music PRIVATE cxx_std_17)
target_compile_options(imx91-music PRIVATE -Wall -Wextra)
target_link_libraries(imx91-music PRIVATE Qt6::Widgets)

install(TARGETS imx91-music RUNTIME DESTINATION .)
install(PROGRAMS run-music DESTINATION .)
