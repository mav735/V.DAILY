# tgbot unit tests on Drogon's test framework, against fakes of Telegram and
# the backend: no network.
file(GLOB TGBOT_TEST_SRC CONFIGURE_DEPENDS "*.cc")
add_executable(tgbot_unit_tests ${TGBOT_TEST_SRC})
target_link_libraries(tgbot_unit_tests PRIVATE vdaily_tgbot_lib)
add_test(NAME tgbot_unit_tests COMMAND tgbot_unit_tests)
