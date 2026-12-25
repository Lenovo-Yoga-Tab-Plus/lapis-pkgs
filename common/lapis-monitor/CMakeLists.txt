cmake_minimum_required(VERSION 3.16)
project(lapis-monitor LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
find_package(CutefishToolkit REQUIRED)
add_executable(lapis-monitor main.cpp)
target_link_libraries(lapis-monitor PRIVATE Cutefish::Toolkit Cutefish::ToolkitBase)
target_compile_options(lapis-monitor PRIVATE -Wall -Wextra)
install(TARGETS lapis-monitor DESTINATION bin)
install(FILES lapis-monitor.service DESTINATION lib/systemd/user)
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/autostart")
file(CREATE_LINK ../lapis-monitor.service
    "${CMAKE_CURRENT_BINARY_DIR}/autostart/lapis-monitor.service" SYMBOLIC)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/autostart/lapis-monitor.service"
    DESTINATION lib/systemd/user/cutefish-session.target.wants)
