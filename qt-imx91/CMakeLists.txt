cmake_minimum_required(VERSION 3.21)
project(imx91_qt_touch LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Widgets)
add_executable(imx91-qt-touch main.cpp)
target_compile_features(imx91-qt-touch PRIVATE cxx_std_17)
target_link_libraries(imx91-qt-touch PRIVATE Qt6::Widgets)
install(TARGETS imx91-qt-touch RUNTIME DESTINATION bin)
