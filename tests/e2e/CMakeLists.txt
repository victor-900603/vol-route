add_executable(TestTone TestTone.cpp)
target_include_directories(TestTone PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(TestTone PRIVATE ole32)

add_executable(VolRouteE2E E2ERunner.cpp)
set_target_properties(VolRouteE2E PROPERTIES OUTPUT_NAME "VolRoute.E2E")
target_link_libraries(VolRouteE2E PRIVATE volroute_audio volroute_core volroute_platform ole32)
target_compile_definitions(VolRouteE2E PRIVATE _WIN32_WINNT=0x0A00 WINVER=0x0A00)
