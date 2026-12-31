cmake_minimum_required(VERSION 3.21)
project(imx91_radio LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Widgets)
add_executable(imx91-radio main.cpp)
target_compile_features(imx91-radio PRIVATE cxx_std_17)
target_link_libraries(imx91-radio PRIVATE Qt6::Widgets)

install(TARGETS imx91-radio RUNTIME DESTINATION .)
install(PROGRAMS radio-pcm radio-mixer run-radio DESTINATION .)
install(FILES stations.json DESTINATION .)
