# Backend unit tests on Drogon's test framework. Links only the production
# sources a test needs, never the whole binary.
add_executable(backend_unit_tests
    test_main.cc
    TelegramInitDataTest.cc
    DomainTest.cc
    EntryFieldsTest.cc
    LimitsTest.cc
    ExtractionTest.cc
    ../../src/auth/TelegramInitData.cc
    ../../src/domain/Category.cc
    ../../src/domain/DraftStatus.cc
    ../../src/domain/User.cc
    ../../src/domain/EntryFields.cc
    ../../src/domain/MessageLimit.cc
    ../../src/utils/RateLimiter.cc
    ../../src/domain/Extraction.cc
    ../../src/clients/ChatCompletionsExtractor.cc
    ../../src/config/AppConfig.cc
)

target_include_directories(backend_unit_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../src)
target_link_libraries(backend_unit_tests PRIVATE Drogon::Drogon vdaily_extract_prompt)

add_test(NAME backend_unit_tests COMMAND backend_unit_tests)
