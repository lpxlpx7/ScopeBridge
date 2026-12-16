cmake_minimum_required(VERSION 3.21)
project(ScopeBridge VERSION 1.5.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTORCC ON)
find_package(Qt6 REQUIRED COMPONENTS Core Widgets Svg Network)
include(FetchContent)
set(QLEMENTINE_SANDBOX OFF CACHE BOOL "" FORCE)
set(QLEMENTINE_SHOWCASE OFF CACHE BOOL "" FORCE)
FetchContent_Declare(qlementine
    URL https://api.github.com/repos/oclero/qlementine/tarball/13f72eb8b53bafd9ac24e5562d8ddc28d5440469
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(qlementine)
qt_add_executable(ScopeBridge WIN32
    main.cpp
    src/common/coordinates.cpp
    src/common/files.cpp
    src/crc/navdata.cpp
    src/crc/profile.cpp
    src/euroscope/assets.cpp
    src/euroscope/maplayers.cpp
    src/euroscope/package.cpp
    src/euroscope/xplane.cpp
    src/ui/crcactions.cpp
    src/ui/crcpage.cpp
    src/ui/crcvatsyspage.cpp
    src/ui/pagewidgets.cpp
    src/ui/pathfield.cpp
    src/ui/vatsyspage.cpp
    src/ui/vrcpage.cpp
    src/ui/window.cpp
    src/vrc/converter.cpp
    src/vrc/sections.cpp
    src/vrc/sector.cpp
    src/vatsys/converter.cpp
    src/vatsys/fromcrc.cpp
    src/vatsys/parse.cpp
    src/vatsys/profilefiles.cpp
    resources.qrc
)
target_include_directories(ScopeBridge PRIVATE src)
target_compile_definitions(ScopeBridge PRIVATE SCOPEBRIDGE_VERSION="${PROJECT_VERSION}")
target_link_libraries(ScopeBridge PRIVATE Qt6::Core Qt6::Widgets Qt6::Network Qt6::Svg qlementine)
