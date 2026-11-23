# Backend unit tests on Drogon's test framework. Links only the production
# sources a test needs, never the whole binary.
add_executable(backend_unit_tests
    test_main.cc
    TelegramInitDataTest.cc
    ../../src/auth/TelegramInitData.cc
)

target_include_directories(backend_unit_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../src)
target_link_libraries(backend_unit_tests PRIVATE Drogon::Drogon)

add_test(NAME backend_unit_tests COMMAND backend_unit_tests)
