# Compiles one text file into the backend as extractPromptTemplate().
# Script mode, from an add_custom_command in CMakeLists.txt:
#
#   cmake -DTEXT_FILE=<abs text file> -DOUT_FILE=<abs .cc> -P EmbedText.cmake
#
# The bytes go in as a hex array, so quotes, braces and UTF-8 need no escaping.

foreach(v TEXT_FILE OUT_FILE)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "EmbedText.cmake: ${v} is required")
    endif()
endforeach()

file(READ "${TEXT_FILE}" hex HEX)
string(LENGTH "${hex}" hexlen)
math(EXPR len "${hexlen} / 2")
if(len EQUAL 0)
    message(FATAL_ERROR "EmbedText.cmake: ${TEXT_FILE} is empty")
endif()
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")

file(WRITE "${OUT_FILE}" "// Generated from backend/resources by cmake/EmbedText.cmake. Do not edit.
#include \"clients/ChatCompletionsExtractor.h\"

namespace vdaily::clients {

namespace {
const unsigned char kPrompt[] = { ${bytes} };
}  // namespace

std::string_view extractPromptTemplate() { return {reinterpret_cast<const char*>(kPrompt), ${len}}; }

}  // namespace vdaily::clients
")
