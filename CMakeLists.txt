cmake_minimum_required(VERSION 4.2)
project(PerformanceLab)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)


find_package(Qt6 COMPONENTS
        Core
        Gui
        Widgets
        Network
        Charts
        REQUIRED)

add_executable(PerformanceLab
        main.cpp
        mainwindow.cpp
        mainwindow.h
        uicomponents.cpp
        uicomponents.h
        testservice.cpp
        testservice.h
        boundhttpclient.cpp
        boundhttpclient.h
        networkmanager.cpp
        networkmanager.h
        systemmonitor.cpp
        systemmonitor.h
        theme.h
)
target_link_libraries(PerformanceLab
        Qt::Core
        Qt::Gui
        Qt::Widgets
        Qt::Network
        Qt::Charts
)

