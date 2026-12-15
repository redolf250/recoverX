add_executable(rxcli main.cpp)
target_link_libraries(rxcli PRIVATE recoverx_core)
install(TARGETS rxcli RUNTIME DESTINATION bin)
