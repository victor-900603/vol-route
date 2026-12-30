include(FetchContent)
FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
set(gtest_force_shared_crt OFF CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

include(GoogleTest)

function(volroute_add_test target)
    add_executable(${target} ${ARGN})
    target_link_libraries(${target} PRIVATE volroute_core GTest::gtest_main)
    gtest_discover_tests(${target} WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
endfunction()

volroute_add_test(volroute_core_tests
    TextTests.cpp
    DeviceIdCodecTests.cpp
    VolumeCurveTests.cpp
    LocalizationTests.cpp
    ConfigTests.cpp
    AppCatalogTests.cpp
    RuleSyncTests.cpp
    AudioEventContextTests.cpp
)

volroute_add_test(volroute_ui_tests
    LayoutTests.cpp
    ThemeTests.cpp
    TrayIconTests.cpp
    IconRenderTests.cpp
)
target_link_libraries(volroute_ui_tests PRIVATE volroute_ui_logic)
