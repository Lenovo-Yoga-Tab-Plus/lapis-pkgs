cmake_minimum_required(VERSION 3.16)

project(cutefish-tweaks
    VERSION 1.0
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(GNUInstallDirs)

find_package(CutefishToolkit REQUIRED)

add_executable(cutefish-tweaks
    src/main.cpp
)

target_link_libraries(cutefish-tweaks PRIVATE
    Cutefish::Toolkit
    Cutefish::ToolkitBase
)

install(TARGETS cutefish-tweaks
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
