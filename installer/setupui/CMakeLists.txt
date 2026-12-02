cmake_minimum_required(VERSION 3.20)

project(MatrixPlayerSetupUI LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets)

set(SETUPUI_SOURCES
    main.cpp
    SetupWindow.h
    SetupWindow.cpp
    Widgets.h
    Widgets.cpp
    InstallWorker.h
    InstallWorker.cpp
)

add_executable(MatrixPlayerSetupUI WIN32
    ${SETUPUI_SOURCES}
    ../../src/ui/BrandLogo.h
    ../../src/ui/BrandLogo.cpp
    setupui.rc
)

target_include_directories(MatrixPlayerSetupUI PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../../src
)

target_link_libraries(MatrixPlayerSetupUI PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
)

if(MSVC)
    target_compile_options(MatrixPlayerSetupUI PRIVATE /utf-8 /W3 /permissive-)
endif()

# 输出到 dist，方便 NSIS 直接打包，也方便 windeployqt 就地部署。
set_target_properties(MatrixPlayerSetupUI PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/dist"
)
