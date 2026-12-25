cmake_minimum_required(VERSION 3.16)

project(lapis-cutefish-apps
    VERSION 1.0
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(GNUInstallDirs)

find_package(CutefishToolkit REQUIRED)

foreach(app lapis-control lapis-dolby-settings lapis-pen-settings lapis-pen-float)
    string(REPLACE "-" "_" src_name "${app}")
    add_executable(${app} src/${src_name}.cpp)
    target_include_directories(${app} PRIVATE src)
    target_link_libraries(${app} PRIVATE
        Cutefish::Toolkit
        Cutefish::ToolkitBase
    )
    install(TARGETS ${app}
        RUNTIME DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/lapis-cutefish
    )
endforeach()

target_link_libraries(lapis-pen-float PRIVATE systemd)
